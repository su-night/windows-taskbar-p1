// ---------------------------------------------------------------------------
// xaml-diag.inc - XAML 诊断（TAP）模块实现
//
// 本文件的 plumbing 改写自：
//   - m417z/windows-11-taskbar-styler（GPL-3.0）
//   - TranslucentTB/ExplorerTAP（GPL-3.0）
// 仅保留 v1 需要的最小能力：元素增删回调；未实现诊断引用释放与多消费者屏蔽，
// 详见 docs/01-原Mod分析.md 与 docs/02-设计与实现.md 的「简化与取舍」。
// ---------------------------------------------------------------------------
namespace XamlDiag {

thread_local bool g_initializedForThread = false;
thread_local bool g_reportCompositionDiagAsDisabled = false;

namespace {

Callbacks g_callbacks{};
void* g_context = nullptr;
std::atomic<bool> g_started{false};
bool g_inInjectWindhawkTAP = false;

HMODULE GetCurrentModuleHandle() {
    HMODULE module = nullptr;
    GetModuleHandleEx(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                          GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                      L"", &module);
    return module;
}

using PFN_INITIALIZE_XAML_DIAGNOSTICS_EX =
    decltype(&InitializeXamlDiagnosticsEx);

// XAML 诊断站点对象（IObjectWithSite）：XAML 通过它把 IXamlDiagnostics 交给我们。
// 本类由 XAML 通过 DllGetClassObject 创建。
class WindhawkTAP : public winrt::implements<WindhawkTAP, IObjectWithSite,
                                             winrt::non_agile> {
public:
    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* pUnkSite) override;
    HRESULT STDMETHODCALLTYPE GetSite(REFIID riid, void** ppvSite) noexcept override;

private:
    winrt::com_ptr<IUnknown> m_site;
};

// {B3F3B2A1-6C6E-4E2D-9A6F-2F6F0E1D3C11}（本 mod 专属，勿与原 mod 冲突）
static constexpr CLSID CLSID_TaskbarStylerLiteTAP = {
    0xb3f3b2a1, 0x6c6e, 0x4e2d, {0x9a, 0x6f, 0x2f, 0x6f, 0x0e, 0x1d, 0x3c, 0x11}};

// 视觉树观察者：接收元素增删事件。
class VisualTreeWatcher
    : public winrt::implements<VisualTreeWatcher, IVisualTreeServiceCallback2,
                               winrt::non_agile> {
public:
    explicit VisualTreeWatcher(winrt::com_ptr<IUnknown> site);
    ~VisualTreeWatcher();

    VisualTreeWatcher(const VisualTreeWatcher&) = delete;
    VisualTreeWatcher& operator=(const VisualTreeWatcher&) = delete;

    void UnadviseVisualTreeChange();

private:
    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(
        ParentChildRelation relation,
        VisualElement element,
        VisualMutationType mutationType) override;
    HRESULT STDMETHODCALLTYPE OnElementStateChanged(InstanceHandle element,
                                                    VisualElementState elementState,
                                                    LPCWSTR context) noexcept override;

    WinRtInspectable FromHandle(InstanceHandle handle) {
        WinRtInspectable obj{nullptr};
        winrt::check_hresult(m_xamlDiagnostics->GetIInspectableFromHandle(
            handle, reinterpret_cast<::IInspectable**>(winrt::put_abi(obj))));
        return obj;
    }

    winrt::com_ptr<IXamlDiagnostics> m_xamlDiagnostics{nullptr};
};

winrt::com_ptr<VisualTreeWatcher> g_visualTreeWatcher;

}  // namespace

// ---------------------------------------------------------------------------
// VisualTreeWatcher 实现
// ---------------------------------------------------------------------------
VisualTreeWatcher::VisualTreeWatcher(winrt::com_ptr<IUnknown> site) :
    m_xamlDiagnostics(site.as<IXamlDiagnostics>()) {
    STYLE_LOG(L"[XamlDiag] Constructing VisualTreeWatcher");

    HANDLE thread = CreateThread(
        nullptr, 0,
        [](LPVOID lpParam) -> DWORD {
            auto watcher = reinterpret_cast<VisualTreeWatcher*>(lpParam);
            auto service = watcher->m_xamlDiagnostics.as<IVisualTreeService3>();

            // 见原 mod：避免 XAML 组合诊断在视觉树变化时多线程重建导致的堆损坏。
            g_reportCompositionDiagAsDisabled = true;
            HRESULT hr = service->AdviseVisualTreeChange(watcher);
            g_reportCompositionDiagAsDisabled = false;

            watcher->Release();
            if (FAILED(hr)) {
                STYLE_LOG(L"[XamlDiag] AdviseVisualTreeChange failed: %08X", hr);
            }
            return 0;
        },
        this, 0, nullptr);
    if (thread) {
        AddRef();
        CloseHandle(thread);
    } else {
        STYLE_LOG(L"[XamlDiag] CreateThread failed: %u", GetLastError());
    }
}

VisualTreeWatcher::~VisualTreeWatcher() {
    STYLE_LOG(L"[XamlDiag] Destructing VisualTreeWatcher");
}

void VisualTreeWatcher::UnadviseVisualTreeChange() {
    HRESULT hr = m_xamlDiagnostics.as<IVisualTreeService3>()->UnadviseVisualTreeChange(this);
    if (FAILED(hr)) {
        STYLE_LOG(L"[XamlDiag] UnadviseVisualTreeChange failed: %08X", hr);
    }
}

HRESULT VisualTreeWatcher::OnVisualTreeChange(ParentChildRelation relation,
                                              VisualElement element,
                                              VisualMutationType mutationType) try {
    if (!g_initializedForThread) {
        return S_OK;
    }

    if (mutationType == Add) {
        try {
            WinRtInspectable inspectable = FromHandle(element.Handle);
            if (inspectable) {
                if (g_callbacks.onElementAdded) {
                    g_callbacks.onElementAdded(g_context, element.Handle, inspectable);
                }
            }
        } catch (winrt::hresult_error const& ex) {
            STYLE_LOG(L"[XamlDiag] Add: FromHandle failed: %08X", ex.code());
        }
    } else if (mutationType == Remove) {
        try {
            if (g_callbacks.onElementRemoved) {
                g_callbacks.onElementRemoved(g_context, element.Handle);
            }
        } catch (winrt::hresult_error const& ex) {
            STYLE_LOG(L"[XamlDiag] Remove failed: %08X", ex.code());
        }
    }

    return S_OK;
} catch (...) {
    HRESULT hr = winrt::to_hresult();
    STYLE_LOG(L"[XamlDiag] OnVisualTreeChange error %08X", hr);
    // 返回错误会阻止后续事件，必须返回成功。
    return S_OK;
}

HRESULT VisualTreeWatcher::OnElementStateChanged(InstanceHandle, VisualElementState, LPCWSTR) noexcept {
    return S_OK;
}

// ---------------------------------------------------------------------------
// WindhawkTAP 实现
// ---------------------------------------------------------------------------
HRESULT WindhawkTAP::SetSite(IUnknown* pUnkSite) try {
    if (g_visualTreeWatcher) {
        g_visualTreeWatcher->UnadviseVisualTreeChange();
        g_visualTreeWatcher = nullptr;
    }

    m_site.copy_from(pUnkSite);

    if (m_site) {
        // 抵消 InitializeXamlDiagnosticsEx 对本 DLL 的引用计数增加。
        FreeLibrary(GetCurrentModuleHandle());
        g_visualTreeWatcher = winrt::make_self<VisualTreeWatcher>(m_site);
    }

    return S_OK;
} catch (...) {
    HRESULT hr = winrt::to_hresult();
    STYLE_LOG(L"[XamlDiag] WindhawkTAP::SetSite error %08X", hr);
    return hr;
}

HRESULT WindhawkTAP::GetSite(REFIID riid, void** ppvSite) noexcept {
    return m_site.as(riid, ppvSite);
}

// ---------------------------------------------------------------------------
// COM 类工厂：XAML 加载本 DLL 后按 CLSID 创建 WindhawkTAP
// ---------------------------------------------------------------------------
namespace {

template <class T>
struct SimpleFactory : winrt::implements<SimpleFactory<T>, IClassFactory,
                                         winrt::non_agile> {
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* pUnkOuter,
                                             REFIID riid,
                                             void** ppvObject) override try {
        if (!pUnkOuter) {
            *ppvObject = nullptr;
            return winrt::make<T>().as(riid, ppvObject);
        }
        return CLASS_E_NOAGGREGATION;
    } catch (...) {
        return winrt::to_hresult();
    }

    HRESULT STDMETHODCALLTYPE LockServer(BOOL) noexcept override {
        return S_OK;
    }
};

}  // namespace

// ---------------------------------------------------------------------------
// 注入与生命周期
// ---------------------------------------------------------------------------
namespace {

HRESULT InjectWindhawkTAP() noexcept {
    HMODULE module = GetCurrentModuleHandle();
    if (!module) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    WCHAR location[MAX_PATH];
    switch (GetModuleFileName(module, location, ARRAYSIZE(location))) {
        case 0:
        case ARRAYSIZE(location):
            return HRESULT_FROM_WIN32(GetLastError());
    }

    const HMODULE wux =
        LoadLibraryEx(L"Windows.UI.Xaml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!wux) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    const auto ixde = reinterpret_cast<PFN_INITIALIZE_XAML_DIAGNOSTICS_EX>(
        GetProcAddress(wux, "InitializeXamlDiagnosticsEx"));
    if (!ixde) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    // 依次尝试不同的连接名，直到不再是 ERROR_NOT_FOUND。
    // 参考：microsoft-ui-xaml DXamlCore.cpp
    g_inInjectWindhawkTAP = true;

    HRESULT hr = E_FAIL;
    for (int i = 0; i < 10000; i++) {
        WCHAR connectionName[256];
        wsprintf(connectionName, L"VisualDiagConnection%d", i + 1);

        hr = ixde(connectionName, GetCurrentProcessId(), L"", location,
                  CLSID_TaskbarStylerLiteTAP, nullptr);
        if (hr != HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) {
            break;
        }
    }

    g_inInjectWindhawkTAP = false;
    return hr;
}

}  // namespace

bool InitializeForCurrentThread() {
    g_initializedForThread = true;
    return true;
}

void UninitializeForCurrentThread() {
    g_initializedForThread = false;
}

bool Start(Callbacks const& callbacks, void* ctx) {
    if (g_started.exchange(true)) {
        return true;
    }

    g_callbacks = callbacks;
    g_context = ctx;

    HRESULT hr = InjectWindhawkTAP();
    if (FAILED(hr)) {
        STYLE_LOG(L"[XamlDiag] InjectWindhawkTAP failed: %08X", hr);
        g_started = false;
        return false;
    }

    STYLE_LOG(L"[XamlDiag] Started");
    return true;
}

void Stop() {
    g_started = false;
    if (g_visualTreeWatcher) {
        g_visualTreeWatcher->UnadviseVisualTreeChange();
        g_visualTreeWatcher = nullptr;
    }
    STYLE_LOG(L"[XamlDiag] Stopped");
}


// ---------------------------------------------------------------------------
// DLL 导出：XAML 通过这两个导出创建站点对象
// ---------------------------------------------------------------------------
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdll-attribute-on-redeclaration"

__declspec(dllexport) STDAPI DllGetClassObject(REFCLSID rclsid,
                                                          REFIID riid,
                                                          LPVOID* ppv) try {
    if (rclsid == CLSID_TaskbarStylerLiteTAP) {
        *ppv = nullptr;
        return winrt::make<SimpleFactory<WindhawkTAP>>().as(riid, ppv);
    }
    return CLASS_E_CLASSNOTAVAILABLE;
} catch (...) {
    return winrt::to_hresult();
}

__declspec(dllexport) STDAPI DllCanUnloadNow() {
    return winrt::get_module_lock() ? S_FALSE : S_OK;
}

#pragma clang diagnostic pop

}  // namespace XamlDiag