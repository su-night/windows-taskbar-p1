# Windows Taskbar P1 Mods

Windows 11 任务栏定制项目合集：一套围绕 Windhawk 的「单胶囊 Dock」任务栏布局、浮层定位与动画、以及独立的任务栏样式引擎实验。

> 个人实验性项目，针对 Windows 11 26H2（build 26300 系列）与 Windhawk 2.0-alpha 验证。Windows 更新可能改变任务栏 XAML 结构，升级前请先备份配置并准备回退。

## 效果预览

![主屏任务栏](docs/screenshots/primary-taskbar.png)

![副屏任务栏](docs/screenshots/secondary-taskbar.png)

![副屏时间面板](docs/screenshots/secondary-time-panel.png)

## 仓库包含的 MOD

| 目录 | Windhawk MOD | 版本 | 说明 |
| --- | --- | --- | --- |
| [taskbar-layout-p1](taskbar-layout-p1/README.md) | Taskbar Layout P1 | 0.2.10（配置 v115） | 基于 m417z Taskbar Styler 的增强分支：单胶囊 Dock、动态麦克风区、勿扰模式、副屏紧凑布局、分隔线、悬停胶囊与任务栏布局动画 |
| [taskbar-flyout-anchor-p1](taskbar-flyout-anchor-p1/README.md) | Taskbar Flyout Anchor P1 | 0.2.14 | 让通知/日历、快捷设置、输入法面板跟随各自任务栏按钮，并为通知面板提供滑入/滑出动画；支持主屏与 150% 缩放副屏 |
| [taskbar-styler-lite](taskbar-styler-lite/README.md) | Taskbar Styler Lite | 1.0.0 | 独立、从零实现的 CSS 风格任务栏样式 MOD，内置 5 套主题，并附完整开发文档 |

三个 MOD 放在同一个仓库维护，但用途不同：前两个是一套需要配合使用的「单胶囊布局 + 浮层锚定」方案；`taskbar-styler-lite` 是独立的样式引擎实验，不依赖前两个 MOD。

## 核心特性

### Taskbar Layout P1

- 将时钟、状态区、开始按钮、应用与托盘收进同一枚居中玻璃胶囊（One-capsule Dock）
- 以 `ActualWidth` 捕获动态宽度，麦克风/输入法出现时自动让位，不靠固定像素硬编码布局
- 勿扰（DND）按钮出现时自动把右侧组右移 4 DIP，并重新居中时钟悬停胶囊
- 主屏/副屏不再按分辨率阈值识别：按任务栏实际拥有的输入法状态组（`InactiveStackW`）区分完整任务栏与精简任务栏
- 副屏采用 150% 缩放适配后的紧凑布局：36px 图标、时钟与分隔线/开始按钮对称排布，随运行应用数量自动收放并保持居中
- 常显「显示桌面」竖线并提供真实 PointerOver / Pressed 反馈；显示桌面按钮收进胶囊，常显竖线高16px与相邻托盘图标等高、线宽约2px
- 微软拼音「拼」字垂直光学对齐 1px
- 冷启动事件驱动初始化（v0.2.0）：移除全部定时重试；`OnVisualTreeChange` 遇到未初始化 UI 线程的 Add 事件时就地惰性初始化并应用样式，并把 `Windows.UI.Input.InputSite.WindowClass`（豆包输入指示宿主）纳入 `OnWindowCreated` / `GetXamlHostWnds` 的早期初始化范围
- 豆包输入法头像间距纠正：头像第二项改用左右对称 Margin（-11/0/11/0）替代启动时被原生输入指示重建覆盖的 RenderTransform；刚开机时「英/中」→头像→屏幕图标的空隙都恢复为约 12–13px 对称
- 通过 260ms 居中缓动实现任务栏布局过渡（`p1Motion=1`）：变宽用 Composition 缩放填充，变窄用同步 XAML CompositeTransform 驱动外层容器；胶囊双向变化时反向补偿 `RadiusX`，圆角保持正圆、无裁剪，也无收缩首帧回弹抖动
- 将时钟、控制中心、输入法组等实时锚点导出给 Flyout Anchor P1

![勿扰模式时钟悬停](docs/screenshots/dnd-clock-hover.png)

![输入法指示器英文对齐](docs/screenshots/pinyin-indicator-en.png)

### Taskbar Flyout Anchor P1

- 通知/日历面板：主屏、副屏分别居中到各自任务栏的时钟按钮
- 快捷设置：居中到控制中心按钮（网络+音量+电池组）
- 输入法选择面板：居中到输入法指示器组（普通 / 勿扰 / 动态布局均跟随）
- 通知面板具备与快捷设置一致的打开上滑、关闭下滑与任务栏边缘裁切动画
- 主副屏识别使用 `MonitorFromWindow` + `MONITORINFOF_PRIMARY`；副屏时钟锚点由专用 `Shell_SecondaryTrayWnd` 采样 helper 提供
- 不重启 Explorer、不改动其它窗口；动画只移动 X 或通知窗口 Y，尺寸/Z 序/焦点均保持原样

### Taskbar Styler Lite

- 自研的简化 Taskbar Styler：目标选择器 + 属性样式引擎、热重载、禁用即恢复
- 内置 macOS 27 Dock、translucent、dock、WinXP、clean 五套主题
- 附原版 MOD 逆向分析、设计与真机验证记录；详见 [其 README](taskbar-styler-lite/README.md)

## 快速开始

以下命令需在**管理员 PowerShell** 中执行；先安装 [Windhawk](https://windhawk.net/) 与 Windhawk 开发工具（编译器）。

```powershell
$cli = 'C:\Program Files\Windhawk\windhawk-cli.exe'

# 1) 安装并启用 Taskbar Layout P1（禁用态安装，先导入设置再启用）
& $cli mod install --file .\taskbar-layout-p1\taskbar-layout-p1.wh.cpp --disabled
pwsh .\tools\import-settings.ps1 -SettingsFile .\taskbar-layout-p1\settings\taskbar-layout-p1.settings.json
& $cli mod enable local@taskbar-layout-p1

# 2) 部署副屏时钟锚点 helper，然后安装并启用 Flyout Anchor P1
pwsh .\taskbar-flyout-anchor-p1\build-helper.ps1 -Deploy
& $cli mod install --file .\taskbar-flyout-anchor-p1\flyout-anchor-p1.wh.cpp --disabled
& $cli mod enable local@taskbar-flyout-anchor-p1
```

详细步骤、MOD ID 确认、依赖关系与回退方式见 [docs/installation.md](docs/installation.md)。

## 兼容性与限制

- **本项目不是即插即用的通用皮肤**：`taskbar-layout-p1` 的最终配置按 `2560×1440@100%（主屏）+ 2560×1440@150%（副屏，左侧）` 调校，部分公式含该布局的绝对常量（如 `2256`）。其它分辨率/缩放/任务栏位置需要按 [docs/architecture.md](docs/architecture.md) 调整 `styleConstants`。
- **XAML 诊断消费者互斥**：Taskbar Layout P1 基于原版 Taskbar Styler；不要同时启用原版 `windows-11-taskbar-styler`、`taskbar-styler-lite` 或其它竞争 XAML 诊断的 MOD。
- **依赖 Explorer 注入**：Windows 功能更新、任务栏改版可能令选择器或 XAML 字段失效；使用前请先备份当前 Windhawk 设置并确认能用 `windhawk-cli mod disable` 回退。
- **副屏锚点 helper 为外部 EXE**：Flyout Anchor P1 在初始化时自动启动 `%LOCALAPPDATA%\TaskbarP1\SecondaryAnchorProbe.exe`（单实例，约 0.26% CPU）。若杀软拦截请手动部署或用 [源码](taskbar-flyout-anchor-p1/SecondaryAnchorProbe.cs) 重建。
- **不保证上游兼容**：Layout P1 是 m417z Taskbar Styler 的实验性 fork，非上游发行版；上游升级请勿直接覆盖本 fork，先检查自定义 hook / 样式引擎改动。
- `taskbar-styler-lite` 的额外限制见其独立 README。

## 文档

- [docs/installation.md](docs/installation.md)：安装、导入配置、验证、卸载与回退
- [docs/architecture.md](docs/architecture.md)：布局公式、动态变量、主副屏识别、浮层定位与动画的实现说明
- [docs/CHANGELOG.md](docs/CHANGELOG.md)：主要迭代记录（布局 v49→v115、Flyout 0.1.4→0.2.14）
- [NOTICE.md](NOTICE.md)：第三方项目与致谢
- [taskbar-layout-p1/README.md](taskbar-layout-p1/README.md)、[taskbar-flyout-anchor-p1/README.md](taskbar-flyout-anchor-p1/README.md)、[taskbar-styler-lite/README.md](taskbar-styler-lite/README.md)

## 许可证

本仓库以 **GPL-3.0-only** 发布。`taskbar-layout-p1` 包含并修改了 [m417z Taskbar Styler](https://github.com/ramensoftware/windhawk-mods)（GPL-3.0）的源码；上游版权与作者署名见 [NOTICE.md](NOTICE.md) 与源文件头部。
