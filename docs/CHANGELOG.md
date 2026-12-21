# Changelog

## 2026-12-20 — 容器整理与最终版

### Taskbar Layout P1 — settings v115 / source 0.2.10

- **source 0.2.10 消除收缩抖动/回弹**：v0.2.3 父容器 Composition 收缩动画首次提交晚1–2帧，先露中间布局→回弹旧宽→再缓动，两边像抖动。0.2.10：收缩改为同步 XAML `CompositeTransform` 驱动外层 Grid，8ms tick 同曲线更新 ScaleX/TranslateX 并补偿 RadiusX；`SizeChanged` 先用预测几何（改宽=ΔMainStack×26/32）装初始变换保持旧胶囊，`MotionStart` 先还原预览再测真实新几何，最后恢复原变换/半径。v0.2.4–0.2.9 为内部迭代（原位Start太早、LayoutUpdated仍晚、原生动画实验、Composition prime不生效）未单独发布。高帧率实测变宽GPU平滑；变窄帧边界112→…→123 / 764→…→749 单调平滑、无回弹，圆角全程完整，稳定态正常；p1Diagnostics恢复0、p1Motion=1。
- **source 0.2.3 双向平滑动画**：0.2.2 变窄直接snap导致方向不对称。0.2.3 收缩时不再缩放 BackgroundFill，而是缩放其父级 Grid（位于全宽 TaskbarBackground 内，可画出旧宽胶囊而不被最终容器裁切），仍然反向补偿 fill.RadiusX。已用关闭 Notepad 任务栏按钮触发真实收缩并高帧率抓帧：收缩帧约0.90–1.50s 连续变化，左右圆角全程完整、无裁剪直边，变宽/变窄都有260ms缓动。
- **source 0.2.2 收缩不裁剪**：v0.2.1 圆角已保持圆形，但收缩时旧外框比最终布局宽，background-fill 的 Composition Scale 超出最终容器边界而被裁出直边。v0.2.2 只在扩张时缩放背景（在最终更大容器内不越界）；收缩时背景立即采用最终宽度，仅内容/图标继续平滑归位，消除裁剪感。部署后0.2.2启用、状态正常。
- **source 0.2.1 胶囊圆角保持**：p1Motion 对 BackgroundFill 横向 Scale 动画会让圆角随宽度变形（触发/关闭麦克风时胶囊变长、圆角被拉平）。新增反向 RadiusX 补偿：保存原始 RadiusX/Y 与 oldRatio，8ms tick 中按同一缓动设置 `RadiusX = baseRadiusX / scaleX`，MotionStopAll 恢复。高帧率实测触发麦克风动画：起止同宽不同圆角轮廓一致，圆角保持正圆；撤销/等待结束状态正常。
- **source 0.2.0 事件驱动初始化（替代全部定时兜底）**：根因是输入指示宿主 `Windows.UI.Input.InputSite.WindowClass` 的 XAML 树晚注册，来自未初始化 UI 线程的 Add 事件在 `OnVisualTreeChange` 被早退丢弃，且 `GetXamlHostWnds`/`OnWindowCreated` 未覆盖该窗口类。v0.2.0：未初始化线程收到 Add 时就地 `InitializeForCurrentThread()` 后继续处理（诊断写 `P1 LAZY INIT start/done`），并把 InputSite 窗口类加入早期初始化/枚举。删除 `P1ColdBootRefreshThread`、`P1ReapplyStylesQuietly` 与所有定时逻辑。部署验证：新 Explorer PID16496 后无任何 COLD-BOOT 定时标记，任务栏对齐、无黑闪。真实重启待下一次开机确认。
- **source 0.1.5 首轮再提前（已废弃的定时兜底）**：0.1.4 首轮在TAP初始化后2s，真实重启仍能肉眼看到短暂错位。0.1.5 首轮提前到0.8s，之后约1.5/3/6/12/24s兜底（共6次静默重扫，保留已应用样式，不黑闪）。部署后6轮标记完成、任务栏保持对齐。
- **source 0.1.4 提前静默自愈**：0.1.3 的静默重扫首轮在注入后约12s，虽无黑闪但错位仍持续约十余秒。0.1.4 让线程先等待 `g_initialized`（TAP 已初始化），随后累计约2s、5s、10s、18s、30s各执行一次 `P1ReapplyStylesQuietly()`（保留已应用样式，不 teardown）；开机后数秒内补齐晚到元素且无黑闪。部署后5轮 QUIET RESTYLE 标记完成，末次21:06:33，UIA保持对齐。
- **source 0.1.3 静默自愈**：0.1.2 的定时刷新会先卸载全部样式再重建，真实开机虽能恢复但任务栏黑闪一下。0.1.3 改用重新 advise XAML watcher 的静默重扫（保留已应用样式与规则，不调用 UninitializeForCurrentThread），让完整树再次走幂等的 ApplyCustomizations 补齐晚到元素；线程仍由 Wh_ModInit 在约12s/30s触发，日志改为 `P1 COLD-BOOT QUIET RESTYLE start/done`。部署后两轮标记完成，任务栏保持对齐无 teardown。
- **source 0.1.2 冷启动自愈修正**：0.1.1 的延时线程创建在 `Wh_ModAfterInit` 的 `initialize` 分支内；冷启动时任务栏窗口可能尚未创建，线程未启动（日志未更新可证）。0.1.2 改从 `Wh_ModInit` 无条件启动线程，注入后约12秒、30秒各调用一次 `Wh_ModSettingsChanged()`。部署验证标记在20:23:31/20:23:49出现，之后输入指示自动对齐（UIA x1111/1132，gap13/12）。
- **source 0.1.1 冷启动自愈（已被0.1.2取代）**：真实重启复现 v115 的 Margin 规则在冷启动首次注入时未应用到晚注册的豆包头像（仅热重载/重启 Explorer 生效）。fork 在 `Wh_ModAfterInit` 后启动一次性线程，12 秒后调用 `Wh_ModSettingsChanged()` 做完整样式重初始化，并向 `%TEMP%\p1-native-diag.txt` 写 `P1 COLD-BOOT REFRESH start/done` 标记。部署验证：新 Explorer 启动后标记出现，UIA 按钮 x1111/1143 → x1099/1120，头像 gap 恢复13/12px。设置仍是 v115：`Margin=-11,0,11,0`。
- **v115 豆包输入法头像开机错位修复**：`ContentPresenter[2]`（豆包头像）改用 `Margin=-11,0,11,0` 并向 `RenderTransform X=0` 让位，修复 fresh Explorer 启动时原生重建覆盖 RenderTransform 导致头像紧贴右侧屏幕图标的问题。重启 Explorer 后验证「中/英」均为语言字→头像12–13px、头像→屏幕图标12px对称；切换输入法后仍保持。
- **v109 Show Desktop 线宽加粗**：v105 将线高调为16px后只有1px粗。v109 用 `RenderTransformOrigin=0.5,0.5` + `<ScaleTransform ScaleX="2" ScaleY="1" />`（规则57/58）将线加粗到约2px，覆盖 x1626–1628、中心x1627不变；高度保持16px（y1408–1423）。未改元素测量宽度，UIA坐标/锚点(977,1131)/其余布局均未变化。
- **v105 Show Desktop 线高修正**：`Rectangle#ShowDesktopPipe` 显式 `Height=16`（`controlStyles[57].styles[1]` 与 `[58].styles[3]`）；实测竖线由 y=1404–1427（24px）缩为 y=1408–1423（16px），与相邻16px托盘图标同高同中心。
- **v104 双分隔线修复**：v103 在 `controlStyles[54].styles[1]` 使用动态 `Opacity`，主屏上 Gripper 与 BackgroundStroke 同时可见（x≈1194 与 1198–1199）。v104 将 Gripper 全局 `Opacity=0`，两屏只保留 BackgroundStroke 单线；主屏中心仍 x≈1194、副屏中心 x≈1248，其它布局不变。
- 保持单胶囊 Dock、动态麦克风布局、DND 时钟悬停(Width81, Margin9)、显示桌面常显线+悬停、运行点、玻璃 hover。
- 修正副屏：用 `InactiveStackW<1` 结构条件替代 `DockContainerWidth<2000` 宽度阈值；删除全部宽度阈值判断。
- 副屏采用 150% 缩放的紧凑布局：胶囊由 396→348px（两个运行图标时），时钟/图标组向内收，分隔线居中（两侧约21/20px）；随任务按钮数量自动收放。
- 微软拼音「拼」字垂直对齐 1px（仅 `LanguageInnerTextBlock`，不影响中/英与豆包图标）。
- 保持主屏坐标与外观不变；本轮测试期间未重启 Explorer。

### Taskbar Flyout Anchor P1 — 0.2.14

- 支持通知/日历在副屏 150% 缩放下的定位（540×1368）：自动识别所属显示器、按副屏 work area 裁切。
- 主/副屏识别改为 `MONITORINFOF_PRIMARY`；新增 `SecondaryAnchorProbe` helper 动态提供副屏时钟锚点。
- 副屏通知使用与主屏同比例缩放的上滑/下滑动画（slideUp 769、slideDown 1357，约 265/165ms）；主屏保持 782/1381 与原有计时。
- 保留：通知/日历居中时钟、快捷设置居中 ControlCenter、输入法面板居中输入指示组；输入面板固定偏移 81.5 DIP。
- helper 由每200ms全树 UIA 改为缓存元素每500ms采样（CPU 3.1%→0.26%）。

### 早期里程碑

- Flyout Anchor 0.1.x：从独立 EXE 助手迁入 Windhawk MOD；通知、快捷设置锚定。
- 0.2.3–0.2.11：通知上滑/下滑动画、DWM 裁切防盖任务栏、高刷与 DwmFlush 对齐、输入守卫。
- Layout settings v49–v67：显示桌面移入胶囊/常显竖线/真实 hover、恢复主屏左侧边界。
- Layout settings v68–v81：DND 模式时钟 hover 居中及右侧组 4 DIP 平衡。

## 2026-11-12 — Taskbar Styler Lite 1.0.0

- 独立自研简化 Taskbar Styler：选择器/样式引擎、5 套主题、热重载、禁用恢复，并完成真机验证与教学文档。见 `taskbar-styler-lite/README.md`。
