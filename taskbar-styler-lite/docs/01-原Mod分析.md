# 01 - 原版 Windows 11 Taskbar Styler 架构与实现分析

> **分析对象**：本机已安装的 Windows 11 Taskbar Styler v1.10 源码
> C:\ProgramData\Windhawk\ModsSource\windows-11-taskbar-styler.wh.cpp（20,769 行 / 1,172,588 字节，
> 编译产物 windows-11-taskbar-styler_1.10_302645.dll 2,328,576 字节）。
>
> **分析方式**：只读源码 + 本机运行态取证（Windhawk 注册表配置、explorer.exe 已加载模块列表）+
> 上游公开资料检索。**未启用/禁用/修改任何 mod，未改动系统设置，未修改 ProgramData 下的源码。**
>
> **行号约定**：如无特别说明，L12345-12366 均指上述 v1.10 源码的行号区间；L12345 指单行。
> 行号会随上游版本变化（本机记录的上游最新版为 1.11.1，见 §7）。
>
> **配套阅读**：[00-项目契约.md](00-项目契约.md)

## TL;DR（一页结论）

- 原版是一个 **约 2 万行的单文件 Windhawk mod**，其中约一半（L642-10825，55 个内置主题、2,402 条
  目标规则）是纯数据；真正有技术含量的是约 800 行的 XAML 诊断 plumbing/线程初始化、约 4,500 行的
  样式引擎与设置解析，再外加约 3,500 行的附加功能（模糊笔刷、click-through、远程图片、遥测）。
- 核心链路固定为：**Hook 窗口创建 → 在任务栏 UI 线程初始化 → InitializeXamlDiagnosticsEx 注入 TAP
  → DllGetClassObject/IObjectWithSite 拿到 IXamlDiagnostics → AdviseVisualTreeChange 收元素增删
  → GetIInspectableFromHandle 拿 FrameworkElement → 用 Style/Setter 技巧解析属性名并 SetValue。**
- 它的样式引擎本质上是「**选择器匹配 + 惰性把属性字符串解析成 DependencyProperty + 记录原值/恢复**」，
  难点几乎都集中在 **XAML 的线程亲和性、宿主版本差异、崩溃 workaround 和资源生命期**，而不是选择器语法本身。
- 原版至少有 **6 个针对真实崩溃/挂起的兜底**（新线程 Advise、composition diagnostics 屏蔽、BackgroundFill
  延迟写入、VSG 取组保护、诊断引用延迟释放、外部写入接管），我们 v1 若照抄简化版，必须至少保留前四个中
  与自身目标相关的部分（详见 §8）。
- 对本项目最重要的结论：**原 mod 当前在本机是启用并在 explorer 里加载的**（§7.1）。XAML 诊断同进程
  只能有一个消费者，测试我们 mod 前必须先禁用原 mod；否则原 mod 的 "alert" 策略可能弹框拦截我们的注入，
  而 "block" 实现会返回 S_OK 制造"注入成功"的假象。契约 §6 已经写了这条，本文用代码证据解释原因。

---

## 1. 它是什么：Windhawk mod 的单文件结构

### 1.1 定位与元数据

文件头 L1-13 是 Windhawk 的元数据段：

    // ==WindhawkMod==
    // @id              windows-11-taskbar-styler
    // @name            Windows 11 Taskbar Styler
    // @version         1.10
    // @author          m417z
    // @include         explorer.exe
    // @architecture    x86-64
    // @compilerOptions -lcomctl32 -lgdi32 -lole32 -loleaut32 -lruntimeobject -lshlwapi
    // ==/WindhawkMod==

要点：

| 元数据 | 值 | 含义 |
| --- | --- | --- |
| @include | explorer.exe | 只注入资源管理器进程；任务栏 XAML 就在 explorer 里 |
| @architecture | x86-64 | 只支持 64 位 |
| @compilerOptions | 5 个系统库 | 主要是 COM/WinRT 激活（ole32/oleaut32/runtimeobject）、GDI（gdi32）、shlwapi 等链接需求 |
| 许可证 | GPL-3.0 | L15 明示；L501-509 声明 XAML 诊断与 XamlBlurBrush 代码来自 TranslucentTB（GPL-3.0） |

Windhawk 的 .wh.cpp 是**单文件**格式：元数据、README、设置 schema 都是"注释块"，随源码一起编译。
本文件的完整段落划分是：

| 行号 | 段 | 说明 |
| --- | --- | --- |
| L1-13 | ==WindhawkMod== | 元数据 |
| L15-21 | 许可证与仓库链接 | 上游 m417z/my-windhawk-mods、issue 仓库 ramensoftware/windhawk-mods |
| L23-511 | ==WindhawkModReadme== | C 注释包裹的 Markdown 说明（主题列表、选择器/样式/资源变量/动态变量语法、消费者冲突说明） |
| L513-619 | ==WindhawkModSettings== | Windhawk 设置 UI 的 YAML schema |
| L621-629 | #include 起步 | commctrl.h、xamlom.h（诊断接口）、winrt/Windows.UI.Xaml.h |
| L631-640 | 主题数据类型 | ThemeTargetStyles / Theme |
| L642-10825 | 内置主题数据 | // clang-format off 包住，55 个 const Theme，2,402 条 ThemeTargetStyles |
| L10915-10958 | 全局初始化标记 | ElementId、g_initialized/g_initializedForThread、composition diag 开关 |
| L10960-11446 | winrt/TAP plumbing | 用 #pragma region 分成 winrt_hpp、visualtreewatcher_*、tap_*、simplefactory_hpp、module_cpp、api_cpp，明显是从 ExplorerTAP 移植过来的段落结构 |
| L11448-20769 | 主逻辑 | 类型定义、样式引擎、选择器/设置解析、hooks、生命周期 |

### 1.2 设置 YAML（schema）与六个设置项

L513-619 定义了 Windhawk 设置界面（$name/$description/$options 是 UI 文案与下拉项）：

| 设置键 | 类型 | 行号 | 用途 |
| --- | --- | --- | --- |
| theme | 字符串下拉，默认 ""（None） | L515-578 | 55 个内置主题 + "None" |
| styleConstants | 字符串数组 | L579-584 | 样式常量，格式 名称=值 |
| controlStyles | 对象数组，每项 {target, styles[]} | L585-590 | 用户自定义目标/样式，优先级高于主题 |
| themeResourceVariables | 字符串数组 | L591-600 | 资源变量，Key=Value / Key@Dark=Value / Key:=XAML |
| clickThroughTaskbar | bool，默认 false | L601-606 | 空白任务栏区域点击穿透 |
| xamlDiagnosticsHandling | 枚举，默认 alert | L607-617 | 与其它 XAML 诊断消费者的冲突策略：alert/block/allow |

一个容易忽略的事实：**设置是"注释里的 YAML"，由 Windhawk 在编译/安装期解析成设置页；运行时只能用
Wh_GetStringSetting(L"controlStyles[%d].styles[%d]") 这种索引式 API 逐项读取**（见
ProcessSingleTargetStylesFromSettings，L19319-19358），没有结构化对象。这也是为什么原版所有
"主题/常量/资源变量"都是 C++ 静态数组：**Windhawk 设置 schema 表达不了嵌套的主题数据**，所以主题
只能硬编码进源码。

### 1.3 README 的结构

L23-511 的 README 是本项目最好的语法规范来源，章节行号：

| 行号 | 章节 |
| --- | --- |
| L25-31 | 标题与相关 mod |
| L32-212 | 内置主题列表（每个主题一张截图 + 指南链接） |
| L214-293 | Advanced styling：Control styles 的目标/样式语法、WindhawkBlur、// 注释 |
| L296-341 | 示例：圆角、运行指示条、渐变背景、隐藏开始按钮/通知图标 |
| L343-413 | Style variables（{{}} 动态变量，v1.10 新特性） |
| L415-461 | Resource variables（覆盖资源、@Dark/@Light 主题资源、:= XAML） |
| L463-481 | Style constants（$名称） |
| L483-499 | XAML 诊断消费者冲突说明 |
| L501-509 | 实现致谢（ExplorerTAP / XamlBlurBrush 来自 TranslucentTB） |

### 1.4 与"我们自己的单文件"差异

我们的项目（[docs/00-项目契约.md](00-项目契约.md) §3）是把多个 .inc 片段拼接成 .wh.cpp，
主题由 themes/*.json 经 build.ps1 生成 themes.inc。原版则是**全部手写在一个文件里**。
两者的产物形态一致（都是单个 .wh.cpp），但组织方式不同——原版适合"一次成型的成品"，我们适合
"多人并行 + JSON 主题"。**这不影响功能，只影响可维护性**；分析原版时可以直接按段落对应到我们的模块：

| 原版段落 | 我们的模块 |
| --- | --- |
| L1-619 | src/meta.wh.cpp |
| L621-640、L11451-11525、全局状态 | src/bootstrap.inc |
| L15158-16262、L18881-19317 | src/selector.h + src/selector.inc |
| L10960-11446、L19999-20081、L20119-20401 | src/xaml-diag.h + src/xaml-diag.inc |
| L11527-12303、L16010-17822、L18375-18879 | src/style-engine.inc |
| L642-10825 | themes/*.json → src/themes.inc |
| L20083-20769 | src/hooks.inc |

---

## 2. 核心机制：为什么、以及如何使用 XAML 诊断

### 2.1 为什么必须用 XAML 诊断

任务栏表面上是 Win32 窗口（Shell_TrayWnd），实际 UI 是 explorer 进程里的一棵 **XAML 视觉树**
（Windows.UI.Xaml 的 island，宿主窗口是 Windows.UI.Composition.DesktopWindowContentBridge）。
公开 Win32 API 只能拿到窗口，拿不到 XAML 元素；UIA 只能读辅助功能树、不能修改属性。原版需要的是：

1. **元素增删通知**（任务栏按钮是动态创建的）；
2. **真实元素对象**（FrameworkElement/DependencyObject），从而能 ReadLocalValue/SetValue；
3. 不依赖注入 UI 线程的额外消息循环。

XAML 诊断（XAML Diagnostics）原本是 Visual Studio 调试器用的 TAP（Tooling Assistance Provider）机制，
恰好提供这三样东西：IVisualTreeService3::AdviseVisualTreeChange 回调 + IXamlDiagnostics::
GetIInspectableFromHandle 把 InstanceHandle 还原成 XAML 对象。代价是**每个进程只能有一个诊断消费者**
（README L483-499）。

### 2.2 注入链路（源码级）

    Windhawk 注入 mod DLL（@include explorer.exe）
      ├─ Wh_ModInit (L20612): 装 CreateWindowExW / CreateWindowInBand(+Ex) / LoadLibraryExW /
      │                       RegOpenKeyExW / RegQueryValueExW 钩子；HookInitializeXamlDiagnosticsEx
      ├─ 窗口创建钩子 (L20121/L20159/L20199) → OnWindowCreated (L20083)
      │    ├─ 发现 Shell_TrayWnd 下的 DesktopWindowContentBridge
      │    └─ 发现 XamlExplorerHostIslandWindow / Shell_InputSwitchTopLevelWindow
      ├─ RunFromWindowThread (L20033): 把 proc 投递到目标窗口所属 UI 线程执行
      │    ├─ InitializeForCurrentThread (L20008): 标记 thread_local 初始化 + 解析规则
      │    └─ InitializeSettingsAndTap (L20020): 全局只做一次 → InjectWindhawkTAP (L11395)
      ├─ InjectWindhawkTAP: LoadLibrary("Windows.UI.Xaml.dll")
      │    → GetProcAddress("InitializeXamlDiagnosticsEx")
      │    → 循环尝试 VisualDiagConnection1..N，直到返回值不是 ERROR_NOT_FOUND
      │    → 传入本 DLL 路径 + CLSID_WindhawkTAP
      ├─ XAML 回调本 DLL 的 DllGetClassObject (L11352) → SimpleFactory (L11315) → WindhawkTAP (L11262)
      │    → IObjectWithSite::SetSite(L11276) 收到站点对象 → site.as<IXamlDiagnostics>()
      └─ VisualTreeWatcher (L11027): 新线程调用 AdviseVisualTreeChange (L11073-11098)
           → OnVisualTreeChange(Add) (L11151)
                FromHandle (L11048) → GetIInspectableFromHandle → IInspectable
                → try_as<FrameworkElement> → ApplyCustomizations (L18523)
           → OnVisualTreeChange(Remove) → CleanupCustomizations (L18791)

关键代码摘录：

    // L11428-11439：连接名靠“逐个试”
    HRESULT hr;
    for (int i = 0; i < 10000; i++) {
        WCHAR connectionName[256];
        wsprintf(connectionName, L"VisualDiagConnection%d", i + 1);
        hr = ixde(connectionName, GetCurrentProcessId(), L"", location,
                  CLSID_WindhawkTAP, nullptr);
        if (hr != HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) break;
    }

    // L11276-11296：站点对象拿到 IXamlDiagnostics；FreeLibrary 抵消注入时的引用计数
    HRESULT WindhawkTAP::SetSite(IUnknown *pUnkSite) try {
        if (g_visualTreeWatcher) { ... }                  // 只保留一个 watcher
        site.copy_from(pUnkSite);
        if (site) {
            FreeLibrary(GetCurrentModuleHandle());        // Decrease refcount increased by InitializeXamlDiagnosticsEx
            g_visualTreeWatcher = winrt::make_self<VisualTreeWatcher>(site);
        }
        return S_OK;
    }

    // L11048-11053：handle → IInspectable（唯一官方入口）
    wf::IInspectable FromHandle(InstanceHandle handle) {
        wf::IInspectable obj;
        winrt::check_hresult(m_XamlDiagnostics->GetIInspectableFromHandle(
            handle, reinterpret_cast<::IInspectable**>(winrt::put_abi(obj))));
        return obj;
    }

    // L11183-11199：Add 回调里真正的分发
    if (mutationType == Add) {
        const auto inspectable = FromHandle(element.Handle);
        auto elementId = GetOrCreateElementId(element.Handle, inspectable);
        auto frameworkElement = inspectable.try_as<wux::FrameworkElement>();
        if (frameworkElement) {
            ...
            ApplyCustomizations(elementId, frameworkElement, element.Type);
        } else {
            HandleClickThroughIslandRoot(inspectable);      // 非 FrameworkElement 留给 click-through
        }
    }

### 2.3 线程模型

原版对"线程"的约束非常硬，理解它是读懂整个引擎的前提：

1. **进程级一次**：g_initialized 是 std::atomic<bool>（L10827），InitializeSettingsAndTap
   用 exchange(true) 防止重复注入 TAP（L20020-20028）。
2. **UI 线程级初始化**：thread_local bool g_initializedForThread（L10828），在
   InitializeForCurrentThread（L20008-20018）里置位。OnVisualTreeChange 一进来就检查：

       // L11172-11176
       if (!g_initializedForThread) {
           Wh_Log(L"Not initialized for thread %u", GetCurrentThreadId());
           return S_OK;
       }

   原因是任务栏可分布在多个 XAML island（主任务栏、副屏任务栏、XAML 宿主窗口），每个 island
   有自己的 UI 线程；**XAML 对象是线程亲和的（winrt::non_agile）**，在错误线程操作会崩溃或
   抛 RPC_E_WRONG_THREAD。
3. **所有 thread_local 状态**都是"每 UI 线程一份"，包括元素 id 表、元素定制状态、元素树节点池、
   样式变量状态、图片追踪、click-through 状态、诊断引用释放队列等（例如 L11815、L11893、
   L11905、L12082-12115、L12166-12171、L12324-12338、L12361-12410）。
4. **跨线程执行**：RunFromWindowThread（L20033-20081）用 RegisterWindowMessage +
   WH_CALLWNDPROC 全局钩子 + SendMessage 把闭包投递到目标窗口线程。这样即使 mod 的加载线程
   不是 UI 线程，也能安全地初始化 XAML 状态：

       // L20054-20078（节选）
       HHOOK hook = SetWindowsHookEx(WH_CALLWNDPROC,
           [](int nCode, WPARAM wParam, LPARAM lParam) -> LRESULT {
               if (nCode == HC_ACTION) {
                   const CWPSTRUCT* cwp = (const CWPSTRUCT*)lParam;
                   if (cwp->message == runFromWindowThreadRegisteredMsg) {
                       auto* param = (RUN_FROM_WINDOW_THREAD_PARAM*)cwp->lParam;
                       param->proc(param->procParam);
                   }
               }
               return CallNextHookEx(nullptr, nCode, wParam, lParam);
           }, nullptr, dwThreadId);
       SendMessage(hWnd, runFromWindowThreadRegisteredMsg, 0, (LPARAM)&param);

### 2.4 为什么 ADVISE 要开新线程、为什么要屏蔽 composition diagnostics

两个非常典型的"XAML 诊断历史坑"，值得我们在自己的 xaml-diag 模块里保留：

1. **AdviseVisualTreeChange 会挂起**：注释 L11075-11077 明确说，从当前线程调用有时会卡死在
   Advising::RunOnUIThread；改成 CreateThread 后成功（L11078-11093）。失败时弹"是否重启
   Explorer"对话框（PromptToRestartExplorer，L10846-10913）。
2. **composition diagnostics 的多线程堆损坏**：注释 L10949-10958 解释，XAML 每次加
   DirectComposition visual 都会重建一个进程级的 visual tree walker 且**不加锁**，两个 UI 线程同时
   进入会破坏堆。原版的规避方式很"黑"：
   - 只用"元素增删"回调，不需要 composition diagnostics；
   - 在调用 AdviseVisualTreeChange 前后用 thread_local bool g_reportCompositionDiagAsDisabled
     置位（L11083-11085）；
   - 同时 hook RegOpenKeyExW/RegQueryValueExW，在标志置位期间把
     HKLM\Software\Microsoft\XAML\Debug 和 DisableCompositionDiag 伪装成"存在且为 1"
     （L20345-20401）。XAML 只在 Advise 期间读一次该值并缓存，所以"答一次"就够。

> 我们的 [docs/00-项目契约.md](00-项目契约.md) §4.3 的 xaml-diag.h 已经预留了
> g_reportCompositionDiagAsDisabled，说明 Lead 已计划移植这段；实现时注意它必须和
> **注册表钩子 + Advise 期间置位**三件套一起才有意义，单独一个 thread_local 变量没有效果。

### 2.5 元素身份：为什么不能直接用 InstanceHandle

InstanceHandle 本质是元素的接口指针地址；元素销毁后地址可能被复用。源码在 L10915-10919
和 L11896-11905 解释了这一点，并引入 ElementId（uint64_t，永不复用）作为内部键；
GetOrCreateElementId（L11908）用 (handle → {id, weak_ref}) 校验"这个 handle 现在是否还是
同一个元素"。**这是 Remove 回调清理、样式变量依赖、诊断引用延迟释放的正确性基础。**
契约 §4.3 的回调接口只给了 InstanceHandle，实现 style-engine 时建议增加类似的稳定 id 映射，
否则元素复用场景（虚拟化列表、任务栏重建）会出现"清理错元素/漏清理"。

---

## 3. 样式系统

### 3.1 Target 选择器

语法规范在 README L235-270，实现集中在 L18976-19317。

| 语法 | 含义 | 实现位置 |
| --- | --- | --- |
| Class / Class#Name | 运行时类名 / 类名 + x:Name | ElementMatcherFromString L18976-19069 |
| Class#Name[2] | 父元素下从 1 开始的子元素序号 | L19035-19037，匹配 L15949-15961 |
| Class[Prop=Value] | 本地值等于指定值；值类型受限（基本类型/枚举） | 解析 L19023-19057，匹配 L15963-15990 |
| A > B > C | 父级链；> 按精确的 " > " 拆分 | SplitStringView(target, L" > ") L19207 |
| A > * > B | 任意中间祖先；只能出现在中间、不能相邻、可回溯 | 校验 L19228-19243，匹配 L16050-16069 |
| :root > A | 断言 A 没有父元素；必须最左、后接非 * | 校验 L19245-19261，匹配 L16042-16048 |
| Class@VisualStateGroup | 指定视觉状态组（目标或任一父级，整个 target 只能一个） | 解析 L19014-19021，校验 L19264-19271 |
| T1, T2 | 顶层逗号分隔多目标；[] 内逗号不拆 | SplitTargetString L19173-19200，AddElementCustomizationRules L19300-19317 |
| // 开头 | 忽略（目标/样式/常量/资源变量均适用） | L19328-19331、L19344-19346、L18920-18923、L19363-19366 |

**类型名的两个便利规则**（AdjustTypeName L19143-19169）：

    // L19143-19169（节选）
    if (type.find_first_of(L".:") == type.npos) {
        if (type == L"Rectangle") return L"Windows.UI.Xaml.Shapes.Rectangle";
        return L"Windows.UI.Xaml.Controls." + std::wstring{type};
    }
    if (type.starts_with(L"taskbar:"))    return L"Taskbar." + type.substr(8);
    if (type.starts_with(L"systemtray:")) return L"SystemTray." + type.substr(11);
    if (type.starts_with(L"udk:"))        return L"WindowsUdk.UI.Shell." + type.substr(4);
    if (type.starts_with(L"muxc:"))       return L"Microsoft.UI.Xaml.Controls." + type.substr(5);

即：裸 Rectangle/Border/Grid 自动补 Windows.UI.Xaml.Shapes./Controls.，短前缀可替代长命名空间。
内置主题大量使用这种简写（如 L651 的 MenuFlyoutPresenter > Border）。

**匹配是单向、一次性的**：README L269-270 明确写 "The target is evaluated only once"，元素属性/
序号后来变化不会重新评估。这对我们是约束而非缺陷：MatchTarget 只在 Add 回调里调用即可。

**匹配的容错**：TestElementMatcher 的类名比较同时接受"运行时类名"和"回调里带来的
element.Type"（L15939-15942），后者是 XAML 诊断报告的声明类型。某些内部类型两者不一致，
这也是 §4.1 fallback 类型机制的来源。

### 3.2 样式规则语法

| 语法 | 含义 | 实现位置 |
| --- | --- | --- |
| Prop=Value | 普通属性值，交给 XAML Setter 解析 | ParseRule L19075-19141 |
| Prop:=XAML | := 表示右侧是 XAML 片段（可多行） | L19124-19127，构造 Setter 见 L15591-15600 |
| Prop:= | 清空本地值（ClearValue） | L15626-15628 → UnsetValue → L15062-15069 |
| $名称 | 样式常量，前面已定义 | ApplyStyleConstants L18884-18915 |
| Prop@State=Value | 仅在名字为 State 的视觉状态下生效 | 解析 L19129-19133，应用 L17580-17585 |
| Prop=>Var | 捕获规则：读属性值发布为样式变量（v1.10 新特性） | L19084-19119 |
| <WindhawkBlur .../> | 内置模糊笔刷 XAML 对象 | L15214-15464 + L12572-13977 |
| {{表达式}} | 动态值（变量/算术/比较/三元/min/max/skip()） | README L343-413，求值器 L16305-16906 |

一条样式规则的解析非常"朴素"——按第一个 = 拆成属性名和值，再按 :/@/> 标记分流：

    // L19084-19133（节选）
    if (!value.empty() && value.front() == L'>') {        // 捕获规则 Property=>VarName
        ...
        return CaptureRule{std::wstring(trimmedPropertyName),
                           std::wstring(trimmedVarName)};
    }
    ...
    if (!name.empty() && name.back() == L':') {           // := XAML 值
        result.isXamlValue = true;
        name = name.substr(0, name.size() - 1);
    }
    auto atPos = name.find(L'@');                          // @视觉状态
    if (atPos != name.npos) {
        result.visualState = TrimStringView(name.substr(atPos + 1));
        name = name.substr(0, atPos);
    }

**视觉状态**的匹配规则（L17580-17585）：先用当前状态名找规则，找不到再退到空字符串 ""
的"默认规则"；状态切换时 CurrentStateChanged 会重新应用整组规则（L17640-17761）。细节上还有个
"只在旧状态也无规则时才回退"的判断（L17680-17691），避免视觉状态切换时误清默认值。

**样式常量**（L18884-18974）：

    // L18943-18953：按名字长度从长到短插入，保证长名先替换；同长度新定义插到前面从而覆盖旧值
    auto insertIndex = std::lower_bound(
        result.begin(), result.end(), sc,
        [](const StyleConstant& a, const StyleConstant& b) {
            return a.first.size() > b.first.size();
        });
    result.insert(insertIndex, std::move(sc));

常量来源顺序：**主题自带的 styleConstants 先加载，用户设置的 styleConstants 后加载**
（L18955-18971），因此用户同名常量覆盖主题常量。主题字符串在 L19842 处就展开常量，
用户样式在 L19349-19350 处展开。

### 3.3 资源变量

README L415-461；实现 L19360-19647，类型定义 L12305-12333。

| 写法 | 行为 | 实现 |
| --- | --- | --- |
| Key=Value | 覆盖已存在的资源；沿用原资源的类型做转换 | L19472-19521 |
| Key:=<XAML> | 用 XAML 解析出任意对象后写入 | L19419-19431、L19510-19512 |
| Key={ThemeResource Other} | 引用另一个资源，并在系统主题色变化时刷新 | L19387-19393、L19524-19562 |
| Key@Dark=Value / Key@Light=Value | 建独立的主题字典 ThemeDictionaries["Dark"/"Light"] | L19395-19414、L19628-19635 |

    // L19398-19414：@Dark/@Light 后缀
    auto atPos = keyPart.find(L'@');
    if (atPos != keyPart.npos) {
        key = TrimStringView(keyPart.substr(0, atPos));
        auto themePart = TrimStringView(keyPart.substr(atPos + 1));
        if (themePart == L"Dark")       theme = ResourceVariableTheme::Dark;
        else if (themePart == L"Light") theme = ResourceVariableTheme::Light;
        else { Wh_Log(...); return std::nullopt; }
    }

实现细节：

- **覆盖已有资源时必须记录原值**（g_originalResourceValues，L12328-12330），禁用/重载时恢复
  （L19880-19900）。对 Key@Dark/@Light 新建的字典则整体从 MergedDictionaries 移除
  （L19892-19899）。
- 值的类型转换：对已存在资源，取它的运行时类名（必要时剥掉 IReference<T>），用
  XamlBindingHelper::ConvertValue(TypeName{类名}, box_value(字符串)) 转成正确类型
  （L19488-19507）。这比"自己猜是 double/int/Color"可靠。
- 资源变量条目顺序：**主题的 themeResourceVariables 先、用户设置后**（L19569-19592），
  合并时**倒序遍历 + 跳过已存在的键**（L19607-19626），从而用户覆盖主题。
- 合并字典的时机：**第一个元素被 Add 时才合并**（L18526-18531），因为窗口创建早期合并会被
  XAML 初始化重置。

### 3.4 内置主题的组织

数据结构只有三个类型（L631-640）：

    struct ThemeTargetStyles {
        PCWSTR target;
        std::vector<PCWSTR> styles;
    };
    struct Theme {
        std::vector<ThemeTargetStyles> targetStyles;
        std::vector<PCWSTR> styleConstants;
        std::vector<PCWSTR> themeResourceVariables;
    };

一个主题 = 一组 target + styles，外加可选的样式常量/资源变量。例如 TranslucentTaskbar
（L644-671）：

    const Theme g_themeTranslucentTaskbar = {{
        ThemeTargetStyles{L"Taskbar.TaskbarFrame > Grid#RootGrid > Taskbar.TaskbarBackground > Grid > Rectangle#BackgroundFill", {
            L"Fill:=$CommonBgBrush"}},
        ...
    }, {
        L"CommonBgBrush=<WindhawkBlur BlurAmount=\"18\" TintColor=\"#25323232\"/>",
    }};

规模统计（本文用 grep 实测）：

| 指标 | 数值 |
| --- | --- |
| const Theme g_theme* 定义 | **55** 个（含 variant） |
| ThemeTargetStyles{ 规则条目 | **2,402** 条 |
| 主题数据行号区间 | L642-10825（约 10,184 行，占全文件 49%） |
| 设置下拉项 | 55 个主题 + None（L521-578） |

主题选择是 ProcessAllStylesFromSettings 里一个 55 分支的 if/else if 链（L19708-19830），
其中 Squircle 会按 OS 功能开关（feature id 48660958，L19717-19723）选用"天气在右"的变体。
IsOsFeatureEnabled 通过 ntdll!RtlQueryFeatureConfiguration 查询（L19649-19706），这是
"同一主题在不同 Windows 版本/功能开关下需要不同规则"的典型补丁方式。

**规则优先级**（重要）：FindElementPropertyOverrides **倒序遍历规则数组**，并用
propertiesAdded 保证同一个 DependencyProperty **先遇到的（即后添加的）规则生效**
（L16016-16111）。而添加顺序是"主题 → 用户 controlStyles"（L19833-19864），
所以 **用户设置覆盖主题**。同一 target 的多条样式里，同一属性的后一条覆盖前一条。

---

## 4. 关键实现技巧详解

### 4.1 用 Style/Setter 把属性名解析成 DependencyProperty

XAML 没有公开"按名字查 DependencyProperty"的 API，原版的技巧是：**拼一段最小的 XAML，
交给 XamlReader::Load 解析成 Style，再读 Setter.Property() / Setter.Value()**。
这是整个 mod 最核心的 trick，行号 L15466-15541：

    // L15466-15514（节选）
    Style GetStyleFromXamlSetters(const std::wstring_view type,
                                  const std::wstring_view xamlStyleSetters) {
        std::wstring xaml = LR"(<ResourceDictionary
            xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" ...)";
        if (auto pos = type.rfind('.'); pos != type.npos) {
            auto typeNamespace = std::wstring_view(type).substr(0, pos);
            auto typeName = std::wstring_view(type).substr(pos + 1);
            xaml += L"\n    xmlns:windhawkstyler=\"using:";
            xaml += EscapeXmlAttribute(typeNamespace);
            xaml += L"\">\n    <Style TargetType=\"windhawkstyler:";
            xaml += EscapeXmlAttribute(typeName);
            xaml += L"\">\n";
        } else {
            xaml += L">\n    <Style TargetType=\"";
            xaml += EscapeXmlAttribute(type);
            xaml += L"\">\n";
        }
        xaml += xamlStyleSetters;
        xaml += L"    </Style>\n</ResourceDictionary>";
        ...
        auto resourceDictionary = Markup::XamlReader::Load(xaml).as<ResourceDictionary>();
        auto [styleKey, styleInspectable] = resourceDictionary.First().Current();
        return styleInspectable.as<Style>();
    }

要点与坑：

- **点分类名需要 xmlns:windhawkstyler="using:命名空间"**。裸类型名（如 Border）走默认
  Windows.UI.Xaml.Controls 命名空间。
- 属性名和值里的 & < > " 必须转义（EscapeXmlAttribute，L15159-15186）。
- 拿到 Style 后按 Setter 顺序回读：值规则和捕获规则**合并成一次解析**（L15560-15607），
  动态规则/捕获规则先用 Value="{x:Null}" 占位，只为拿到 DependencyProperty（L15584-15586）。
- 解析失败会抛 winrt::hresult_error，外层捕获后**跳过该规则并写日志**（L15642-15646），
  不会让整个 mod 挂掉。

**Fallback 类型**（L15516-15541）：有些内部类型（注释举了 JumpViewUI.JumpListListViewItem）
无法从字符串创建 System.Type，报 0x802B000A（StowedException）；此时用"元素的声明类型/
FrameworkElement"重试一次，至少能设置基础属性：

    // L15520-15539（节选）
    try {
        return GetStyleFromXamlSetters(type, xamlStyleSetters);
    } catch (winrt::hresult_error const& ex) {
        constexpr HRESULT kStowedException = 0x802B000A;
        if (ex.code() != kStowedException || fallbackType.empty() ||
            fallbackType == type) throw;
        return GetStyleFromXamlSetters(fallbackType, xamlStyleSetters);
    }

fallbackType 的来源：Add 回调里的 element.Type（L11197）或 winrt::name_of<FrameworkElement>()。
同一技巧还被复用于：

| 用途 | 函数 | 行号 |
| --- | --- | --- |
| 样式值解析 | GetResolvedPropertyOverrides | L15543-15650 |
| 动态样式重解析 | ResolveExpandedSinglePropertyValue | L15657-15703 |
| 匹配器 [Prop=Value] 的属性名解析 | GetResolvedPropertyValues | L15705-15752 |
| 资源变量 := 的 XAML 值 | ParseXamlValue（借 FrameworkElement.Tag 的 Setter） | L19419-19431 |

### 4.2 应用、接管与恢复

**记录原值**：应用前用 ReadLocalValue 读本地值（L17599-17603）。ReadLocalValue 有个坑：
对 {TemplateBinding ...} 之类的属性可能返回 BindingExpression，直接 SetValue 回去会失败，
所以 ReadLocalValueWithWorkaround 检测到后改用 GetAnimationBaseValue（L12441-12470）：

    // L12444-12460（节选）
    auto value = elementDo.ReadLocalValue(property);
    if (value) {
        auto className = winrt::get_class_name(value);
        if (className == L"Windows.UI.Xaml.Data.BindingExpressionBase" ||
            className == L"Windows.UI.Xaml.Data.BindingExpression") {
            value = elementDo.GetAnimationBaseValue(property);
        }
    }

**写入**：统一走 SetOrClearValue（L14981-15156）：

- DependencyProperty::UnsetValue() → ClearValue（:= 空值的语义，L15062-15069）；
- WindhawkBlur 参数 → 当场构造 XamlBlurBrush（需要 UIElement，L14991-15005）；
- FontWeight 被 Setter 解析成 int 时，要 box 成 Windows.UI.Text.FontWeight 再 SetValue
  （L15096-15112）；
- ColumnDefinitions/RowDefinitions 这种"集合对象"必须每个元素克隆一份，否则多显示器任务栏
  会共享同一集合导致尺寸串台（L15114-15148）；
- **Rectangle#BackgroundFill 的 Fill 首次应用要延迟到 dispatcher**（L15011-15059）：
  注释说明如果在 TaskbarBackground::OnApplyTemplate 执行前设置，会崩溃或被覆盖
  （引用 styling-guide issue #4）。**这条对我们的"半透明"主题直接相关**，因为主题通常就是改
  BackgroundFill.Fill。

**接管外部写入**：每个被改属性都注册 RegisterPropertyChangedCallback。当值不是 mod 写的
（外部动画、系统 Setter、用户代码）时，先把外部值记为"新的原值"，再把自己的值写回去
（L17607-17637）：

    // L17607-17637（节选）
    elementDo.RegisterPropertyChangedCallback(property,
        [&propertyCustomizationState](DependencyObject sender, DependencyProperty property) {
            if (g_elementPropertyModifying) return;             // 自己写的不算外部写入
            ...
            AdoptExternalValueAsOriginal(element, property, &propertyCustomizationState);
            g_elementPropertyModifying = true;
            propertyCustomizationState.lastAppliedValue =
                SetOrClearValue(element, property, *propertyCustomizationState.customValue);
            g_elementPropertyModifying = false;
        });

判断"是否同一个值"用 SameLocalValue（L16979-17022）：值类型按值比较（含 Thickness、
CornerRadius、GridLength、Color、FontWeight 等），引用类型按身份比较，NaN 视作相等。
没有这一步，恢复时可能把 mod 自己创建的 Brush 留成"原值"，卸载后崩溃（注释 L17024-17028）。

**恢复**：

- 单属性：UnapplyStyleValue（L17046-17061）→ 用记录的原值 SetOrClearValue；
- 元素级：CleanupCustomizations（L18791-18879）→ 反注册捕获回调、恢复各 VSG、删除状态；
- 线程级：UninitializeForCurrentThread（L19903-19997）→ 先把 g_elementsCustomizationState
  整体 move 出来再遍历还原（注释解释是为了防止重入导致迭代器失效），最后清空所有 thread_local
  容器、还原资源变量；
- 属性级恢复前也会先 AdoptExternalValueAsOriginal（UnapplyStyleValue L17050；VSG 状态变化
  L17726-17728），防止把外部改动误删。

### 4.3 视觉状态组（VisualStateGroup）

- GetVisualStateGroup（L15755-15789）：VisualStateManager::GetVisualStateGroups(element)
  遍历按名字取组。这里有两个**防崩溃特判**（Taskbar.TaskListButtonPanel 在搜索框下的组合、
  SearchUx.SearchUI.SearchButtonRootGrid 2025 年的新布局），直接返回 null 规避 XAML 内部
  null 解引用（L15756-15778）。
- 应用（L17552-17762）：以 PropertyOverrides = DP → (状态名 → 值) 为基础，为每个属性：
  1. 读当前状态名，查对应值，缺省回退 ""（L17580-17585）；
  2. 记录原值、应用；
  3. 注册属性变化回调（外部写入时重写）；
  4. 若 target 指定了 VSG，订阅 CurrentStateChanged，状态变化时对整组属性重算/应用
     （L17640-17761），并在"动态模板 ↔ 静态值"切换时维护样式变量消费者登记。
- 恢复（L17764-17822）：反注册回调、恢复每个属性的原值、反订阅 CurrentStateChanged。

> v1.10 的内置主题大量依赖视觉状态（例如 Squircle 的 Background@InactivePointerOver、
> DockLike 的 Tag@DockedLeft=vertical）。这也是**放弃 VSG 支持后主题保真度损失最大的地方**。

### 4.4 主题/设置加载与规则表

调用链（Wh_ModAfterInit → InitializeForCurrentThread → ProcessAllStylesFromSettings）：

    // L19833-19868（节选）
    StyleConstants styleConstants = LoadStyleConstants(
        theme ? theme->styleConstants : std::vector<PCWSTR>{});
    if (theme) {
        for (const auto& themeTargetStyle : theme->targetStyles) {
            std::vector<std::wstring> styles;
            for (const auto& s : themeTargetStyle.styles)
                styles.push_back(ApplyStyleConstants(s, styleConstants));
            AddElementCustomizationRules(themeTargetStyle.target, styles);
        }
    }
    for (int i = 0;; i++) {                              // 用户 controlStyles
        if (!ProcessSingleTargetStylesFromSettings(i, styleConstants)) break;
    }
    g_resourceVariables = ProcessResourceVariablesFromSettings(styleConstants,
        theme ? theme->themeResourceVariables : std::vector<PCWSTR>{});

规则表是 thread_local std::vector<ElementCustomizationRules> g_elementsCustomizationRules
（L11815），每条规则包含"目标 matcher + 父级 matcher 链 + 未解析的规则集合"。
ElementCustomizationRules 定义在 L11809-11813；样式值/属性条件都是**惰性解析**：
第一次匹配到某元素时才调用 GetResolvedPropertyOverrides/GetResolvedPropertyValues，
解析结果原地缓存在 std::variant<Unresolved, Resolved> 里（L11653-11654、L15543-15650），
避免每个元素都重新跑 XAML 解析。

元素 Add 后的主流程 ApplyCustomizations（L18523-18612）：

1. 第一次调用时合并资源变量字典（L18526-18531）；
2. click-through（若开启，L18536-18538）、虚拟化列表跟踪（L18542）；
3. 取 XamlRoot 对应的样式变量状态（L18548-18553）；
4. FindElementPropertyOverrides 匹配所有规则（L18555）；
5. 清掉旧状态、重建 ElementCustomizationState；
6. 先建捕获规则（L18591），再按 VSG 应用值规则（L18594-18611）。

### 4.5 Hook 布局

| Hook | 函数/行号 | 目的 |
| --- | --- | --- |
| CreateWindowExW | L20121-20143 | 捕获窗口创建，识别任务栏/XAML 宿主窗口 |
| CreateWindowInBand | L20159-20182 | 同上，Shell 带内窗口 API |
| CreateWindowInBandEx | L20199-20222 | 同上，带 type flags 的变体 |
| LoadLibraryExW | L20326-20341 | 若 XAML DLL 在 mod 初始化后才加载，补 hook InitializeXamlDiagnosticsEx，随后 Wh_ApplyHookOperations() 立即生效 |
| RegOpenKeyExW | L20345-20363 | 伪装 HKLM\Software\Microsoft\XAML\Debug 存在 |
| RegQueryValueExW | L20367-20401 | 报告 DisableCompositionDiag=1 |
| InitializeXamlDiagnosticsEx | L20226-20300 | 处理"其他消费者"冲突（alert/block/allow） |

消费者冲突的实现要点（README L483-499、设置 L607-617）：

    // L20290-20299（节选）
    if (blockCall) {
        Wh_Log(L"Blocking InitializeXamlDiagnosticsEx call");
        // Return success to avoid exception in the caller.
        return S_OK;
    }
    return InitializeXamlDiagnosticsEx_Original(...);

注意 block 策略**返回 S_OK 但不真正注入**——被拦截方会误以为成功。这也是为什么两个
XAML 诊断型 mod 同时启用时，表现可能是"其中一个静默失效"而不是报错。Alert 模式下还会弹
MessageBox（L20264-20277），自动化测试环境里会直接卡住。

### 4.6 生命周期

| 阶段 | 行号 | 行为 |
| --- | --- | --- |
| Wh_ModInit | L20612-20664 | 读设置；装 6 个函数钩子；若 XAML 已加载则立即 hook 诊断入口；启动 stats timer |
| Wh_ModAfterInit | L20666-20690 | 找主任务栏 Shell_TrayWnd 的 DesktopWindowContentBridge + 所有 XAML 宿主窗口；逐线程 InitializeForCurrentThread；最后 InitializeSettingsAndTap |
| Wh_ModUninit | L20692-20730 | 关重启提示；停 stats/图片线程与重试；UninitializeSettingsAndTap；逐线程 UninitializeForCurrentThread（恢复全部样式） |
| Wh_ModSettingsChanged | L20732-20769 | UninitializeSettingsAndTap → LoadSettings → 逐线程"先 Uninit 再 Init" → 重新注入 TAP |

即 **钩子只在 Init 装一次，设置变更只重建"每线程的规则/状态/TAP"**。这一点和我们契约 §4.5
的设计一致（Stop → 还原 → 重新加载 → 重新 Start），可以直接照搬顺序。

---

## 5. 附带机制

### 5.1 XamlBlurBrush：基于 D2D 效果的模糊笔刷

WindhawkBlur 是原版提供的"真模糊"XAML 对象，README L280-289 列出参数
（BlurAmount、TintColor、TintOpacity、TintLuminosityOpacity、TintSaturation、
NoiseOpacity、NoiseDensity、FallbackColor）。实现约 1,400 行，分三块：

| 部分 | 行号 | 说明 |
| --- | --- | --- |
| 参数解析 | L15214-15464 | 手写字符串解析 <WindhawkBlur .../>，支持 {ThemeResource X} 形式的 Tint/Fallback |
| 类与 D2D interop | L12572-13420 | XamlCompositionBrushBaseT<XamlBlurBrush> + 自己实现的 IGraphicsEffectD2D1Interop 结构（GaussianBlurEffect、ColorMatrixEffect、FloodEffect、BorderEffect、CompositeEffect），因为 ABI 头不公开这些结构 |
| 笔刷实现 | L13423-13977 | 构造、OnConnected、效果图、fallback、主题色刷新 |

效果图（CreateEffectBrush L13752-13874）是：

    BackdropBrush → GaussianBlur(BlurAmount)
      → [可选] Saturation ColorMatrix
      → [可选] Luminosity ColorMatrix
      → [可选] noise（256×256 程序生成 BMP → BorderEffect 平铺 → opacity ColorMatrix → Composite SOURCE_OVER）
      → Flood(tint) Composite SOURCE_OVER
      → CompositionEffectFactory → CompositionBrush

其中 noise 纹理按密度缓存（CreateNoiseStream L12478-12556）；FallbackColor 在
**节电模式或系统关闭透明效果时**替代模糊（ShouldUseFallback L13909-13965：先读
HKLM\SYSTEM\CurrentControlSet\Control\Power\EnergySaverState，再退回 GetSystemPowerStatus，
再查 UISettings.AdvancedEffectsEnabled）。主题色通过临时 SolidColorBrush + {ThemeResource X}
插到元素 Resources 里代理（L13449-13541），订阅颜色变化后重建笔刷。

对 v1 的建议：**不要复刻**。透明主题用内置 AcrylicBrush/SolidColorBrush 就能达到可接受效果
（DockLike 主题本身就在用 AcrylicBrush，L684）；真模糊的收益是观感，成本是 1,400 行
D2D interop + 每个元素一个 Composition 效果图 + 崩溃面。

### 5.2 Click-through taskbar

设置 clickThroughTaskbar（L601-606）开启后，把空白任务栏区域裁剪成"任务栏按钮 + 系统托盘"
两块区域的并集，使空白处不可见也不可点击。实现 L17843-18360：

- 对每个 XamlRoot（主/副屏任务栏各一个）维护 ClickThroughTaskbarState（L12347-12359）；
- 通过 IDesktopWindowXamlSourceNative 找到 island 的 HWND，再找 GA_ROOT 的
  Shell_TrayWnd/Shell_SecondaryTrayWnd（L12415-12438、L17895-17900）；
- 用 TaskbarFrame/SystemTrayFrame 的 TransformToVisual 求 DIP 矩形，按 island DPI 换算成
  物理像素，合成 HRGN 后 SetWindowRgn（L17889-18045）；
- 尊重 Explorer 自己设置的 region（平板模式折叠时 Explorer 会收窄窗口区域，直接覆盖会扩大
  悬停区域，L17964-17980）；用签名去重避免 LayoutUpdated 高频 SetWindowRgn
  （L17927-17989）；
- 在任务栏顶层窗口上挂子类（subclass），处理 WM_WINDOWPOSCHANGED 等消息重算
  （L18050-18250、L18313-18351）。

### 5.3 远程图片/图标加载

主题可引用 http(s) 图片（如 One UI 8.5 主题的 template.png，L10821）。原版为此实现了
约 1,000 行基础设施：

- 图片缓存目录 Wh_GetModStoragePath()/images，文件名是 URL 的 FNV-1a 哈希（L13997-14057）；
- 下载走 Wh_GetUrlContent（Windhawk 网络 API），先写 .tmp 再原子 rename（L14144-14230）；
- 启动时/网络恢复后重试失败加载（L14322-14720、网络状态监听 L14614-14655）；
- 缓存过期清理：7 天刷新、30 天未用删除（L12280-12283）；
- 本机证据：C:\ProgramData\Windhawk\Engine\ModsWritable\mod-storage\windows-11-taskbar-styler\images\
  下有 6 张 PNG，说明该机制实际在工作。

### 5.4 统计 timer

StartStatsTimer（L20472-20587）创建一个线程池 timer，**每 24 小时（且最短间隔 10 分钟）**
向 https://github.com/ramensoftware/windows-11-taskbar-styling-guide/releases/download/stats-v6/<主题名>.txt
发一次 HTTP 请求：

    // L20544-20550（节选）
    std::wstring statsUrl = kStatsBaseUrl;
    statsUrl += themeNameEscaped;      // 主题名做空格/&/. 替换
    statsUrl += L".txt";
    content = Wh_GetUrlContent(statsUrl.c_str(), nullptr);

性质上是"用 GitHub release 下载计数做主题使用统计"，**URL 里只有主题名，没有用户标识**；
但它确实是一次网络请求，且本机注册表已存在 statsTimerLastTime 记录（说明已执行过）。
我们的 v1 **不要实现**：没有功能价值，还引入网络/隐私/稳定性问题。

---

## 6. 代码地图（按行号）

| 行号 | 内容 | 关键类型/函数 |
| --- | --- | --- |
| L1-13 | Windhawk 元数据 | — |
| L15-21 | 许可证/仓库链接 | — |
| L23-511 | README（语法规范） | — |
| L513-619 | 设置 YAML | 6 个设置项 |
| L621-640 | 头文件 + 主题类型 | ThemeTargetStyles、Theme |
| L642-10825 | **内置主题数据** | 55 个 g_theme*、2,402 条规则 |
| L10827-10828 | 初始化标记 | g_initialized、g_initializedForThread |
| L10830-10913 | 重启 Explorer 提示 | PromptToRestartExplorer |
| L10915-10958 | 元素 ID / composition diag 开关 | ElementId、g_reportCompositionDiagAsDisabled |
| L10960-11446 | **XAML 诊断 plumbing**（winrt_hpp / VisualTreeWatcher / TAP / factory / DllGetClassObject / Inject） | 见 §2 |
| L11448-11525 | 主逻辑头文件、命名空间别名、设置结构 | g_settings、XamlDiagnosticsHandling |
| L11527-11660 | 核心类型 | ElementMatcher、ValueRule、CaptureRule、PropertyOverrideValue、ResolvedRules、DynamicStyleTemplate |
| L11663-11807 | 元素树节点池 / 祖先链 | ElementTreeNode、LCA 计算 |
| L11809-11906 | 规则表 / 元素定制状态 / 元素 ID 表 | ElementCustomizationRules、ElementCustomizationState、g_elementIds |
| L11908-12087 | 元素 ID 分配/回收、样式变量状态 | GetOrCreateElementId、StyleVariableState |
| L12089-12171 | 样式变量传播/延迟写入状态 | PropagateStyleVariableChange*、g_delayedBackgroundFillSet |
| L12173-12303 | 远程图片追踪状态 | TrackedImage |
| L12305-12338 | 资源变量类型/全局 | ResourceVariableEntry、g_originalResourceValues |
| L12340-12471 | click-through 状态、ReadLocalValue workaround | ClickThroughTaskbarState、ReadLocalValueWithWorkaround |
| L12472-12625 | 噪声纹理 + XamlBlurBrush 声明 | CreateNoiseStream |
| L12627-13420 | D2D effect interop 结构 | GaussianBlurEffect 等 5 个 |
| L13423-13977 | XamlBlurBrush 实现 | CreateEffectBrush、ShouldUseFallback |
| L13980-14979 | **远程图片下载/缓存/重试/追踪** | DownloadImage、SetupImageTracking |
| L14981-15156 | 属性写入统一入口 | SetOrClearValue |
| L15158-15464 | 字符串工具 + WindhawkBlur 参数解析 | EscapeXmlAttribute、ParseNonXamlPropertyOverrideValue |
| L15466-16008 | **Style/Setter 属性解析/回退/值解析/VSG/拆箱** | GetStyleFromXamlSetters、TestElementMatcher |
| L16010-16262 | 元素匹配 + 样式变量捕获排序 | FindElementPropertyOverrides、FindWinningCapture |
| L16263-16906 | {{}} 表达式求值与展开 | StyleVariableExpressionEvaluator、ExpandStyleVariables |
| L16908-17389 | 应用/恢复/动态值/变量传播 | UnapplyStyleValue、ResolveDynamicStyleValue |
| L17390-17822 | 捕获规则、视觉状态应用/恢复 | SetUpCapturesForElement、ApplyCustomizationsForVisualStateGroup |
| L17824-18360 | **click-through** | UpdateClickThroughRegion、subclass |
| L18342-18519 | 虚拟化列表回收处理 | HandleVirtualizingRepeater |
| L18521-18879 | **元素添加主流程 + 清理 + 诊断引用释放队列** | ApplyCustomizations、CleanupCustomizations、FlushDiagnosticsReleases |
| L18881-19317 | **样式常量 / 匹配器 / 规则 / 目标解析** | ApplyStyleConstants、ElementMatcherFromString、ParseRule、AddElementCustomizationRules |
| L19319-19647 | 设置读取 + 资源变量处理/合并 | ProcessSingleTargetStylesFromSettings、MergeResourceVariables |
| L19649-19706 | OS 功能开关查询 | IsOsFeatureEnabled |
| L19708-19869 | **主题选择 + 全量规则/资源加载** | ProcessAllStylesFromSettings |
| L19871-20029 | 反初始化（线程级/设置级） | UninitializeForCurrentThread |
| L20031-20117 | 跨线程执行 + 窗口创建分发 | RunFromWindowThread、OnWindowCreated |
| L20119-20401 | **全部 hook** | CreateWindowExW_Hook 等 7 个 |
| L20403-20468 | 窗口发现 | GetTaskbarUiWnd、GetXamlHostWnds |
| L20470-20596 | 统计 timer | StartStatsTimer |
| L20598-20769 | **设置读取 + 生命周期四件套** | LoadSettings、Wh_ModInit/AfterInit/Uninit/SettingsChanged |

---

## 7. 本机兼容性、性能/内存/崩溃风险、许可证

### 7.1 本机运行态取证（分析时，未做任何修改）

| 项 | 值 | 来源 |
| --- | --- | --- |
| 系统 | Windows 11 26H2，build **26300.9818** | HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion（DisplayVersion=26H2、CurrentBuild=26300、UBR=9818） |
| Explorer / XAML 运行时 | 10.0.26100.9949 | C:\Windows\Explorer.EXE、C:\Windows\System32\Windows.UI.Xaml.dll |
| Windhawk | 2.0-alpha.3（引擎 C:\Program Files\Windhawk\Engine\2.0_1\64\windhawk.dll） | C:\ProgramData\Windhawk\userprofile.json |
| 原 mod | v1.10，windows-11-taskbar-styler_1.10_302645.dll，**已加载进 explorer.exe** | explorer 模块列表 |
| 启用状态 | 注册表未出现 Disabled 值（同机其它 mod 为 Disabled=0），按 Windhawk 惯例视为**启用** | HKLM\SOFTWARE\Windhawk\Engine\Mods\windows-11-taskbar-styler |
| 当前设置 | theme=FrostyGlass、clickThroughTaskbar=1、xamlDiagnosticsHandling=alert | 同键 \Settings |
| 遥测 | statsTimerLastTime 有值（已发过统计请求） | ...\ModsWritable\windows-11-taskbar-styler\LocalStorage |
| 图片缓存 | 6 张 PNG | ...\ModsWritable\mod-storage\windows-11-taskbar-styler\images\ |
| 上游最新版 | 1.11.1（本机记录的 latestVersion） | userprofile.json |

结论：**v1.10 在 build 26300 上能正常注入并运行**（DLL 已加载、统计 timer 已触发、图片缓存已产生）。
但"能加载"不等于"视觉完全正确"——本次分析未截图验证主题效果，也没有做任何交互操作；
如需验收，按契约 §6 的流程单独跑一次截图测试。

**与我们的测试直接相关的三条**：

1. XAML 诊断同进程只能有一个消费者。原 mod 启用时，我们 mod 的 InitializeXamlDiagnosticsEx
   调用会被原 mod 的 hook 看到；当前设置是 alert，会弹对话框（L20264-20277）。自动化环境下
   这个框会卡住流程。
2. 若把原 mod 设为 block，它返回 S_OK 但不注入（L20290-20294），**我们的 Start() 会
   误以为成功**，然后一个回调都收不到 —— 表现为"样式全不生效"而不是报错。
3. 原 mod 与我们都会 hook CreateWindowExW 等函数；Windhawk 允许链式 hook，但加载顺序会影响
   行为。测试前按契约 §6 禁用原 mod，测试后恢复。

### 7.2 兼容性风险（源码证据）

- **完全依赖未文档化 API**：InitializeXamlDiagnosticsEx、IXamlDiagnosticsTestHooks
  （L11005-11012，连 xamlom.h 都没声明）、GetIInspectableFromHandle、
  IVisualTreeService3。Windows/XAML 更新可能随时改变行为。
- **对 Shell 内部布局敏感**：GetVisualStateGroup 里两处"2025 年新布局"特判
  （L15757-15778）；主题规则里大量 Taskbar.*/SystemTray.*/SearchUx.* 内部类名。
  微软改 XAML 资源/类名后，规则会**静默失配**（只写日志，不报错）。
- **功能开关分支**：Squircle 用 RtlQueryFeatureConfiguration 查 feature 48660958
  （L19717-19723），说明"同一 Windows 版本不同功能开关"需要不同规则。
- **注册表伪装**：DisableCompositionDiag=1 依赖 XAML 只在 Advise 期间读一次并缓存
  （注释 L10955-10958）；若未来 XAML 改成每次读，伪装会失效，堆损坏风险回归。
- **版本滞后**：本机 v1.10，上游 1.11.1。若测试中出现异常，先确认是否已在 1.11.1 修复。
- **单消费者限制**：任何同时使用 XAML 诊断的软件（TranslucentTB、ExplorerBlurMica 等）都会与
  原 mod 冲突（README L483-499）。

### 7.3 性能与内存

| 项 | 观察 | 影响 |
| --- | --- | --- |
| 体积 | 源码 1.17 MB / 编译 DLL 2.33 MB（含静态运行库） | explorer 内常驻约 2.3 MB 代码 + WinRT 对象开销 |
| 日志 | 热路径大量 Wh_Log（每次 Add/每次 SetValue/每个元素名）；参数在调用点求值 | 默认日志级别 0 时输出被抑制，但格式化/取类名仍有可观开销；调试时应临时调高级别 |
| 规则匹配 | 每个元素 Add 时**线性扫描全部已加载规则**（L16016），主题 2,402 条时最坏量级明显 | 主题越大首次布局越慢；我们的 4 个 JSON 主题规模小，问题不大 |
| 每元素状态 | 每个被改元素：每属性回调 + VSG 订阅 + ElementCustomizationState | 元素多时内存线性增长，但随 Remove 清理 |
| 诊断引用 | XAML 诊断会持有每个报告元素的引用；整体丢弃的子树不报 Remove，L18614-18626 说明是**明知的内存保留**；L18647-18651 承认"被样式命中的丢弃树会一直保留" | 反复开关任务视图/切换虚拟桌面可能缓慢增长；v1 需接受或实现简化释放 |
| 样式变量 | 捕获回调（属性变化/SizeChanged）+ 传播队列；ActualWidth/Height 不触发回调需订阅 SizeChanged（L17387-17411） | 动态变量越多，布局期回调越重 |
| 模糊 | 每个 blur 元素一套 Composition 效果图；每实例持有 UISettings 事件/注册表等待 | 元素多时 GPU/内存开销显著 |
| click-through | LayoutUpdated 触发，签名去重后才 SetWindowRgn | 本机开启中；高频布局下仍有计算开销 |
| 图片 | 下载线程 + 缓存 + 网络状态监听 | 本机已缓存 6 张 |
| 统计 | 每 24h 一次 HTTP 请求 | 可忽略，但没必要 |

### 7.4 崩溃风险清单（按严重度）

| # | 风险 | 原版对策 | 对我们的启示 |
| --- | --- | --- | --- |
| 1 | composition diagnostics 多线程堆损坏 | 三件套规避（§2.4） | **必须保留**（契约已预留标志） |
| 2 | AdviseVisualTreeChange 挂起 | 新线程调用 + 失败提示重启 Explorer | 建议保留 |
| 3 | BackgroundFill.Fill 在 OnApplyTemplate 前写入 | dispatcher 延迟 SetValue（L15011-15059） | **必须保留**（半透明主题直接命中） |
| 4 | GetVisualStateGroups 对特定元素 null 解引用 | 两处特判返回 null | 不支持 VSG 则天然规避；将来支持时要加 |
| 5 | 在 XAML 遍历中释放元素引用导致 use-after-free | 延迟 200ms + dispatcher timer 批量释放（L18614-18789） | 简化实现时至少"不在回调里直接释放" |
| 6 | 元素 handle 地址复用导致清理错元素 | ElementId + weak_ref 校验（L10915-10919、L11896-11905） | style-engine 应引入稳定 id |
| 7 | 外部写入（动画/系统主题）覆盖样式 | 属性回调 + AdoptExternalValueAsOriginal（§4.2） | 建议对主题用到的属性实现 |
| 8 | 卸载/设置切换时残留状态 | 逐线程反初始化 + move 后遍历（L19956-19997） | 契约 §4.5 已要求 |
| 9 | 两个 XAML 诊断消费者互抢 | alert/block/allow | 测试规范：禁用原 mod |
| 10 | 元素类型/布局变化导致规则静默失配 | fallback 类型 + 日志 | 接受并靠截图验收 |

### 7.5 GPL-3.0 许可证影响

- 源码头 L15："Source code is published under The GNU General Public License v3.0."
- README L501-509 明确 XAML 诊断 plumbing 来自 **ExplorerTAP（TranslucentTB）**、
  WindhawkBlur 笔刷实现来自 **TranslucentTB 的 XamlBlurBrush**，两者都是 GPL-3.0。
- 因此原版整体是 **GPL-3.0 的衍生作品**。我们契约 §3 第 59 行规定本项目也是 GPL-3.0，
  许可证兼容，但要注意：
  1. **抄代码必须保留出处与许可证声明**（文件头/README 致谢），不能删掉原版权信息；
  2. GPL-3.0 要求分发二进制时提供对应源码；Windhawk mod 通常以源码形式分发，天然满足，
     但若发布编译后的 DLL 也要附带源码；
  3. 不能把原版 GPL 代码并入闭源/非 GPL 组件；本项目整体 GPL-3.0 即可；
  4. 内置主题来自 windows-11-taskbar-styling-guide 仓库（贡献制），我们复用时同样保留致谢；
  5. 许可证不提供任何担保——这是系统级注入代码，崩溃/数据损坏风险由使用者承担
     （建议在 README 里保留"使用风险自负"提示）。

---

## 8. 给"自己写一个类似 mod"的取舍建议

### 8.1 必须保留的机制（v1 不做会"跑不起来/不敢用"）

| 机制 | 理由 | 原版行号 | 对应我们模块 |
| --- | --- | --- | --- |
| Windhawk 元数据 + 单文件拼接 | 平台要求 | L1-13 | meta.wh.cpp + build.ps1 |
| XAML 诊断注入（TAP/factory/DllGetClassObject/IObjectWithSite/Advise） | 唯一能拿到元素并改属性的路径 | L10960-11446 | xaml-diag.inc |
| CreateWindowEx* + LoadLibraryExW 钩子 + RunFromWindowThread | 找到任务栏 UI 线程并初始化/补 hook | L20031-20401 | hooks.inc/xaml-diag.inc |
| thread_local 线程初始化标记 | 避免在错误线程碰 XAML 对象 | L10828、L11172 | xaml-diag.inc |
| composition diag 屏蔽（标志 + 两个注册表钩子） | 否则多显示器多 UI 线程时可能堆损坏 | L10949-10958、L20345-20401 | 契约已预留 |
| 元素增删处理 + 稳定 id | Remove 清理、避免地址复用 | L10915-10919、L11908、L18791 | style-engine.inc |
| Style/Setter 解析 + fallback | 属性名 → DP、字符串 → 值的唯一实用办法 | L15466-15541 | selector.inc |
| ReadLocalValue 原值记录 + ClearValue/恢复 | 契约 §4.4 硬要求 | L12441-12470、L14981-15156、L17046-17061 | style-engine.inc |
| 选择器/样式/常量/资源变量解析 | 产品核心语法 | L15158-16262、L18881-19647 | selector.inc |
| 主题规则数组 | 主题机制 | L631-640、L19708-19869 | themes.inc |
| 设置变更热重载 + 禁用恢复 | 契约 §4.5 | L19903-19997、L20732-20769 | hooks.inc |
| 回调异常吞掉、返回 S_OK | XAML 回调抛错会断掉后续消息（L11235-11244） | L11151-11244 | xaml-diag.inc |

### 8.2 可以简化/砍掉的部分（按节省行数与风险收益）

| 砍掉/简化 | 原版行号 | 估算省行数 | 对 v1 的影响 | 建议 |
| --- | --- | --- | --- | --- |
| {{}} 动态样式变量 + 捕获规则 + 传播 | L16263-17389 等 | ~1,200 | 无动态值能力；四主题不需要 | 砍；README 注明"忽略并日志"（我们 meta 已写） |
| 视觉状态 @VSG/@State | L15755-15789、L17552-17822、解析 L19014/L19129 | ~700 | 无法做 hover/运行指示状态；四主题可用静态近似 | 砍（契约同意）；后续需要再加 |
| WindhawkBlur D2D 模糊 | L12572-13977、L15214-15464 | ~1,400 | 透明主题没有真模糊；可用 AcrylicBrush 代替 | 砍 |
| click-through taskbar | L12340-12438、L17824-18360 | ~900 | 无点击穿透 | 砍；契约没要求 |
| 远程图片/缓存/重试 | L13980-14979 | ~1,000 | 主题不能引用 http 图片；四主题不需要 | 砍；主题内不要放 URL 图片 |
| 55 个内置主题 | L642-10825 | ~10,000 | 只保留 4 个 JSON 主题 | 砍（契约已定 4 个） |
| 统计 timer | L20470-20596 | ~130 | 无遥测 | 砍（不建议复刻） |
| 消费者冲突处理 hook | L20226-20322 | ~100 | 无法决定 block/allow 别人 | 可砍；README 注明"与其它 XAML 诊断 mod 互斥"；若保留建议只做日志 |
| 虚拟化列表回收处理 | L18342-18519 | ~180 | 任务栏按钮被回收时，本 item 的样式可能残留到下一个 item | 若 v1 主题只碰 Frame/Background/SystemTray 可不做；若做 TaskListButton 须补 |
| 诊断引用延迟释放队列 | L18614-18789 | ~180 | 整体丢弃的子树会保留内存 | 可接受；但**不要长期持有 IInspectable**，回调内处理完即弃 |
| 资源 @Dark/@Light | L19395-19414、L19628-19646 | ~80 | 主题资源不能随明暗切换 | v1 契约明确不支持；README 已注明 |
| 自动接管外部写入 | L17607-17637 | ~40 | 系统动画/主题切换可能覆盖样式，直到下次元素变化 | 建议保留（对主题用到的属性），体验差距明显 |

### 8.3 与 [docs/00-项目契约.md](00-项目契约.md) 的能力对照

| 能力 | 契约/现状 | 原版能力 | 结论 |
| --- | --- | --- | --- |
| 单文件构建、模块划分 | 契约 §3：9 个片段拼接 | 单文件 20,769 行 | 形态一致，可继续 |
| Windhawk 元数据/README/设置 | 契约 §4.5；src/meta.wh.cpp | L1-619 | 已实现 |
| XAML 诊断注入 + 回调 | 契约 §4.3（xaml-diag.h） | L10960-11446 | 进行中；注意 §2.3 线程、§2.4 规避、§2.5 元素 id |
| 选择器（Class/#Name/[n]/[Prop]/父级/*/:root/逗号///） | 契约 §4.2；selector.h 已覆盖（PartKind 含 Wildcard/Root） | L18976-19317 | 可直接移植 |
| 视觉状态 @VSG/@State | selector.h 有 visualState 占位字段，但 meta README 说"暂不支持，忽略并日志" | 完整支持 | v1 不做；注意 StyleRule::visualState 字段保留即可 |
| {{}} 动态变量/捕获 | 无 | 完整支持 | v1 不做；语法上遇到 =>/{{ 时按普通值解析会失败，**要显式忽略并日志** |
| 样式 =/:=/空清除/$常量 | 契约 §4.2、§4.4 | 完整支持 | 已覆盖 |
| WindhawkBlur | 未在契约出现 | 支持 | v1 不做；透明主题用 AcrylicBrush |
| 资源变量 Key=Value / :=XAML / {ThemeResource} | 契约 §4.1 resourceVariables、§5 JSON resourceVariables | 支持 | 已覆盖；**@Dark/@Light 明确不支持**（契约与 meta README 已注明） |
| 内置主题 | 契约 §5：4 个 JSON（translucent/dock/winxp/clean） | 55 个 | 按契约做 4 个 |
| 热重载/禁用恢复 | 契约 §4.5 | L20732-20769 | 已覆盖 |
| click-through / 模糊 / 远程图片 / 遥测 | 无 | 有 | 全部不做 |
| 多显示器/多 XamlRoot | 契约未展开 | thread_local + 每 XamlRoot 状态 | v1 主题若只碰任务栏顶层，风险可控；实现 RunFromWindowThread 时按线程遍历 |
| 元素回收（虚拟化列表） | 无 | L18342-18519 | v1 若做 TaskListButton 圆角，需要补 |

### 8.4 给 Lead 的落地建议（按优先级）

1. **先跑通"最小闭环"**：任务栏 XAML 注入 → 收到 Add → 对 Rectangle#BackgroundFill 设置
   Fill → 禁用时恢复。先把 §2.4 的 composition diag 规避、§4.2 的 BackgroundFill 延迟写入
   和原值记录做对，比堆语法更重要。
2. **再上选择器/样式/常量/资源变量**：直接对照 selector.h 接口移植 §3 的解析逻辑；
   资源变量先做 Key=Value 与 :=XAML，@Dark/@Light 留到 v2。
3. **主题用 JSON + themes.inc**：4 个主题的每条样式都要保证能在 build 26300 上截图生效
   （契约 §5 要求）；优先选稳定目标（Taskbar.TaskbarFrame、TaskbarBackground、
   Rectangle#BackgroundFill、Rectangle#BackgroundStroke、SystemTray 相关），
   避开依赖 VSG 的规则。
4. **视觉状态/动态变量/模糊/click-through 全部延后**：它们是原版"好用"的关键，但不是
   "lite" 的关键；等 v1 稳定后再评估。
5. **测试纪律**：测我们 mod 前禁用原 mod（原 mod 当前启用中，见 §7.1）；测试后恢复；
   不修改 C:\ProgramData\Windhawk；用 Windhawk 日志确认 InitializeXamlDiagnosticsEx
   成功、Add 回调有数量、样式应用日志出现。
6. **写文档时明确 v1 边界**：README 里像原版 L343-461 那样写清语法，但注明"暂不支持
   @视觉状态 / {{}} / @Dark / 模糊"，避免用户按原版文档写规则后"无效果也不报错"。

---

## 附录 A：本机取证命令与证据位置

- 源码版本：C:\ProgramData\Windhawk\ModsSource\windows-11-taskbar-styler.wh.cpp，
  文件时间 2026/10/8，1,172,588 字节，20,769 行，元数据 v1.10（L5）。
- 运行态：
  - HKLM\SOFTWARE\Windhawk\Engine\Mods\windows-11-taskbar-styler：
    Version=1.10、LibraryFileName=windows-11-taskbar-styler_1.10_302645.dll、无 Disabled 值；
  - 同键 \Settings：theme=FrostyGlass、clickThroughTaskbar=1、xamlDiagnosticsHandling=alert；
  - explorer 模块列表含 windows-11-taskbar-styler_1.10_302645.dll 与 windhawk.dll；
  - C:\ProgramData\Windhawk\userprofile.json：version=2.0-alpha.3、本 mod
    version=1.10/latestVersion=1.11.1、os=10.0.26200。
- 系统：DisplayVersion=26H2、CurrentBuild=26300、UBR=9818；explorer 与
  Windows.UI.Xaml.dll 均为 10.0.26100.9949。
- 统计/图片旁证：注册表 ...\ModsWritable\windows-11-taskbar-styler\LocalStorage\statsTimerLastTime；
  ...\ModsWritable\mod-storage\windows-11-taskbar-styler\images\*.png（6 个）。

## 附录 B：参考链接

- 上游源码（文件头 L20-21 声明）：<https://github.com/m417z/my-windhawk-mods>
- 问题反馈/主题仓库：<https://github.com/ramensoftware/windhawk-mods>
- 主题与语法指南：<https://github.com/ramensoftware/windows-11-taskbar-styling-guide>
- Windhawk 官方 mod 页：<https://windhawk.net/mods/windows-11-taskbar-styler>
- XAML 诊断连接名参考（源码注释 L11424-11425 引用）：
  <https://github.com/microsoft/microsoft-ui-xaml/blob/d74a0332cf0d5e58f12eddce1070fa7a79b4c2db/src/dxaml/xcp/dxaml/lib/DXamlCore.cpp#L2782>
- ExplorerTAP（TranslucentTB，GPL-3.0）：<https://github.com/TranslucentTB/TranslucentTB/tree/develop/ExplorerTAP>
- XamlBlurBrush 参考：<https://github.com/TranslucentTB/TranslucentTB/blob/release/ExplorerTAP/XamlBlurBrush.cpp>
