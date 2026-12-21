# 实现说明 / Architecture

本文件记录三个 MOD 的关键设计，方便在其它分辨率或 Windows 版本上二次调整。历史调试记录不随仓库发布。

## 1. Taskbar Layout P1

### 1.1 基础

`taskbar-layout-p1.wh.cpp` 是从 m417z 的 Windows 11 Taskbar Styler fork 而来的单文件 Windhawk MOD。上游提供 XAML 视觉树监听、选择器/属性规则、样式热重载；本 fork 主要新增：

- 动态样式变量捕获（`ActualWidth=>VarName`）与依赖传播；同一变量可在主屏/副屏各自捕获，消费者按视觉树近邻选择所属任务栏的值。
- `p1Motion`：任务栏布局过渡（Windows Composition，260ms，30 个 step easing 关键帧）；胶囊宽度变化时同步反向补偿背景圆角半径。
- 锚点导出：`MotionPublishFlyoutAnchors` 写 `%TEMP%\p1-flyout-anchors.txt`。
- 大量布局/悬停/定位增强（大多由 `settings/taskbar-layout-p1.settings.json` 中的规则表达）。

### 1.2 画面结构

- `Taskbar.TaskbarBackground > Grid` 被改成单胶囊外壳（设置里的 `controlStyles[26]`/`[27]`）；背景为半透明冰蓝 Tint 的 `WindhawkBlur`（30）**悬浮圆角条**，不是简单矩形。
- 所有项目仍由原始 XAML 控件承担：时钟 `NotificationCenterButton`、输入法 `NonActivatableStack`、网络/音量/电池 `ControlCenterButton`、麦克风 `MainStack`、应用项由原生 `TaskbarFrameRepeater` 布局、托盘 `SystemTrayFrame` / `NotifyIconStack`、`ShowDesktopStack`。
- 布局不创建新控件，不做截屏覆盖；点击命中仍走原控件（`clickThroughTaskbar=1` 用于点击穿透背景空白区）。

### 1.3 动态布局变量

关键 capture（均在最终设置中）：`DockContainerWidth`, `DockRepeaterWidth`, `ClockW`, `InactiveStackW`, `ControlCenterW`, `MainStackW`, `ShowDeskW`, `TrayInFrameWidth`, `NotifyStackW` 等；`styleConstants` 计算下面这些偏移：

- `StageLeft`：背景左右 margin / 胶囊宽度及 `ClockShift` 的基准。最终对紧凑任务栏追加 `+25*cond`，其中 `cond=(InactiveStackW<1?1:0)`。
- `AppShift`：`TaskbarFrameRepeater` 下体验/任务按钮的平移；主屏保留上游计算，紧凑任务栏再减 7 DIP（`-7*cond`）。
- `ClockShift`：`NotificationCenterButton` 平移；通过 `$StageLeft` 继承紧凑任务栏的 +25。
- `StatusShift` / `InputShift` / `ControlShift` / `TrayShift` / `MainShift`：各系统托盘组的位移。
- `StrokeShift`：`Rectangle#BackgroundStroke` 分隔线的 RenderTransform；紧凑任务栏额外 `-25.333 DIP`，使分隔线落在时钟与开始按钮之间的视觉中位。

背景规则 `controlStyles[26]` 的右 margin 为 `StageLeft + min(1, MainStackW/32)*6 - 12 + 12*cond`，因此在紧凑任务栏上左/右 margin 都等于 `StageLeft`，胶囊天然围绕屏幕中心等量收放。

### 1.4 主屏 / 副屏识别

**旧方案（已删除）**：`DockContainerWidth < 2000` 之类宽度阈值。它会随分辨率/缩放误判，不是身份识别。

**v103 方案（结构角色）**：

```text
cond = (InactiveStackW < 1 ? 1 : 0)
```

`InactiveStackW` 来自主屏的 `SystemTray.Stack#NonActivatableStack`（输入法指示组）。主屏完整任务栏宽度 >0；副屏精简任务栏没有这个组，捕获为 0。该判断在每个任务栏自己的视觉树内解析，不受分辨率、DPI、左右位置影响；当副屏也有输入法组或主屏隐藏输入法时，需要按新结构重新验证。

最终设置中不再存在 `DockContainerWidth<2000` 谓词。

### 1.5 副屏（150% 缩放）v103 紧凑布局与 v104 单分隔线修复

历史版本（v84）仅外框居中；因分隔线（实际可见的是 `Rectangle#BackgroundStroke`）被错误多移，造成「时钟→分隔线约80px、分隔线→Start≈6px」。v103 的紧凑计算：

| 量 | 主屏 | 副屏 cond=1 |
| --- | --- | --- |
| StageLeft | 上游（约 +9 的旧项已移除，基础式） | 基础 + 25 DIP |
| AppShift | 上游式 | 上游式 − 7 DIP |
| 背景右 margin | 上游式 −12 | 与左 margin 等值 |
| StrokeShift | 上游式 | 上游式 −25.333 DIP |

**v104 修复**：v103 使用条件透明度时，主屏上 `Taskbar.Gripper#GripperControl` 也可见，与 `BackgroundStroke` 形成相距约 4px 的双线（实测 x=1194 与 x=1198–1199）。最终把 `controlStyles[54].styles[1]` 固定为 `Opacity=0`，主副屏都只保留 `BackgroundStroke` 一条分隔线：主屏中心 x≈1194（原来主屏视觉位置），副屏中心 x≈1248。

最终实测（v104，副屏 2560×1440 / 150%）：胶囊约 x=1106–1453（348px，中心1280）；时钟文字 x=1121–1225；分隔线中心 x≈1248；Start 图标 x=1270–1304；后续运行图标约 66px 中心距；外框左右约 15px，内部空隙约 21/20px。胶囊宽度随运行图标数量按 44 DIP/项增减，公式保持居中。

### 1.6 关键装饰规则

- 时钟/ControlCenter 悬停玻璃：High 30、圆角10、1px 状态描边；`#24A0DDF0` / `#32A0DDF0` 等冰蓝透明底色。
- 时钟 `BackgroundBorder`：`Width=81`、`HorizontalAlignment=Left`、`Margin=9,0,0,0`；对 DND 加宽后的父容器仍贴左侧时钟文本，不居中偏移。
- 显示桌面：`ShowDesktopStack` 的 X=-17；`Rectangle#ShowDesktopPipe` 常显（White 55%），**v105 起 `Height=16`**，与相邻 16×16px 托盘图标等高并同中心（y=1408–1423，原为24px）；**v109 起**用 `RenderTransform:=<ScaleTransform ScaleX="2" ScaleY="1" />` + `RenderTransformOrigin=0.5,0.5` 将1px竖线加粗为约2px（抗锯齿覆盖 x1626–1628，中心不变）。这里用渲染变换而不是 `Width`/`MaxWidth`，避免改变 `ShowDesktopStack` 测量宽度引发整条任务栏重排；PointerOver=#FFFFFFFF、Pressed=#CCFFFFFF；`ShowDesktopPipe` 同时用 `Grid#ContainerGrid@ > ...` 挂状态。
- 运行点：3×3、圆角1.5、Y=2；非激活色 #66FFFFFF、激活 #FFFFFFFF。
- 分隔线：`BackgroundStroke` Width1/Height18，带垂直渐变；主屏 `Gripper` 同参数并 Y=12。
- 微软拼音「拼」：`controlStyles[59]` 目标是 `SystemTray.AdaptiveTextBlock#LanguageInnerTextBlock > TextBlock#InnerTextBlock`，`TranslateTransform Y=1`（只对拼字生效）。
- **豆包输入法头像启动对齐（v115）**：输入栈第二项 `ContentPresenter[2]` 原生与后一个屏幕图标相邻，原规则用 `RenderTransform:=<TranslateTransform X="-11" />` 拉近它；但 fresh Explorer 启动时原生输入指示重建会覆盖该 RenderTransform，使头像停在原生槽位（手机/屏幕图标紧贴头像、头像距「英/中」约23px），只有热重载样式后才恢复。v115 将 `controlStyles[52].styles[0]` 设为 `RenderTransform X=0`，新增 `styles[1] = Margin=-11,0,11,0`：负左边距把头像左移11px，正右等量抵消父 StackPanel 的后续布局，后一图标不动。实测真实重启 Explorer（新 PID）后首屏即对齐，无需切换输入法：「中」→头像 gap≈13px、头像→屏幕图标≈12px；切换「英」后为12/12px；切换输入法再回来仍保持。

### 1.7 过渡动画（p1Motion）

`p1Motion=1` 时，布局重排后使用 Composition 的 `Translation` 做 260ms 整像素缓动，避免 XAML 动画导致的文字/图标抖动；`MainStack` 宽度变化触发。`p1Diagnostics=0`（最终设置）不写诊断快照。

**胶囊圆角保持（v0.2.1）**：背景 `Rectangle#BackgroundFill` 平时由 `RadiusX=RadiusY=10` 构成圆角；宽度变化时 p1Motion 用 `visual.Scale` 横向非等比缩放来动画宽度，会同时把水平方向圆角半径压/拉成不同比例（麦克风出现时胶囊拉长，圆角变扁/像被拉直）。修复：记录原始 `RadiusX/RadiusY` 与起始宽度比 `oldRatio=oldW/newW`，在 8ms 软件 tick 中按同一条 ease-out cubic 计算 `scaleX = 1 + (oldRatio-1)*remain`，实时设置 `RadiusX = baseRadiusX / scaleX`；`MotionStopAll` 恢复原始半径。这样屏幕空间水平半径恒等于原始值，垂直半径由 ScaleY=1 保持不变，圆角始终为正圆。

**双向平滑（v0.2.10）**：变宽继续用 GPU Composition（`BackgroundFill` 缩放，最终容器更大，不裁切）；变窄改用**同步 XAML `CompositeTransform`** 驱动 `BackgroundFill` 的父级 Grid，在既有 8ms 软件 tick 中按同一 `MotionRemaining(t)` 更新 `ScaleX = 1+(oldRatio-1)*remain`、`TranslateX = dc*remain`，同时 `fill.RadiusX = baseRadiusX / scaleX`。v0.2.3 的父容器 Composition 动画因首帧提交延迟1–2帧，会先显示新布局（宽约缩到半程）再回弹到旧宽，再缓动，形成两边抖动/回弹；XAML Transform 在同帧生效可消除它。`SizeChanged` 时先按本主题麦克风栈几何（旧宽 + ΔMainStack×26/32，中心偏移 Δ×2/32）装好初始 Transform，使新布局首个可见帧仍是完整旧胶囊；`MotionStart` 在测量前先 `MotionStopAll` 还原预览（避免 `TransformToVisual` 把预览矩形当成新目标），测量实际新宽后再装精确 Transform。每 tick 重新赋值 `host.RenderTransform(transform)` 强制 WinUI 失效重绘；`MotionStopAll`/`MotionFinish` 恢复原 RenderTransform 与 RadiusX。

### 1.8 局限

- 大量绝对常数按主屏 2560×1440@100%、副屏 2560×1440@150% 调校；跨分辨率请重算。
- 结构识别以 `InactiveStackW`（输入法组是否存在）为条件；用户若隐藏主屏输入法指示，主屏也会被归为紧凑栏。
- fork 与上游 Taskbar Styler 版本存在源码差异；不要直接套用上游更新。

## 2. Taskbar Flyout Anchor P1

### 2.1 数据流

```text
Taskbar Layout P1 (explorer.exe, UI thread)
   ├─ MotionPublishFlyoutAnchors → %TEMP%\p1-flyout-anchors.txt  (explorerPID clockCenter controlCenter, DIP)
   └─ p1Motion baseline rects
SecondaryAnchorProbe.exe (separate process, UIAutomation)
   └─ %TEMP%\p1-secondary-clock-anchor.txt  (explorerPID physicalCenterX scale)
                    ↓
Taskbar Flyout Anchor P1 worker (explorer.exe background thread)
   ├─ FindWindow(ControlCenterWindow) → MoveCentered(controlCenter)
   ├─ FindWindow(Shell_InputSwitchTopLevelWindow) → MoveCentered(controlCenter − 81.5 DIP)
   └─ foreground/own notification HWND → per-monitor check → center/animate
```

### 2.2 锚点

- 主屏通知：Layout P1 的 `NotificationCenterButton` 中心（当前设置约 977 DIP）。
- 主屏快捷设置：ControlCenterButton 中心（约 1131 DIP）；DND 开启时随状态下组到 ~1153 DIP。
- 输入法：按 UIA 实测两输入指示按钮并集中心 = ControlCenter 中心 −81.5 DIP（普通态 1049.5 DIP，DND/紧凑后仍成立）。
- 副屏：helper 每 500ms 读取 `Shell_SecondaryTrayWnd` 的时钟物理中心；v103 紧凑后为约 −1388.5 物理 x。

### 2.3 主副屏识别

`MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST)` + `GetMonitorInfoW().dwFlags & MONITORINFOF_PRIMARY`。主屏使用 Layout P1 导出的 clockCenter；副屏使用 helper 物理中心。副屏通知窗口宽 540 DIP/px（150%）；实现同时接受 300–600 宽度，并按所属显示器 `rcWork` 进行裁切（副屏 work bottom=1368）。

### 2.4 通知面板动画

- 原生打开是原地淡入；MOD 先把通知窗口移到 `hideY=screenHeight+64` 等190ms，再按 `slideUpPx=round(782 * windowHeight/1392)`（副屏约769）做 265ms ease-out cubic 上滑；主屏 782/1392。
- 关闭由低级键鼠 hook 捕获 Esc/外部点击，按实测快捷设置关闭曲线在165ms内向下移动 `slideDownPx=round(1381 * windowHeight/1392)`（副屏约1357），再移出+WM_CLOSE；裁切到 taskbar 顶边。
- 主屏窗口 360×1392，副屏 540×1368；高度比例缩放保持位移占窗体比例一致。
- 输入守卫只在通知打开时安装，关闭即卸载；不拦截其它状态输入。

### 2.5 helper

`SecondaryAnchorProbe.cs`：单实例 mutex；`SetProcessDpiAwareness(2)`；取副屏 taskbar HWND，缓存时钟 UIA 元素，每500ms只读 `BoundingRectangle` 并在20轮后重新定位；输出 UTF-16LE BOM 文件；约 0.26% 单核 CPU、约 32MB。`flyout-anchor-p1.wh.cpp` 的 `EnsureSecondaryAnchorHelper()` 在 `Wh_ModInit` 中用 `CreateProcessW` 启动 `%LOCALAPPDATA%\TaskbarP1\SecondaryAnchorProbe.exe`。

### 2.6 局限

`81.5 DIP` 输入偏移、主屏 clock/control 锚点来自本仓库 Layout P1；更换主题/按钮宽度需同步改常量。所有窗口操作只改 X（或通知动画 Y），不改大小、Z 序、焦点；仅 Windows 11 build 26300 验证。

### 1.9 冷启动事件驱动初始化（source 0.2.0）

**症状**：真实重启后最初片刻，豆包语言字/麦克风/部分托盘项缺失或错位，数秒后恢复；重启 Explorer 后通常正常。原因不是静态样式错误，而是任务栏 XAML 初始化时序。

**根因**：
- 豆包输入指示宿主在独立 XAML 窗口 `Windows.UI.Input.InputSite.WindowClass` 中，与任务栏 bridge 不属于同一创建序列。
- 原代码 `OnWindowCreated` / `GetXamlHostWnds()` 只枚举 `XamlExplorerHostIslandWindow` 与 `Shell_InputSwitchTopLevelWindow`，没覆盖 InputSite 宿主；同时 `OnVisualTreeChange` 在 `!g_initializedForThread` 时直接 `return S_OK`，来自未初始化 UI 线程的 Add 事件被丢弃。两者叠加导致该树的风格规则永远没在首次启动应用。
- 0.1.2–0.1.5 的定时刷新/重扫只是绕过（0.1.2 完整 teardown 会黑闪；0.1.3+ 静默重新 advise 无黑闪，但仍有可见时间窗），现已全部删除。

**v0.2.0 修法（事件驱动，无兜底）**：
1. `OnVisualTreeChange` 不再丢弃未初始化线程的事件：先调用 `InitializeForCurrentThread()`（加载该线程规则、设置 `g_initializedForThread=true`），然后照常处理当前 Add 元素。诊断文件会写 `P1 LAZY INIT start/done`（仅在真的遇到这种 late-thread 事件时）。
2. `GetXamlHostWnds()` 与 `OnWindowCreated` 加入 `Windows.UI.Input.InputSite.WindowClass`，输入指示宿主一创建就初始化该线程并接入 TAP。
3. 删除 `P1ColdBootRefreshThread`、`P1ReapplyStylesQuietly` 及所有 `Sleep/CreateThread` 定时逻辑；不再有周期性扫描。

**验证**：0.2.0 编译部署成功（Explorer 新 PID 16496，21:31:45）；诊断文件不再出现任何 COLD-BOOT 定时标记（保持旧写入时间21:28:27），任务栏对齐（UIA x1111/1132），无调度线程/黑闪。真实系统重启由下一次开机确认；若发生了惰性初始化，`%TEMP%\p1-native-diag.txt` 会出现 `P1 LAZY INIT start/done`。设置仍为 v115。
