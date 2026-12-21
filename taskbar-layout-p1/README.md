# Taskbar Layout P1

Windows 11 「单胶囊 Dock」任务栏布局实验分支，基于 [m417z 的 Windows 11 Taskbar Styler](https://github.com/ramensoftware/windhawk-mods)（GPL-3.0）修改。

- MOD ID：`taskbar-layout-p1`（从本地 `.wh.cpp` 安装后 Windhawk 通常显示为 `local@taskbar-layout-p1`）
- MOD 版本：`0.2.10`
- 配套设置快照：`settings/taskbar-layout-p1.settings.json`（v115，309 个 key，针对本机最终状态）

## 文件

| 文件 | 说明 |
| --- | --- |
| `taskbar-layout-p1.wh.cpp` | 完整 fork 源码，单文件 Windhawk MOD（与上游同结构，新增 P1 动态布局、运动与锚点导出） |
| `settings/taskbar-layout-p1.settings.json` | 最终样式/常量设置，需要导入后才得到截图里的布局；**不是**上游默认主题 |

## 功能

最终配置（v115）实现：

- **One-capsule Dock**：时间、输入法、网络/音量/电池、开始按钮、应用图标与托盘合并进一个居中玻璃胶囊；原生背景、启动/任务区域均保留可点击性。
- **动态麦克风槽位**：`MainStackW` / `InactiveStackW` / `ControlCenterW` 等由每块任务栏自身元素捕获，`styleConstants` 算出 `StageLeft`、`AppShift`、`ClockShift`、`StatusShift`、`InputShift`、`ControlShift`、`MainShift`、`DividerShift`、`StrokeShift`，麦克风出现/消失时胶囊和相邻组自动让位。
- **勿扰模式适配**：DND on 时额外新增的 32px 通知按钮使内容右扩；`ClockW>100` 条件下输入法与状态组右移 4 DIP，时钟悬停胶囊固定在时钟文本区（Width 81、Left margin 9、文字两侧约 5/6 px），不再压住 DND 图标。
- **紧凑副屏布局**：不按分辨率猜主副屏，而是用该任务栏实际捕获的 `InactiveStackW<1` 区分精简副屏栏。副屏额外：`StageLeft +25 DIP`、`AppShift -7 DIP`、背景右 margin 等量展开、`StrokeShift -25.333 DIP`；最终把 `Taskbar.Gripper#GripperControl` 的 `Opacity` 设为 0，只保留 `BackgroundStroke` 一条分隔线（修复 v103 主屏出现的一条多余分隔线）。胶囊随运行图标数量自动收放并保持屏幕居中。
- **显示桌面**：`ShowDesktopStack` 收进胶囊内（RenderTransform X=-17）；`ShowDesktopPipe` 常显白色 55% 线，显式 `Height=16` 与相邻托盘图标（16px 高）等高、垂直中心一致（y=1408–1423）；v109 再用 `ScaleTransform ScaleX=2`（原点0.5,0.5）把原本1px细线加粗到约2px（抗锯齿覆盖 x1626–1628，中心 x1627 不变）；并在真实 PointerOver / Pressed 时变纯白/更亮。
- **运行中/MRU 指示点**：小圆点 3px、下移 2px、半透明白色。
- **悬停玻璃胶囊**：时钟/控制中心 30px 高、圆角 10、冰蓝透明背景及状态描边；图标 hover 统一 24px 高、圆角 7。
- **豆包输入法头像对齐（v115）**：默认 `controlStyles[52]` 用 `RenderTransform X=-11` 把第二个 `ContentPresenter`（豆包头像）拉近语言字；但刚开机时该 RenderTransform 会被原生输入指示重建覆盖，导致头像停在原生槽位（头像紧贴右侧屏幕图标、距语言字约23px）。v115 将 transform 置 `X=0`，改用布局属性 `Margin=-11,0,11,0`（负左/正右等量），让头像单独左移 11px 而右侧图标位置不变，且启动阶段持续有效。实测刚启动后无论「中」还是「英」：语言字→头像约12–13px、头像→屏幕图标约12px，对称；输入法切换后同样保持。
- **冷启动事件驱动初始化（v0.2.0）**：真实系统重启时，豆包输入指示所在 XAML 树（`Windows.UI.Input.InputSite.WindowClass`）可能晚于任务栏初始化，其元素 Add 回调到达未初始化的 UI 线程后被早退丢弃，造成开机初瞬头像/图标错位。旧版本用定时重扫兜底（0.1.1–0.1.5，含黑闪→静默重扫）已全部移除。v0.2.0 从根因下手：`OnVisualTreeChange` 遇到 `!g_initializedForThread` 时改为 **惰性调用 `InitializeForCurrentThread()`** 并继续处理该 Add；同时把 `Windows.UI.Input.InputSite.WindowClass` 纳入 `GetXamlHostWnds()` 与 `OnWindowCreated`，在输入指示宿主创建时就初始化其线程。无定时器、无轮询、无 teardown；诊断偶尔可见 `P1 LAZY INIT start/done`。
- **微软拼音「拼」字对齐**：`SystemTray.AdaptiveTextBlock#LanguageInnerTextBlock > TextBlock#InnerTextBlock` 的 `TranslateTransform Y=1`，只影响「拼」，使其与「英/中」及相邻图标视觉基线一致。
- **任务栏布局动画**：`p1Motion=1` 时做 260ms 居中缓动。**变宽**用 Composition GPU 时间线缩放 `BackgroundFill`（最终容器更大，不越界）；**变窄**用同步 XAML `CompositeTransform` 缩放外层 Grid，在 8ms tick 上用同一条缓动曲线更新 ScaleX/TranslateX，并反向补偿 `fill.RadiusX = baseRadiusX / scaleX`，结束恢复原 RenderTransform。收缩动画不再走 Composition：后者首次提交有1–2帧延迟，会先露出新布局再回弹到旧宽（用户看到的两边抖动）。`SizeChanged` 里先用主题几何预测的新宽（32-DIP 麦克风栈=26 DIP胶囊变化）装好初始变换，避免首个布局帧跳变。`p1Diagnostics=0` 时无额外日志开销。
- **锚点导出**：Clock / ControlCenter 实时中心写入 `%TEMP%\p1-flyout-anchors.txt`，供 Flyout Anchor P1 使用。

## 截图

- 主屏：`../docs/screenshots/primary-taskbar.png`
- 副屏（两枚运行图标）：`../docs/screenshots/secondary-taskbar.png`
- DND 时钟悬停：`../docs/screenshots/dnd-clock-hover.png`
- 输入法指示：`../docs/screenshots/pinyin-indicator-en.png` / `pinyin-indicator-zh.png`
- 副屏时间面板：`../docs/screenshots/secondary-time-panel.png`

## 安装

> 先安装 Windhawk 2.x 与开发工具；在管理员 PowerShell 中运行。

```powershell
$cli = 'C:\Program Files\Windhawk\windhawk-cli.exe'
& $cli mod install --file .\taskbar-layout-p1\taskbar-layout-p1.wh.cpp --disabled
pwsh .\tools\import-settings.ps1 -SettingsFile .\taskbar-layout-p1\settings\taskbar-layout-p1.settings.json
& $cli mod enable local@taskbar-layout-p1
```

如 `mod list --json` 显示的实际 ID 不是 `local@taskbar-layout-p1`，通过 `tools/import-settings.ps1 -ModId <实际ID>` 指定。启用前关闭原版 `windows-11-taskbar-styler`、`taskbar-styler-lite` 或其它使用 XAML 诊断的 MOD。

卸载/回退：

```powershell
& $cli mod disable local@taskbar-layout-p1
& $cli mod remove  local@taskbar-layout-p1
```

## 环境假设与已知限制

- 最终设置按 **主屏 2560×1440（100%，右侧） + 副屏 2560×1440（150%，左侧，任务栏高 72px）** 调校；主屏公式中还含绝对常量（`MainShift` 的 `2256`）。其它分辨率/缩放/任务栏方向需要自行重算 `StageLeft` / `AppShift` / `MainShift` 等常量。
- 副屏识别是结构性判定：`InactiveStackW<1` 表示该任务栏没有输入法状态组。若在**主屏**隐藏了输入法指示组导致其宽度为 0，也会被按紧凑栏处理；这是本实验配置的已知边界。
- 动态变量以本机 XAML 元素名/结构为准（`NotificationCenterButton`、`ControlCenterButton`、`NonActivatableStack`、`MainStack`、`Grid#SystemTrayFrameGrid` 等）；不同 Windows Build 可能变化。
- 显式依赖设置文件中的大量自定义规则；只安装 `.wh.cpp` 不会自动得到截图效果。建议先在测试环境/Windhawk 设置导出中备份。
- DND 适配只在主屏验证；副屏不显示 DND 按钮。
- 本 fork 基于 GPL-3.0 上游代码；请遵循 GPL-3.0 再分发。详见仓库根 `LICENSE` 与 `NOTICE.md`。
