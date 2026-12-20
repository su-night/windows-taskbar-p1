# 05 - macOS 27 Dock 风格主题设计与实现

> 目标：在 Windows 11 任务栏上做出一眼可辨认的「macOS 27 Dock（Liquid Glass）」风格。
> 本文记录参考图拆解、Windows 任务栏 XAML 上的映射方案、实现细节、实测效果与局限。
> 最终效果截图：screenshots/06-macos-dock-taskbar.png、screenshots/07-macos-dock-zoom.png。

## 1. 参考图拆解（macOS 27 Dock）

从用户提供的参考图（262x74 px）可读出以下视觉要素：

| 要素 | 观察 |
| --- | --- |
| 形状 | 底部居中的一条胶囊形圆角条，圆角约为高度的 50% |
| 背景 | 半透明深灰玻璃，背后壁纸被模糊/提亮；有极细亮边（顶部高光） |
| 图标 | 6 个等尺寸圆角方形彩色 app 图标，无文字标签，间距均匀 |
| 运行指示 | 图标下方的小圆点（Safari 下方可见） |
| 分区 | 图标区与右侧文件夹、废纸篓区之间有一条细竖分割线 |
| 位置 | 悬浮在屏幕底部上方，左右留出大片壁纸 |
| 交互 | macOS 默认有 hover 放大（magnification）与点击弹跳动画 |

## 2. Windows 11 任务栏映射

Windows 任务栏与 macOS Dock 的结构差异很大，逐项映射如下：

| macOS Dock 要素 | Windows 侧实现（本主题） | 达成度 |
| --- | --- | --- |
| 底部居中胶囊条 | Taskbar.TaskbarFrame 置 HorizontalAlignment=Center（宽度自动收缩到内容宽），把 BackgroundFill 矩形设 RadiusX/Y=24、上下 Margin | 达成 |
| 半透明玻璃 | BackgroundFill 的 Fill 设为深色半透明渐变（上浅下深）；AcrylicBrush 实测在本机任务栏 XAML 宿主不渲染（FallbackColor 透明时胶囊几乎不可见），因此只能做「玻璃感」而非真模糊 | 近似 |
| 细亮边 | Rectangle#BackgroundStroke 设 Stroke=#4DFFFFFF、StrokeThickness=1、Radius=24 | 达成 |
| 图标与图标底板 | 图标 Image 提到 30px；给每个任务栏按钮加圆角玻璃底板（38x38、圆角 12、半透明白边），弱化 Windows 方形图标与 macOS 圆角图标的差异 | 部分 |
| 运行小圆点 | Rectangle#RunningIndicator 改成 4x4、圆角、白色、贴底 | 达成 |
| 隐藏搜索框、任务视图、小组件 | Visibility=Collapsed | 达成 |
| 隐藏系统托盘（时钟、网络等） | SystemTray.SystemTrayFrame Visibility=Collapsed；同时隐藏原任务栏自带的 BackgroundStroke（否则会在胶囊上方留一条白线） | 达成（代价见第 5 节） |
| 右侧文件夹、废纸篓与竖分割线 | Windows 任务栏没有对应元素；托盘也不在可居中的 TaskbarFrame 内，无法并入同一胶囊 | 未达成 |
| hover 放大、弹跳动画 | 需要指针交互与动画（超出样式引擎能力） | 未达成 |

## 3. 实现（themes/macos-dock.json）

主题由 12 条 target 规则组成，关键规则：

    Taskbar.TaskbarFrame
        HorizontalAlignment=Center        # 宽度收缩并居中 -> 胶囊条
    Taskbar.TaskbarFrame > Grid#RootGrid > Taskbar.TaskbarBackground
        Margin=-22,0,-22,0                # 让背景比图标区更宽 -> 左右内边距
    ... > Taskbar.TaskbarBackground > Grid > Rectangle#BackgroundFill
        Fill:=<SolidColorBrush Color="$dockFill" />   # 玻璃底色（#B33A3A46）
        RadiusX=24 / RadiusY=24 / Margin=0,3,0,3
    Rectangle#BackgroundStroke
        Fill=Transparent / Stroke:=<SolidColorBrush Color="$dockBorder" />
        StrokeThickness=1 / RadiusX=24 / RadiusY=24
    Grid#IconPanel > Windows.UI.Xaml.Controls.Image#Icon,
    Taskbar.TaskListLabeledButtonPanel#IconPanel > ...Image#Icon
        Width=32 / Height=32
    Taskbar.TaskListButtonPanel
        Width=58                          # 图标间距
    Rectangle#RunningIndicator
        Height=4 / Width=4 / Radius=2 / Fill=#E6FFFFFF / VerticalAlignment=Bottom
    SystemTray.SystemTrayFrame
        Visibility=Collapsed              # 纯 Dock 形态（隐藏托盘/时钟）
    Taskbar.SearchBoxButton / TaskView / AugmentedEntryPointButton
        Visibility=Collapsed

可调参数（styleConstants）：

- dockFill：玻璃底色（RGBA）。参考值 #B33A3A46（约 70% 灰）。
  调低 alpha 更透出壁纸；本机实测 alpha 0x80 左右已能看出壁纸。
- dockBorder：亮边颜色。参考 #4DFFFFFF。

## 4. 开发过程与调参记录

1. v1/v2：TaskbarFrame 固定 Width=1240 居中 -> 发现托盘不在 frame 内、胶囊右侧出现独立托盘区；
   改为宽度 Auto + 居中，让胶囊收缩到图标内容。
2. v3：尝试用 CommonStates 视觉状态做 hover 高亮；引擎新增视觉状态（@Group/@State）解析、
   祖先 VSG 查找、订阅 + 轮询兜底；实测本机 26H2 任务栏 hover 时该组状态未变化，hover 不生效
   （详见 docs/04 §9），最终主题移除了 hover 规则，保留系统默认 hover 反馈。
3. v4-v8：调整内边距（负 margin）、图标大小、运行小圆点、圆角与玻璃透明度。
4. 用户反馈「效果太差、副屏更差」后，v10-v15 做了结构性修复：
   - 发现副屏任务栏（Shell_SecondaryTrayWnd 下的 XAML bridge）此前未初始化；已在 hooks 中枚举并初始化，
     且主副屏共用同一套规则（本机两者 XAML 线程相同，thread_local 无法区分，故不做分屏差异样式）。
   - 删除了会在胶囊上方留下白线的错误描边规则，改为隐藏原生 BackgroundStroke，边框画在背景矩形自身上。
   - 放弃固定宽度/图标强行放大/渐变描边等导致拥挤、错位的写法；改为深色半透明渐变胶囊 + 38px 圆角玻璃底板 + 30px 图标。
   - 在双屏（2560x1440 + 2560x1440）上截图确认两屏样式一致、无白线/错位。
5. 最终（v15）：深色玻璃胶囊（#B33A3A46 -> #CC23232B）、圆角 20、1px 白色亮边、30px 图标 + 38px 玻璃底板、
   4px 白色运行圆点；隐藏搜索框/任务视图/托盘/原任务栏描边。

## 5. 已知限制（与 macOS Dock 的差距）

1. 没有 hover 放大/弹跳动画：这类效果需要指针跟踪 + XAML 动画，样式引擎做不到；
   若需要，应做成独立桌面 Dock 应用（另一个项目）。
2. 没有真模糊：已实测 AcrylicBrush 在本机任务栏 XAML 宿主不渲染（把 FallbackColor 设为全透明后胶囊几乎完全消失，
   说明没有走亚克力模糊路径）。要真模糊需要移植原版 WindhawkBlur（D2D 效果图）到本 mod 的样式引擎；
   这是下一步最值得做的升级。
3. 没有右侧分区/竖分割线/废纸篓：Windows 任务栏没有这些元素，无法用样式添加；
   参考图里的文件夹/废纸篓只能以普通 app 图标近似（如已固定的文件资源管理器）。
4. 任务栏高度固定 48px：macOS Dock 更高，Windows 侧胶囊最多 42px 高（上下各 3px 留白）；
   想要更高需要另外的「任务栏高度」类 mod。
5. 托盘/时钟被隐藏：为了纯 Dock 形态，本主题隐藏了 SystemTray.SystemTrayFrame。
   如果需要时钟/托盘，可删掉该隐藏规则，或等后续增加 macos-dock-tray 变体。
7. 副屏说明：已验证副屏任务栏（Shell_SecondaryTrayWnd 的 XAML 桥）会被初始化并应用同一套样式；
   本机双屏截图见 screenshots/06/08。若某块屏幕 DPI/任务栏高度不同，胶囊高度按 48px 任务栏设计，可能仍需微调。
6. 图标本身是 Windows 应用图标（非 macOS 圆角方形美术资源），观感会有差异。

## 6. 复现 / 回退

    # 应用主题（mod 已启用时热重载）
    pwsh scripts/set-theme.ps1 -Theme macos-dock

    # 回退到默认外观
    pwsh scripts/set-theme.ps1 -Reset

    # 完全退出本 mod（恢复 Windows 默认任务栏）
    & 'C:\Program Files\Windhawk\windhawk-cli.exe' mod disable local@taskbar-styler-lite
    & 'C:\Program Files\Windhawk\windhawk-cli.exe' mod enable windows-11-taskbar-styler

注意：应用前需先禁用原版 Windows 11 Taskbar Styler（XAML 诊断消费者唯一）。