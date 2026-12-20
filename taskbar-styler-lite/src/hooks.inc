// ---------------------------------------------------------------------------
// hooks.inc - Windhawk 生命周期与窗口钩子
//
// 职责：
//   1. Wh_ModInit：读取设置、构建规则、安装 CreateWindow* / Reg* 钩子；
//   2. Wh_ModAfterInit：找到任务栏 XAML 窗口并初始化线程，注入 XAML 诊断；
//   3. Wh_ModUninit：停止诊断、恢复所有样式与资源；
//   4. Wh_ModSettingsChanged：停 -> 还原 -> 重新读取 -> 重建 -> 重新注入。
// ---------------------------------------------------------------------------
// ---- 前向声明（style-engine.inc 实现的全局函数）----------------------------
void EngineBuildRules();
void EngineApplyResourcesForCurrentThread();
void EngineUnapplyResourcesForCurrentThread();
void EngineRestoreAllForCurrentThread();
void EngineOnElementAdded(void* ctx, InstanceHandle handle, WinRtInspectable const& element);
void EngineOnElementRemoved(void* ctx, InstanceHandle handle);
void EngineSetCurrentThreadTaskbarKind(bool secondary);

namespace {

// Windhawk 可能连续/并发投递设置变更事件；用互斥量串行化，避免 teardown 与
// 重新注入 TAP 相互踩踏（实测快速连续切换主题时曾出现 explorer 崩溃）。
std::mutex g_settingsChangeMutex;

// ---- 设置读取 --------------------------------------------------------------
void LoadSettings() {
    g_settings = Settings{};

    {
        string_setting_unique_ptr themeSetting(Wh_GetStringSetting(L"theme"));
        g_settings.theme = themeSetting.get();
        if (!g_settings.theme.empty()) {
            STYLE_LOG(L"[Settings] theme=%s", g_settings.theme.c_str());
        }
    }

    for (int i = 0;; i++) {
        string_setting_unique_ptr setting(
            Wh_GetStringSetting(L"styleConstants[%d]", i));
        if (!*setting.get()) {
            break;
        }
        g_settings.styleConstants.emplace_back(setting.get());
    }

    for (int i = 0;; i++) {
        string_setting_unique_ptr targetSetting(
            Wh_GetStringSetting(L"controlStyles[%d].target", i));
        if (!*targetSetting.get()) {
            break;
        }

        std::vector<std::wstring> styles;
        for (int j = 0;; j++) {
            string_setting_unique_ptr styleSetting(
                Wh_GetStringSetting(L"controlStyles[%d].styles[%d]", i, j));
            if (!*styleSetting.get()) {
                break;
            }
            styles.emplace_back(styleSetting.get());
        }

        g_settings.controlStyles.emplace_back(targetSetting.get(), std::move(styles));
    }

    for (int i = 0;; i++) {
        string_setting_unique_ptr setting(
            Wh_GetStringSetting(L"themeResourceVariables[%d]", i));
        if (!*setting.get()) {
            break;
        }
        g_settings.resourceVariables.emplace_back(setting.get());
    }

    STYLE_LOG(L"[Settings] 已读取: %zu 条控件样式, %zu 条资源变量",
              g_settings.controlStyles.size(), g_settings.resourceVariables.size());
}

// ---- 任务栏 / XAML 宿主窗口查找 --------------------------------------------
HWND FindCurrentProcessTaskbarWnd() {
    HWND hTaskbarWnd = nullptr;

    EnumWindows(
        [](HWND hWnd, LPARAM lParam) -> BOOL {
            DWORD dwProcessId = 0;
            WCHAR className[32];
            if (GetWindowThreadProcessId(hWnd, &dwProcessId) &&
                dwProcessId == GetCurrentProcessId() &&
                GetClassName(hWnd, className, ARRAYSIZE(className)) &&
                _wcsicmp(className, L"Shell_TrayWnd") == 0) {
                *reinterpret_cast<HWND*>(lParam) = hWnd;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&hTaskbarWnd));

    return hTaskbarWnd;
}

HWND GetTaskbarUiWnd() {
    HWND hTaskbarWnd = FindCurrentProcessTaskbarWnd();
    if (!hTaskbarWnd) {
        return nullptr;
    }

    return FindWindowEx(hTaskbarWnd, nullptr,
                        L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr);
}

// 找出所有副屏任务栏（Shell_SecondaryTrayWnd）下的 XAML bridge 窗口
std::vector<HWND> GetSecondaryTaskbarUiWnds() {
    std::vector<HWND> hWnds;

    EnumWindows(
        [](HWND hWnd, LPARAM lParam) -> BOOL {
            auto* hWnds = reinterpret_cast<std::vector<HWND>*>(lParam);

            DWORD dwProcessId = 0;
            if (!GetWindowThreadProcessId(hWnd, &dwProcessId) ||
                dwProcessId != GetCurrentProcessId()) {
                return TRUE;
            }

            WCHAR className[32];
            if (GetClassName(hWnd, className, ARRAYSIZE(className)) == 0 ||
                _wcsicmp(className, L"Shell_SecondaryTrayWnd") != 0) {
                return TRUE;
            }

            HWND bridge = FindWindowEx(
                hWnd, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge",
                nullptr);
            if (bridge) {
                hWnds->push_back(bridge);
            }

            return TRUE;
        },
        reinterpret_cast<LPARAM>(&hWnds));

    return hWnds;
}

// 判断 bridge 窗口是否属于副屏任务栏（父窗口类名 Shell_SecondaryTrayWnd）
bool IsSecondaryTaskbarBridge(HWND hWnd) {
    HWND parent = GetParent(hWnd);
    if (!parent) {
        return false;
    }

    WCHAR className[64];
    return GetClassName(parent, className, ARRAYSIZE(className)) &&
           _wcsicmp(className, L"Shell_SecondaryTrayWnd") == 0;
}

std::vector<HWND> GetXamlHostWnds() {
    std::vector<HWND> hWnds;

    EnumWindows(
        [](HWND hWnd, LPARAM lParam) -> BOOL {
            auto* hWnds = reinterpret_cast<std::vector<HWND>*>(lParam);

            DWORD dwProcessId = 0;
            if (!GetWindowThreadProcessId(hWnd, &dwProcessId) ||
                dwProcessId != GetCurrentProcessId()) {
                return TRUE;
            }

            WCHAR className[32];
            if (GetClassName(hWnd, className, ARRAYSIZE(className)) == 0) {
                return TRUE;
            }

            if (_wcsicmp(className, L"XamlExplorerHostIslandWindow") == 0 ||
                _wcsicmp(className, L"Shell_InputSwitchTopLevelWindow") == 0) {
                hWnds->push_back(hWnd);
            }

            return TRUE;
        },
        reinterpret_cast<LPARAM>(&hWnds));

    return hWnds;
}

// ---- 在指定窗口线程执行回调（引自原 mod，Windhawk 示例常用做法）-----------
using RunFromWindowThreadProc_t = void(WINAPI*)(PVOID parameter);

bool RunFromWindowThread(HWND hWnd, RunFromWindowThreadProc_t proc, PVOID procParam) {
    static const UINT runFromWindowThreadRegisteredMsg = RegisterWindowMessage(
        L"Windhawk_RunFromWindowThread_" WH_MOD_ID);

    struct RUN_FROM_WINDOW_THREAD_PARAM {
        RunFromWindowThreadProc_t proc;
        PVOID procParam;
    };

    DWORD dwThreadId = GetWindowThreadProcessId(hWnd, nullptr);
    if (dwThreadId == 0) {
        return false;
    }

    if (dwThreadId == GetCurrentThreadId()) {
        proc(procParam);
        return true;
    }

    HHOOK hook = SetWindowsHookEx(
        WH_CALLWNDPROC,
        [](int nCode, WPARAM wParam, LPARAM lParam) -> LRESULT {
            if (nCode == HC_ACTION) {
                const CWPSTRUCT* cwp = reinterpret_cast<const CWPSTRUCT*>(lParam);
                if (cwp->message == runFromWindowThreadRegisteredMsg) {
                    auto* param =
                        reinterpret_cast<RUN_FROM_WINDOW_THREAD_PARAM*>(cwp->lParam);
                    param->proc(param->procParam);
                }
            }
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        },
        nullptr, dwThreadId);
    if (!hook) {
        return false;
    }

    RUN_FROM_WINDOW_THREAD_PARAM param{proc, procParam};
    SendMessage(hWnd, runFromWindowThreadRegisteredMsg, 0,
                reinterpret_cast<LPARAM>(&param));

    UnhookWindowsHookEx(hook);
    return true;
}

// ---- 线程初始化 / 反初始化 -------------------------------------------------
void WINAPI InitCurrentThreadProc(PVOID param) {
    HWND hWnd = reinterpret_cast<HWND>(param);
    bool secondaryTaskbar = hWnd && IsSecondaryTaskbarBridge(hWnd);
    EngineSetCurrentThreadTaskbarKind(secondaryTaskbar);
    EngineApplyResourcesForCurrentThread();
    XamlDiag::InitializeForCurrentThread();
    STYLE_LOG(L"[Hooks] 线程 %u 初始化完成（taskbar=%s）", GetCurrentThreadId(),
              secondaryTaskbar ? L"secondary" : L"primary");
}

void WINAPI UninitCurrentThreadProc(PVOID) {
    EngineRestoreAllForCurrentThread();
    EngineUnapplyResourcesForCurrentThread();
    XamlDiag::UninitializeForCurrentThread();
    STYLE_LOG(L"[Hooks] 线程 %u 反初始化完成", GetCurrentThreadId());
}

bool InitializeAllWindows() {
    bool any = false;

    HWND hTaskbarUiWnd = GetTaskbarUiWnd();
    if (hTaskbarUiWnd) {
        STYLE_LOG(L"[Hooks] 初始化任务栏 XAML 窗口: %p", hTaskbarUiWnd);
        RunFromWindowThread(hTaskbarUiWnd, InitCurrentThreadProc, nullptr);
        any = true;
    }

    for (HWND hWnd : GetSecondaryTaskbarUiWnds()) {
        STYLE_LOG(L"[Hooks] 初始化副屏任务栏 XAML 窗口: %p", hWnd);
        RunFromWindowThread(hWnd, InitCurrentThreadProc,
                            reinterpret_cast<PVOID>(hWnd));
        any = true;
    }

    for (HWND hWnd : GetXamlHostWnds()) {
        STYLE_LOG(L"[Hooks] 初始化 XAML 宿主窗口: %p", hWnd);
        RunFromWindowThread(hWnd, InitCurrentThreadProc,
                            reinterpret_cast<PVOID>(hWnd));
        any = true;
    }

    return any;
}

void UninitializeAllWindows() {
    HWND hTaskbarUiWnd = GetTaskbarUiWnd();
    if (hTaskbarUiWnd) {
        RunFromWindowThread(hTaskbarUiWnd, UninitCurrentThreadProc, nullptr);
    }

    for (HWND hWnd : GetSecondaryTaskbarUiWnds()) {
        RunFromWindowThread(hWnd, UninitCurrentThreadProc, nullptr);
    }

    for (HWND hWnd : GetXamlHostWnds()) {
        RunFromWindowThread(hWnd, UninitCurrentThreadProc, nullptr);
    }
}

// ---- 启动 / 停止 XAML 诊断 -------------------------------------------------
void EnsureXamlDiagStarted() {
    XamlDiag::Callbacks callbacks{EngineOnElementAdded, EngineOnElementRemoved};
    if (!XamlDiag::Start(callbacks, nullptr)) {
        STYLE_LOG(L"[Hooks] XAML 诊断启动失败（可能有其它程序占用 XAML 诊断）");
    }
}

// ---- 窗口创建钩子 ----------------------------------------------------------
void OnWindowCreated(HWND hWnd, HWND hWndParent, LPCWSTR lpClassName, PCSTR funcName) {
    BOOL bTextualClassName = ((ULONG_PTR)lpClassName & ~(ULONG_PTR)0xffff) != 0;

    WCHAR className[64];
    if (hWndParent && GetClassName(hWnd, className, ARRAYSIZE(className)) &&
        _wcsicmp(className, L"Windows.UI.Composition.DesktopWindowContentBridge") == 0 &&
        GetClassName(hWndParent, className, ARRAYSIZE(className)) &&
        _wcsicmp(className, L"Shell_TrayWnd") == 0) {
        STYLE_LOG(L"[Hooks] 检测到任务栏 XAML 窗口创建（%S）", funcName);
        RunFromWindowThread(hWnd, InitCurrentThreadProc,
                            reinterpret_cast<PVOID>(hWnd));
        EnsureXamlDiagStarted();
        return;
    }

    if (hWndParent && GetClassName(hWnd, className, ARRAYSIZE(className)) &&
        _wcsicmp(className, L"Windows.UI.Composition.DesktopWindowContentBridge") == 0 &&
        GetClassName(hWndParent, className, ARRAYSIZE(className)) &&
        _wcsicmp(className, L"Shell_SecondaryTrayWnd") == 0) {
        STYLE_LOG(L"[Hooks] 检测到副屏任务栏 XAML 窗口创建（%S）", funcName);
        RunFromWindowThread(hWnd, InitCurrentThreadProc,
                            reinterpret_cast<PVOID>(hWnd));
        EnsureXamlDiagStarted();
        return;
    }

    if (bTextualClassName &&
        (_wcsicmp(lpClassName, L"XamlExplorerHostIslandWindow") == 0 ||
         _wcsicmp(lpClassName, L"Shell_InputSwitchTopLevelWindow") == 0)) {
        STYLE_LOG(L"[Hooks] 检测到 XAML 宿主窗口创建: %p（%S）", hWnd, funcName);
        RunFromWindowThread(hWnd, InitCurrentThreadProc,
                            reinterpret_cast<PVOID>(hWnd));
        EnsureXamlDiagStarted();
    }
}

using CreateWindowExW_t = decltype(&CreateWindowExW);
CreateWindowExW_t CreateWindowExW_Original;
HWND WINAPI CreateWindowExW_Hook(DWORD dwExStyle, LPCWSTR lpClassName,
                                 LPCWSTR lpWindowName, DWORD dwStyle, int X,
                                 int Y, int nWidth, int nHeight, HWND hWndParent,
                                 HMENU hMenu, HINSTANCE hInstance, PVOID lpParam) {
    HWND hWnd = CreateWindowExW_Original(dwExStyle, lpClassName, lpWindowName,
                                         dwStyle, X, Y, nWidth, nHeight,
                                         hWndParent, hMenu, hInstance, lpParam);
    if (!hWnd) {
        return hWnd;
    }

    OnWindowCreated(hWnd, hWndParent, lpClassName, __FUNCTION__);
    return hWnd;
}

using CreateWindowInBand_t = HWND(WINAPI*)(DWORD dwExStyle, LPCWSTR lpClassName,
                                          LPCWSTR lpWindowName, DWORD dwStyle,
                                          int X, int Y, int nWidth, int nHeight,
                                          HWND hWndParent, HMENU hMenu,
                                          HINSTANCE hInstance, PVOID lpParam,
                                          DWORD dwBand);
CreateWindowInBand_t CreateWindowInBand_Original;
HWND WINAPI CreateWindowInBand_Hook(DWORD dwExStyle, LPCWSTR lpClassName,
                                    LPCWSTR lpWindowName, DWORD dwStyle, int X,
                                    int Y, int nWidth, int nHeight, HWND hWndParent,
                                    HMENU hMenu, HINSTANCE hInstance, PVOID lpParam,
                                    DWORD dwBand) {
    HWND hWnd = CreateWindowInBand_Original(dwExStyle, lpClassName, lpWindowName,
                                            dwStyle, X, Y, nWidth, nHeight,
                                            hWndParent, hMenu, hInstance, lpParam,
                                            dwBand);
    if (!hWnd) {
        return hWnd;
    }

    OnWindowCreated(hWnd, hWndParent, lpClassName, __FUNCTION__);
    return hWnd;
}

using CreateWindowInBandEx_t = HWND(WINAPI*)(
    DWORD dwExStyle, LPCWSTR lpClassName, LPCWSTR lpWindowName, DWORD dwStyle,
    int X, int Y, int nWidth, int nHeight, HWND hWndParent, HMENU hMenu,
    HINSTANCE hInstance, PVOID lpParam, DWORD dwBand, DWORD dwTypeFlags);
CreateWindowInBandEx_t CreateWindowInBandEx_Original;
HWND WINAPI CreateWindowInBandEx_Hook(
    DWORD dwExStyle, LPCWSTR lpClassName, LPCWSTR lpWindowName, DWORD dwStyle,
    int X, int Y, int nWidth, int nHeight, HWND hWndParent, HMENU hMenu,
    HINSTANCE hInstance, PVOID lpParam, DWORD dwBand, DWORD dwTypeFlags) {
    HWND hWnd = CreateWindowInBandEx_Original(
        dwExStyle, lpClassName, lpWindowName, dwStyle, X, Y, nWidth, nHeight,
        hWndParent, hMenu, hInstance, lpParam, dwBand, dwTypeFlags);
    if (!hWnd) {
        return hWnd;
    }

    OnWindowCreated(hWnd, hWndParent, lpClassName, __FUNCTION__);
    return hWnd;
}

// ---- 注册表钩子：让 XAML 跳过组合诊断（避免多线程堆损坏 bug）----------------
using RegOpenKeyExW_t = decltype(&RegOpenKeyExW);
RegOpenKeyExW_t RegOpenKeyExW_Original;
LSTATUS WINAPI RegOpenKeyExW_Hook(HKEY hKey, LPCWSTR lpSubKey, DWORD ulOptions,
                                  REGSAM samDesired, PHKEY phkResult) {
    LSTATUS result =
        RegOpenKeyExW_Original(hKey, lpSubKey, ulOptions, samDesired, phkResult);
    if (result == ERROR_SUCCESS || !XamlDiag::g_reportCompositionDiagAsDisabled ||
        hKey != HKEY_LOCAL_MACHINE || !lpSubKey ||
        _wcsicmp(lpSubKey, L"Software\\Microsoft\\XAML\\Debug") != 0) {
        return result;
    }

    // 该键通常不存在；提供一个存在的键让读取继续。
    return RegOpenKeyExW_Original(HKEY_LOCAL_MACHINE, L"Software\\Microsoft",
                                  ulOptions, samDesired, phkResult);
}

using RegQueryValueExW_t = decltype(&RegQueryValueExW);
RegQueryValueExW_t RegQueryValueExW_Original;
LSTATUS WINAPI RegQueryValueExW_Hook(HKEY hKey, LPCWSTR lpValueName,
                                     LPDWORD lpReserved, LPDWORD lpType,
                                     LPBYTE lpData, LPDWORD lpcbData) {
    if (!XamlDiag::g_reportCompositionDiagAsDisabled || !lpValueName ||
        _wcsicmp(lpValueName, L"DisableCompositionDiag") != 0) {
        return RegQueryValueExW_Original(hKey, lpValueName, lpReserved, lpType,
                                         lpData, lpcbData);
    }

    if (lpType) {
        *lpType = REG_DWORD;
    }

    if (lpData && (!lpcbData || *lpcbData < sizeof(DWORD))) {
        if (lpcbData) {
            *lpcbData = sizeof(DWORD);
        }
        return ERROR_MORE_DATA;
    }

    if (lpData) {
        *reinterpret_cast<DWORD*>(lpData) = 1;
    }

    if (lpcbData) {
        *lpcbData = sizeof(DWORD);
    }

    return ERROR_SUCCESS;
}

// ---- Windhawk 生命周期 -----------------------------------------------------
void InstallHooks() {
    WindhawkUtils::SetFunctionHook(CreateWindowExW, CreateWindowExW_Hook,
                                   &CreateWindowExW_Original);

    HMODULE user32Module =
        LoadLibraryEx(L"user32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (user32Module) {
        auto pCreateWindowInBand = reinterpret_cast<CreateWindowInBand_t>(
            GetProcAddress(user32Module, "CreateWindowInBand"));
        if (pCreateWindowInBand) {
            WindhawkUtils::SetFunctionHook(pCreateWindowInBand,
                                           CreateWindowInBand_Hook,
                                           &CreateWindowInBand_Original);
        }

        auto pCreateWindowInBandEx = reinterpret_cast<CreateWindowInBandEx_t>(
            GetProcAddress(user32Module, "CreateWindowInBandEx"));
        if (pCreateWindowInBandEx) {
            WindhawkUtils::SetFunctionHook(pCreateWindowInBandEx,
                                           CreateWindowInBandEx_Hook,
                                           &CreateWindowInBandEx_Original);
        }
    }

    HMODULE kernelBaseModule = GetModuleHandle(L"kernelbase.dll");
    if (kernelBaseModule) {
        auto pRegOpenKeyExW = reinterpret_cast<RegOpenKeyExW_t>(
            GetProcAddress(kernelBaseModule, "RegOpenKeyExW"));
        if (pRegOpenKeyExW) {
            WindhawkUtils::SetFunctionHook(pRegOpenKeyExW, RegOpenKeyExW_Hook,
                                           &RegOpenKeyExW_Original);
        }

        auto pRegQueryValueExW = reinterpret_cast<RegQueryValueExW_t>(
            GetProcAddress(kernelBaseModule, "RegQueryValueExW"));
        if (pRegQueryValueExW) {
            WindhawkUtils::SetFunctionHook(pRegQueryValueExW, RegQueryValueExW_Hook,
                                           &RegQueryValueExW_Original);
        }
    }
}

}  // namespace

BOOL Wh_ModInit() {
    STYLE_LOG(L"[Hooks] >>> Taskbar Styler Lite 启动");

    LoadSettings();
    EngineBuildRules();
    InstallHooks();

    return TRUE;
}

void Wh_ModAfterInit() {
    STYLE_LOG(L"[Hooks] Wh_ModAfterInit");

    if (InitializeAllWindows()) {
        EnsureXamlDiagStarted();
    } else {
        STYLE_LOG(L"[Hooks] 暂未找到任务栏 XAML 窗口，等待窗口创建钩子");
    }
}

void Wh_ModUninit() {
    STYLE_LOG(L"[Hooks] Wh_ModUninit");

    XamlDiag::Stop();
    UninitializeAllWindows();

    STYLE_LOG(L"[Hooks] <<< Taskbar Styler Lite 已停止");
}

void Wh_ModSettingsChanged() {
    // 串行化设置变更：后到的事件排队等待，而不是与上一次的 teardown 并发执行。
    std::lock_guard<std::mutex> settingsChangeGuard(g_settingsChangeMutex);

    STYLE_LOG(L"[Hooks] Wh_ModSettingsChanged");

    XamlDiag::Stop();
    UninitializeAllWindows();

    LoadSettings();
    EngineBuildRules();

    if (InitializeAllWindows()) {
        EnsureXamlDiagStarted();
    }
}