// ==WindhawkMod==
// @id              taskbar-flyout-anchor-p1
// @name            Taskbar Flyout Anchor P1
// @description     Centers notification/calendar flyouts above their clock on every taskbar, quick settings above the control-center button, and the language switcher above the input indicators
// @version         0.2.14
// @author          DSH
// @include         explorer.exe
// @architecture    x86-64
// @compilerOptions -luser32 -ldwmapi -lgdi32
// ==/WindhawkMod==

// Companion mod to "Taskbar Layout P1". The layout fork publishes the live
// centers of NotificationCenterButton (clock) and ControlCenterButton
// (network+volume+battery) to %TEMP%\p1-flyout-anchors.txt. This mod only reads
// that tiny file and applies horizontal SetWindowPos to the notification,
// quick-settings and language-switcher flyout windows. The language switcher
// target is derived from the control-center anchor using the fixed input-group
// offset. It intentionally performs no UI Automation calls from inside
// explorer.exe (doing so blocks the taskbar's own accessibility provider).

#include <windows.h>
#include <dwmapi.h>
#include <atomic>
#include <string>
#include <cmath>

static std::atomic<bool> g_running{false};
static HANDLE g_worker = nullptr;
static std::wstring g_logPath;
static std::wstring g_anchorPath;
static std::wstring g_secondaryAnchorPath;
static UINT (WINAPI* g_timeBeginPeriod)(UINT) = nullptr;
static UINT (WINAPI* g_timeEndPeriod)(UINT) = nullptr;

static void LogText(const wchar_t* text) {
    if (g_logPath.empty()) return;
    HANDLE f = CreateFileW(g_logPath.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t line[2048];
    int n = swprintf_s(line, L"%02u:%02u:%02u.%03u %s\r\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, text);
    if (n > 0) {
        DWORD written = 0;
        WriteFile(f, line, static_cast<DWORD>(wcslen(line) * sizeof(wchar_t)), &written, nullptr);
    }
    CloseHandle(f);
}

static bool IsActuallyShown(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd)) return false;
    int cloaked = 0;
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))) cloaked = 0;
    return cloaked == 0;
}

static void MoveCentered(HWND hwnd, double center, const wchar_t* label) {
    if (!hwnd || !IsWindow(hwnd) || center <= 0.0) return;
    RECT r = {};
    if (!GetWindowRect(hwnd, &r)) return;
    int w = r.right - r.left;
    if (w < 250 || w > 500) return;
    int target = static_cast<int>(std::lround(center - w / 2.0));
    if (r.left == target) return;
    if (SetWindowPos(hwnd, nullptr, target, r.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE)) {
        wchar_t buf[512];
        swprintf_s(buf, L"%s center=%.1f rect=%ld,%ld %dx%d -> x=%d", label, center, r.left, r.top, w, r.bottom - r.top, target);
        LogText(buf);
    }
}

static bool ReadSecondaryAnchor(double& clockCenter) {
    HANDLE f = CreateFileW(g_secondaryAnchorPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    wchar_t buf[128] = {};
    DWORD read = 0;
    BOOL ok = ReadFile(f, buf, (sizeof(buf) / sizeof(buf[0]) - 1) * sizeof(wchar_t), &read, nullptr);
    CloseHandle(f);
    if (!ok || read < 2 * sizeof(wchar_t)) return false;
    unsigned long ownerPid = 0;
    double clock = 0.0;
    const wchar_t* cursor = buf;
    if (cursor[0] == 0xFEFF) cursor++;
    if (swscanf_s(cursor, L"%lu %lf", &ownerPid, &clock) != 2) return false;
    if (ownerPid != GetCurrentProcessId() || clock == 0.0) return false;
    clockCenter = clock;
    return true;
}

static bool ReadAnchors(double& clockCenter, double& controlCenter) {
    HANDLE f = CreateFileW(g_anchorPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    wchar_t buf[128] = {};
    DWORD read = 0;
    BOOL ok = ReadFile(f, buf, (sizeof(buf) / sizeof(buf[0]) - 1) * sizeof(wchar_t), &read, nullptr);
    CloseHandle(f);
    if (!ok || read < 2 * sizeof(wchar_t)) return false;
    unsigned long ownerPid = 0;
    double clock = 0.0, control = 0.0;
    if (swscanf_s(buf, L"%lu %lf %lf", &ownerPid, &clock, &control) != 3) return false;
    if (ownerPid != GetCurrentProcessId()) return false;
    if (clock <= 0.0 || control <= 0.0) return false;
    clockCenter = clock;
    controlCenter = control;
    return true;
}

static bool g_notifyClipApplied = false;
static constexpr double kNotifyReferenceHeight = 1392.0;

// The old code used SPI_GETWORKAREA, which always describes the primary
// monitor. The notification window can now be on the 150%-scaled secondary
// taskbar, whose work area ends at y=1368 instead of y=1392. Use the monitor
// actually containing the notification so the taskbar edge stays the clip.
static bool GetNotifyWorkArea(HWND hwnd, RECT& work) {
    work = {};
    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    if (monitor && GetMonitorInfoW(monitor, &info)) { work = info.rcWork; return true; }
    return SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0) != 0;
}

// The taskbar layout fork publishes the ControlCenterButton center. In the
// default layout the two input-indicator buttons span 65px and their union
// center is exactly 81.5px left of the control-center center (measured both
// with DND off and with the DND-specific +4px right group shift on). Keep the
// input family's own layout untouched: this offset follows every state that
// moves both groups together, including the dynamic microphone layout.
static constexpr double kInputCenterFromControl = 81.5;

// The native quick-settings flyout slides behind the taskbar: the taskbar stays
// fully visible and its top edge is the aperture through which the panel rises
// and retracts. Notification center is a taller top-level window, so translating
// it made it paint OVER the taskbar. Clip it during motion to the work-area
// bottom so the taskbar edge is again the animation boundary.
static void ApplyNotifyClip(HWND hwnd, int targetY, int width, int height) {
    RECT work = {};
    GetNotifyWorkArea(hwnd, work);
    if (targetY <= 0 || targetY >= work.bottom || targetY >= height) {
        if (g_notifyClipApplied) {
            SetWindowRgn(hwnd, nullptr, TRUE);
            g_notifyClipApplied = false;
        }
        return;
    }
    int visibleHeight = work.bottom - targetY;
    if (visibleHeight >= height) {
        if (g_notifyClipApplied) {
            SetWindowRgn(hwnd, nullptr, TRUE);
            g_notifyClipApplied = false;
        }
        return;
    }
    HRGN rgn = CreateRectRgn(0, 0, width, visibleHeight);
    if (rgn) {
        if (SetWindowRgn(hwnd, rgn, TRUE) != 0) g_notifyClipApplied = true;
        else DeleteObject(rgn);
    }
}

static bool MoveNotifyRaw(HWND hwnd, int targetX, int targetY) {
    if (!hwnd || !IsWindow(hwnd)) return false;
    RECT r = {};
    if (!GetWindowRect(hwnd, &r)) return false;
    int w = r.right - r.left;
    int h = r.bottom - r.top;
    RECT work = {};
    GetNotifyWorkArea(hwnd, work);
    if (targetY >= work.bottom) {
        // Moving fully offscreen/hidden. Do this one synchronously FIRST, then
        // remove the region. Clearing the clip while an async earlier position
        // was still pending exposed the old window for a frame (flash).
        if (r.left != targetX || r.top != targetY) {
            if (!SetWindowPos(hwnd, nullptr, targetX, targetY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE)) return false;
        }
        if (g_notifyClipApplied) {
            SetWindowRgn(hwnd, nullptr, TRUE);
            g_notifyClipApplied = false;
        }
        return true;
    }
    if (r.left == targetX && r.top == targetY) {
        ApplyNotifyClip(hwnd, targetY, w, h);
        return true;
    }
    bool movingDown = targetY > r.top;
    if (movingDown) {
        // Shrinking the aperture before lowering the window is always safe.
        ApplyNotifyClip(hwnd, targetY, w, h);
    } else if (r.top >= work.bottom) {
        // First move from the hidden below-screen park upward. DWM can compose
        // between SetWindowPos and SetWindowRgn even on this thread, so pre-arm
        // an empty region: worst case one nearly invisible frame, never an
        // un-clipped frame that paints over the taskbar.
        HRGN empty = CreateRectRgn(0, 0, 0, 0);
        if (empty) {
            if (SetWindowRgn(hwnd, empty, TRUE) != 0) g_notifyClipApplied = true;
            else DeleteObject(empty);
        }
    }
    // Position and region must land in the same composition. Synchronous
    // SetWindowPos (with the QPC-timed/DwmFlush loop) is still 200 Hz but also
    // lets us clamp the region against the actual final top before painting.
    if (!SetWindowPos(hwnd, nullptr, targetX, targetY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE)) return false;
    if (!movingDown) {
        // Growing the aperture: old (smaller/empty) region already kept the
        // taskbar uncovered while moving up; apply the exact new bottom edge.
        ApplyNotifyClip(hwnd, targetY, w, h);
    }
    return true;
}

// High-fps (106 Hz) measurements of the native quick-settings flyout:
//   final visible bounds: top=528, bottom=1389 (height 861)
//   open : first visible top=790 (528+262), ~262px upward, ease-out cubic, ~265 ms; no fade
//   close: high-fps trace 3,9,19,33,52,77,109,149,199,262,315,415,560,724 -> hidden
//          at ~165ms after first movement; this is the whole 861px height retracting
//          behind the taskbar edge with a steep accelerating ease-in.
// The notification flyout is taller: final visible top=8, bottom=1390 (height 1382).
// Align its visible top origin with quick settings for open (8+782=790), and
// scale close travel by height: it retracts its full 1381px visible height behind
// the taskbar edge. Its progress follows the high-fps quick-close trace below,
// normalized to the panel height, so the same fraction remains visible at each
// instant (and at the end nothing remains above the taskbar edge).
// ShellExperienceHost's notification flyout normally fades in place. We keep it
// fully below the work area while that native fade runs, then reveal it at +782
// with the same ease-out curve. On dismissal we retract the full height behind
// the taskbar edge. Both motions clip at that edge so the taskbar stays in front.
static constexpr int kNotifySlideUpPx = 782;
static constexpr int kNotifySlideUpMs = 265;
static constexpr int kNotifyFadeWaitMs = 190;
static constexpr int kNotifySlideDownPx = 1381;
static constexpr int kNotifySlideDownMs = 165;
static constexpr int kNotifyForegroundPollMs = 5;

static HHOOK g_keyboardHook = nullptr;
static HHOOK g_mouseHook = nullptr;
static HMODULE g_selfModule = nullptr;
static std::atomic<bool> g_notifyInputGuard{false};
static std::atomic<HWND> g_guardNotify{nullptr};
static std::atomic<bool> g_guardCloseRequested{false};

static LRESULT CALLBACK NotifyKeyboardHook(int code, WPARAM wParam, LPARAM lParam) {
    if (code >= 0 && g_notifyInputGuard.load() && (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)) {
        auto* key = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);
        if (key && key->vkCode == VK_ESCAPE) {
            g_guardCloseRequested.store(true);
            return 1;
        }
    }
    return CallNextHookEx(g_keyboardHook, code, wParam, lParam);
}

static LRESULT CALLBACK NotifyMouseHook(int code, WPARAM wParam, LPARAM lParam) {
    if (code >= 0 && g_notifyInputGuard.load() &&
        (wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN)) {
        auto* mouse = reinterpret_cast<MSLLHOOKSTRUCT*>(lParam);
        HWND target = g_guardNotify.load();
        RECT r = {};
        if (mouse && target && GetWindowRect(target, &r) && !PtInRect(&r, mouse->pt)) {
            g_guardCloseRequested.store(true);
            return 1;
        }
    }
    return CallNextHookEx(g_mouseHook, code, wParam, lParam);
}

static void DisableNotifyInputGuard() {
    g_notifyInputGuard.store(false);
    g_guardNotify.store(nullptr);
    g_guardCloseRequested.store(false);
    if (g_keyboardHook) { UnhookWindowsHookEx(g_keyboardHook); g_keyboardHook = nullptr; }
    if (g_mouseHook) { UnhookWindowsHookEx(g_mouseHook); g_mouseHook = nullptr; }
}

static void EnableNotifyInputGuard(HWND hwnd) {
    g_guardCloseRequested.store(false);
    g_guardNotify.store(hwnd);
    g_notifyInputGuard.store(true);
    g_keyboardHook = SetWindowsHookExW(WH_KEYBOARD_LL, NotifyKeyboardHook, g_selfModule, 0);
    g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, NotifyMouseHook, g_selfModule, 0);
    if (!g_keyboardHook || !g_mouseHook) {
        wchar_t buf[160];
        swprintf_s(buf, L"notify input guard hook status kb=%p mouse=%p err=%lu", g_keyboardHook, g_mouseHook, GetLastError());
        LogText(buf);
    }
}

static ULONGLONG NowMicroseconds() {
    LARGE_INTEGER freq = {}, counter = {};
    static LARGE_INTEGER s_freq = [] { LARGE_INTEGER f = {}; QueryPerformanceFrequency(&f); return f; }();
    QueryPerformanceCounter(&counter);
    return static_cast<ULONGLONG>((counter.QuadPart * 1000000ULL) / s_freq.QuadPart);
}

// Normalized progress of the native quick-settings close, sampled from a
// 106 Hz capture. Times are ms since first detectable movement (frame 261 in
// quick_close_fast); progress = measured translation / whole flyout height(861).
// At the end the entire contents have retracted to the taskbar edge. We use a
// monotone cubic Hermite interpolation so 200 Hz samples are smooth, not stepped.
static double NotifyCloseProgress(double ms) {
    static const double times[] = {0.0, 12.2, 24.7, 37.3, 50.8, 62.3, 76.5, 88.4, 100.5, 112.7, 124.1, 134.2, 146.1, 156.4, 165.0};
    static const double prog[]  = {0.0, 0.0105, 0.0221, 0.0383, 0.0604, 0.0894, 0.1266, 0.1731, 0.2311, 0.3043, 0.3659, 0.4820, 0.6504, 0.8409, 1.0};
    constexpr int N = sizeof(times) / sizeof(times[0]);
    if (ms <= times[0]) return 0.0;
    if (ms >= times[N - 1]) return 1.0;
    int i = 0;
    while (i < N - 2 && ms > times[i + 1]) ++i;
    auto slope = [&](int k) -> double {
        if (k == 0) return (prog[1] - prog[0]) / (times[1] - times[0]);
        if (k == N - 1) return (prog[N - 1] - prog[N - 2]) / (times[N - 1] - times[N - 2]);
        double d0 = (prog[k] - prog[k - 1]) / (times[k] - times[k - 1]);
        double d1 = (prog[k + 1] - prog[k]) / (times[k + 1] - times[k]);
        if (d0 * d1 <= 0.0) return 0.0;
        double h0 = times[k] - times[k - 1], h1 = times[k + 1] - times[k];
        double w0 = 2.0 * h1 + h0, w1 = h1 + 2.0 * h0;
        return (w0 + w1) / (w0 / d0 + w1 / d1);
    };
    double h = times[i + 1] - times[i];
    double u = (ms - times[i]) / h;
    double u2 = u * u, u3 = u2 * u;
    double m0 = slope(i), m1 = slope(i + 1);
    return (2 * u3 - 3 * u2 + 1) * prog[i] + (u3 - 2 * u2 + u) * h * m0 +
           (-2 * u3 + 3 * u2) * prog[i + 1] + (u3 - u2) * h * m1;
}

static DWORD WINAPI WorkerThread(LPVOID) {
    HWND quick = nullptr;
    HWND notify = nullptr;
    HWND inputSwitch = nullptr;
    double clockCenter = 0.0, controlCenter = 0.0;
    double secondaryClockCenter = 0.0;
    bool haveAnchors = false;
    ULONGLONG lastAnchorRead = 0;
    ULONGLONG lastSecondaryAnchorRead = 0;
    enum class NotifyPhase { Hidden, OpeningWait, Opening, Open, Closing, ClosingDismiss };
    NotifyPhase phase = NotifyPhase::Hidden;
    HWND trackedNotify = nullptr;
    ULONGLONG phaseStart = 0;
    bool stateInitialized = false;
    const int hideY = GetSystemMetrics(SM_CYSCREEN) + 64;
    while (g_running.load()) {
        MSG hookMsg;
        while (PeekMessageW(&hookMsg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&hookMsg);
            DispatchMessageW(&hookMsg);
        }
        if (!quick || !IsWindow(quick)) quick = FindWindowW(L"ControlCenterWindow", nullptr);
        // Shell creates this window on demand and destroys it when the language
        // list closes. FindWindow also sees it while it is still hidden, so the
        // first SetWindowPos normally lands before the first visible frame.
        if (!inputSwitch || !IsWindow(inputSwitch)) inputSwitch = FindWindowW(L"Shell_InputSwitchTopLevelWindow", nullptr);
        // A newly started ShellExperienceHost may initially expose its CoreWindow
        // under a generic host title. Detect the narrow, tall foreground window.
        HWND foreground = GetForegroundWindow();
        if (foreground) {
            wchar_t cls[64] = {};
            RECT fr = {};
            if (GetClassNameW(foreground, cls, 64) && wcscmp(cls, L"Windows.UI.Core.CoreWindow") == 0 &&
                GetWindowRect(foreground, &fr) && fr.right - fr.left >= 300 && fr.right - fr.left <= 600 &&
                fr.bottom - fr.top >= 800) {
                notify = foreground;
            }
        }
        if (!notify || !IsWindow(notify)) notify = FindWindowW(L"Windows.UI.Core.CoreWindow", L"\u901a\u77e5\u4e2d\u5fc3");
        // GetTickCount64 only advances in ~15.6 ms steps on this machine even
        // after timeBeginPeriod; using it held each Y for 3 frames at 200 Hz and
        // then jumped. QPC gives a fresh, sub-millisecond position every frame.
        ULONGLONG now = NowMicroseconds();
        if (now - lastSecondaryAnchorRead > 150000ULL) {
            lastSecondaryAnchorRead = now;
            double secondary = 0.0;
            if (ReadSecondaryAnchor(secondary)) {
                if (secondary != secondaryClockCenter) {
                    wchar_t buf[160];
                    swprintf_s(buf, L"secondary anchor clock=%.2f", secondary);
                    LogText(buf);
                }
                secondaryClockCenter = secondary;
            }
        }
        bool notifyShown = IsActuallyShown(notify);
        bool anyShown = IsActuallyShown(quick) || notifyShown;
        if ((!haveAnchors || !anyShown) && (!haveAnchors || now - lastAnchorRead > 200000ULL)) {
            lastAnchorRead = now;
            double clock = 0.0, control = 0.0;
            if (ReadAnchors(clock, control)) {
                if (!haveAnchors || clock != clockCenter || control != controlCenter) {
                    wchar_t buf[256];
                    swprintf_s(buf, L"anchors clock=%.1f control=%.1f", clock, control);
                    LogText(buf);
                }
                clockCenter = clock;
                controlCenter = control;
                haveAnchors = true;
            }
        }
        if (haveAnchors) {
            MoveCentered(quick, controlCenter, L"quick");
            if (inputSwitch && IsWindow(inputSwitch)) MoveCentered(inputSwitch, controlCenter - kInputCenterFromControl, L"input");
        }
        if (haveAnchors && notify && IsWindow(notify)) {
            RECT nr = {};
            if (GetWindowRect(notify, &nr)) {
                int nw = nr.right - nr.left;
                int nh = nr.bottom - nr.top;
                if (nw >= 300 && nw <= 600 && nh >= 800) {
                    HMONITOR notifyMonitor = MonitorFromWindow(notify, MONITOR_DEFAULTTONEAREST);
                    MONITORINFO notifyMonitorInfo = {};
                    notifyMonitorInfo.cbSize = sizeof(notifyMonitorInfo);
                    bool isPrimaryNotify = true;
                    if (notifyMonitor && GetMonitorInfoW(notifyMonitor, &notifyMonitorInfo)) {
                        // Authoritative Windows monitor identity: never infer the
                        // primary screen from coordinates or resolution.
                        isPrimaryNotify = (notifyMonitorInfo.dwFlags & MONITORINFOF_PRIMARY) != 0;
                    }
                    double notifyAnchor = isPrimaryNotify ? clockCenter : secondaryClockCenter;
                    int targetX = static_cast<int>(std::lround(notifyAnchor - nw / 2.0));
                    // The secondary taskbar runs at 150% scaling: its notification
                    // window is 540x1368 instead of 360x1392. Keep the primary's
                    // measured travel ratios so the same slide is perceived.
                    int slideUpPx = static_cast<int>(std::lround(kNotifySlideUpPx * nh / kNotifyReferenceHeight));
                    int slideDownPx = static_cast<int>(std::lround(kNotifySlideDownPx * nh / kNotifyReferenceHeight));
                    if (notifyAnchor != 0.0) {
                    if (!stateInitialized) {
                        stateInitialized = true;
                        trackedNotify = notify;
                        if (notifyShown) { phase = NotifyPhase::Open; LogText(L"notify already open at init; animation bypassed"); }
                    } else if (notify != trackedNotify) {
                        DisableNotifyInputGuard();
                        trackedNotify = notify;
                        phase = NotifyPhase::Hidden;
                    }
                    switch (phase) {
                    case NotifyPhase::Hidden:
                        if (notifyShown) {
                            phase = NotifyPhase::OpeningWait;
                            phaseStart = now;
                            LogText(L"notify shown; holding below work area for native fade");
                        }
                        MoveNotifyRaw(notify, targetX, hideY);
                        break;
                    case NotifyPhase::OpeningWait:
                        if (!notifyShown) { phase = NotifyPhase::Hidden; break; }
                        MoveNotifyRaw(notify, targetX, hideY);
                        if (now - phaseStart >= static_cast<ULONGLONG>(kNotifyFadeWaitMs) * 1000ULL) {
                            phase = NotifyPhase::Opening;
                            phaseStart = now;
                            MoveNotifyRaw(notify, targetX, slideUpPx);
                            LogText(L"notify slide-up start");
                        }
                        break;
                    case NotifyPhase::Opening: {
                        if (!notifyShown) { phase = NotifyPhase::Hidden; MoveNotifyRaw(notify, targetX, hideY); LogText(L"notify hidden during slide-up"); break; }
                        double elapsed = static_cast<double>(now - phaseStart) / 1000.0;
                        double u = elapsed / kNotifySlideUpMs;
                        if (u > 1.0) u = 1.0;
                        double remain = 1.0 - u;
                        int y = static_cast<int>(std::lround(slideUpPx * remain * remain * remain));
                        MoveNotifyRaw(notify, targetX, y);
                        if (u >= 1.0) {
                            phase = NotifyPhase::Open;
                            EnableNotifyInputGuard(notify);
                            wchar_t buf[128];
                            swprintf_s(buf, L"notify slide-up done elapsed=%llums", static_cast<unsigned long long>(elapsed));
                            LogText(buf);
                        }
                        break;
                    }
                    case NotifyPhase::Open:
                        if (!notifyShown) {
                            DisableNotifyInputGuard();
                            phase = NotifyPhase::Hidden;
                            MoveNotifyRaw(notify, targetX, hideY);
                            LogText(L"notify cloaked while open");
                            break;
                        }
                        MoveNotifyRaw(notify, targetX, 0);
                        if (g_guardCloseRequested.exchange(false) || GetForegroundWindow() != notify) {
                            DisableNotifyInputGuard();
                            phase = NotifyPhase::Closing;
                            phaseStart = now;
                            MoveNotifyRaw(notify, targetX, 0);
                            LogText(L"notify slide-down start");
                        }
                        break;
                    case NotifyPhase::Closing: {
                        if (!notifyShown) { phase = NotifyPhase::Hidden; MoveNotifyRaw(notify, targetX, hideY); LogText(L"notify hidden before slide-down finished"); break; }
                        double elapsed = static_cast<double>(now - phaseStart) / 1000.0;
                        double progress = NotifyCloseProgress(elapsed);
                        int y = static_cast<int>(std::lround(slideDownPx * progress));
                        MoveNotifyRaw(notify, targetX, y);
                        if (elapsed >= kNotifySlideDownMs) {
                            // The window is now at +1392px, completely off the work area.
                            // Only now let the shell run its native fade-out/hide.
                            MoveNotifyRaw(notify, targetX, hideY);
                            PostMessageW(notify, WM_CLOSE, 0, 0);
                            phase = NotifyPhase::ClosingDismiss;
                            wchar_t buf[128];
                            swprintf_s(buf, L"notify slide-down done elapsed=%llums; dismissing offscreen", static_cast<unsigned long long>(elapsed));
                            LogText(buf);
                        }
                        break;
                    }
                    case NotifyPhase::ClosingDismiss:
                        MoveNotifyRaw(notify, targetX, hideY);
                        if (!notifyShown) {
                            phase = NotifyPhase::Hidden;
                            LogText(L"notify dismissed cleanly");
                        }
                        break;
                    }
                    }
                }
            }
        }
        // SetWindowPos only reaches DWM on a frame boundary. Sleeping arbitrary
        // short intervals made the movement step at ~60 Hz (16 coarse steps for
        // the whole slide). Sync the active animation loop to composition so a
        // 200 Hz display receives a new Y on every refresh, like the native XAML
        // quick-settings animation.
        bool animating = phase == NotifyPhase::OpeningWait || phase == NotifyPhase::Opening ||
                         phase == NotifyPhase::Closing || phase == NotifyPhase::ClosingDismiss;
        if (animating) DwmFlush(); else Sleep(kNotifyForegroundPollMs);
    }
    DisableNotifyInputGuard();
    return 0;
}

static void EnsureSecondaryAnchorHelper() {
    wchar_t localAppData[MAX_PATH] = {};
    DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return;
    std::wstring helper = std::wstring(localAppData) + L"\\TaskbarP1\\SecondaryAnchorProbe.exe";
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    // The helper is single-instance. If one is already sampling the secondary
    // taskbar, the new process exits immediately and the running one continues.
    if (CreateProcessW(helper.c_str(), nullptr, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else {
        wchar_t buf[320];
        swprintf_s(buf, L"secondary anchor helper launch failed err=%lu path=%s", GetLastError(), helper.c_str());
        LogText(buf);
    }
}

BOOL Wh_ModInit() {
    wchar_t temp[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, temp);
    if (n > 0 && n < MAX_PATH) {
        g_logPath = std::wstring(temp) + L"p1-flyout-anchor.log";
        g_anchorPath = std::wstring(temp) + L"p1-flyout-anchors.txt";
        g_secondaryAnchorPath = std::wstring(temp) + L"p1-secondary-clock-anchor.txt";
        DeleteFileW(g_logPath.c_str());
    }
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&NotifyKeyboardHook), &g_selfModule);
    LogText(L"mod init");
    EnsureSecondaryAnchorHelper();
    HMODULE winmm = LoadLibraryW(L"winmm.dll");
    if (winmm) {
        g_timeBeginPeriod = reinterpret_cast<UINT (WINAPI*)(UINT)>(GetProcAddress(winmm, "timeBeginPeriod"));
        g_timeEndPeriod = reinterpret_cast<UINT (WINAPI*)(UINT)>(GetProcAddress(winmm, "timeEndPeriod"));
        if (g_timeBeginPeriod) g_timeBeginPeriod(1);
    }
    g_running.store(true);
    g_worker = CreateThread(nullptr, 0, WorkerThread, nullptr, 0, nullptr);
    return g_worker != nullptr;
}

void Wh_ModUninit() {
    g_running.store(false);
    if (g_worker) {
        WaitForSingleObject(g_worker, 2000);
        CloseHandle(g_worker);
        g_worker = nullptr;
    }
    if (g_timeEndPeriod) g_timeEndPeriod(1);
    LogText(L"mod uninit");
}
