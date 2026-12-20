// ---------------------------------------------------------------------------
// xaml-diag.h - XAML 诊断（TAP）模块接口
// 实现：src/xaml-diag.inc（Lead 负责），改写自 m417z/windows-11-taskbar-styler
// 与 TranslucentTB 的 ExplorerTAP（均为 GPL-3.0）。
//
// 原理：
//   1. 找出任务栏的 XAML 宿主窗口（DesktopWindowContentBridge 等）；
//   2. 在该窗口线程标记初始化；
//   3. 调用 Windows.UI.Xaml.dll!InitializeXamlDiagnosticsEx，传入本 mod DLL 路径
//      与 CLSID，XAML 会通过 DllGetClassObject 创建 IObjectWithSite 站点对象；
//   4. 站点对象拿到 IXamlDiagnostics，注册 IVisualTreeServiceCallback2，
//      之后即可收到视觉树元素增删事件，并通过 GetIInspectableFromHandle 拿到
//      真实的 XAML 元素（FrameworkElement），进而用 SetValue 改属性。
// ---------------------------------------------------------------------------
namespace XamlDiag {

struct Callbacks {
    // 元素加入视觉树（在 XAML UI 线程回调）
    void (*onElementAdded)(void* ctx, InstanceHandle handle, WinRtInspectable const& element);
    // 元素离开视觉树
    void (*onElementRemoved)(void* ctx, InstanceHandle handle);
};

// 传给 hooks.inc 的注册表钩子使用：在 AdviseVisualTreeChange 期间报告
// DisableCompositionDiag=1，避免 XAML 组合诊断的多线程堆损坏 bug。
extern thread_local bool g_reportCompositionDiagAsDisabled;

// 在目标窗口所在线程上调用一次，标记该线程参与样式应用。
// 必须在 XamlDiag::Start 之前对每个相关线程调用。
bool InitializeForCurrentThread();

// 在目标窗口所在线程上调用，撤销本线程的初始化标记（不负责还原样式，
// 样式还原由样式引擎的 EngineRestoreAllForCurrentThread 完成）。
void UninitializeForCurrentThread();

// 全局注入 XAML 诊断并开始接收回调（每个进程一次）。
// 返回 true 表示注入成功或已经启动。
bool Start(Callbacks const& callbacks, void* ctx);

// 停止接收回调并反注册。
void Stop();

}  // namespace XamlDiag