# Taskbar Styler Lite（任务栏样式 Lite）

一个用 Windhawk 实现的 Windows 11 任务栏美化 mod：用类似 CSS 的「目标选择器 + 属性样式」
规则，实时修改任务栏 XAML 元素（颜色、尺寸、边距、圆角、可见性等）。

本项目同时是一份**从零写一个「Taskbar Styler 类」mod 的完整教学工程**：
从原版 mod 的逆向分析、XAML 诊断注入原理，到选择器/样式引擎、主题数据、构建与真机验证流程。

## 功能

- 内置 5 个主题：**macOS 27 Dock（macos-dock）**、半透明（translucent）、Dock 风格（dock）、Windows XP（winxp）、简洁（clean）
- 任意自定义样式：选择器匹配任务栏 XAML 元素，改任意可写属性
- 样式常量、资源变量覆盖、设置变更热重载
- 禁用 mod 时自动恢复被修改的元素属性

## 快速开始

前置：已安装 [Windhawk](https://windhawk.net/) 2.0+，并安装 Windhawk 的「开发工具」（compiler）。

    # 1. 构建（校验主题 + 生成 themes.inc + 拼接成单个 .wh.cpp）
    pwsh scripts/build.ps1

    # 2. 编译并安装为「禁用」状态（windhawk-cli 会调用本地编译器）
    pwsh scripts/install.ps1

    # 3. 禁用原版 Taskbar Styler（XAML 诊断消费者只能有一个）
    & 'C:\Program Files\Windhawk\windhawk-cli.exe' mod disable windows-11-taskbar-styler

    # 4. 启用本 mod 并切换主题
    & 'C:\Program Files\Windhawk\windhawk-cli.exe' mod enable taskbar-styler-lite
    pwsh scripts/set-theme.ps1 -Theme translucent

    # 5. 截图验证，然后按需禁用/恢复
    pwsh scripts/screenshot.ps1 -FileName translucent.png
    & 'C:\Program Files\Windhawk\windhawk-cli.exe' mod disable taskbar-styler-lite
    & 'C:\Program Files\Windhawk\windhawk-cli.exe' mod enable windows-11-taskbar-styler

也可以不用脚本：把 dist/taskbar-styler-lite.wh.cpp 直接拖进 Windhawk 的「新建模组」编辑器编译安装。

## 实测状态（2026-11-12 验证）

在 Windows 11 26H2（build 26300.9818）+ Windhawk 2.0-alpha.3 上已完成真机验证：

- 编译、加载、XAML 诊断注入链全部通过（Wh_Log 可看到 visual tree watcher 已建立）
- 四个内置主题均实测生效：Dock 悬浮圆角、WinXP 蓝渐变+绿开始按钮、简洁（隐藏搜索框）、半透明玻璃
- 设置热重载（连续切换主题）稳定，explorer 进程不重启
- 禁用后任务栏恢复默认；恢复原版 Taskbar Styler 后其 DLL 正常加载

截图见 [screenshots/](screenshots/)，完整记录见 [docs/04-真机验证记录.md](docs/04-真机验证记录.md)。

## macOS 27 Dock 主题

    pwsh scripts/set-theme.ps1 -Theme macos-dock

效果：底部居中半透明玻璃胶囊、32px 图标、运行小圆点、隐藏搜索框/任务视图/系统托盘。
设计说明与限制（无 hover 放大、无真模糊、托盘隐藏等）见 [docs/05-macOS风格Dock主题设计.md](docs/05-macOS风格Dock主题设计.md)。
截图：[screenshots/06-macos-dock-taskbar.png](screenshots/06-macos-dock-taskbar.png)。

## 选择器语法

- 类名：Taskbar.TaskListButton，或 Windows.UI.Xaml.Shapes.Rectangle
- 名字：Taskbar.TaskListButton#TaskListButton
- 子元素序号：Class#Name[2]（从 1 开始）
- 属性条件：Class[AutomationProperties.AutomationId=StartButton]
- 父级链：Taskbar.TaskbarBackground > Grid > Rectangle#BackgroundFill
- 任意中间父级：A > * > B；根元素：:root > Class#Name
- 多个目标用英文逗号分隔；// 开头的目标/样式表示临时停用

## 样式语法

- 属性 = 值：Height=5、Fill=#80FF0000、Visibility=Collapsed
- 属性 := XAML：Fill:=<LinearGradientBrush .../>
- 属性 :=（空值）：清除本地值
- 用 $常量 引用 styleConstants 里定义的样式常量

示例（隐藏开始按钮）：

    - target: ""
    - 具体写法见下方自定义样式示例

示例（任务栏按钮去圆角）：

    目标：Taskbar.TaskListButton
    样式：CornerRadius=0

示例（任务栏背景全透明 + 圆角）：

    目标：Taskbar.TaskbarBackground#BackgroundControl > Grid > Windows.UI.Xaml.Shapes.Rectangle#BackgroundFill
    样式：Fill=#00000000

## 目录结构

    src/            模块化源码片段（由 build.ps1 拼接成单文件 .wh.cpp）
    themes/         主题 JSON 数据源
    scripts/        构建、安装、切主题、截图脚本
    docs/           01 原版 mod 分析、02 设计与实现、03 开发与测试指南
    dist/           构建产物（可直接安装的 .wh.cpp）
    screenshots/    验证截图

## 文档

- [docs/01-原Mod分析.md](docs/01-原Mod分析.md)：原版 Windows 11 Taskbar Styler 的完整技术分析（20k 行源码，注入链/样式系统/代码地图）
- [docs/02-设计与实现.md](docs/02-设计与实现.md)：本项目的架构、关键实现、取舍与路线图
- [docs/03-开发与测试指南.md](docs/03-开发与测试指南.md)：环境准备、构建/安装/调试、主题开发、FAQ
- [docs/05-macOS风格Dock主题设计.md](docs/05-macOS风格Dock主题设计.md)：macOS 27 Dock 主题的设计、实现、调参与限制
- [docs/00-项目契约.md](docs/00-项目契约.md)：模块接口与团队开发约定

## 已知限制

- 与原版 Taskbar Styler / TranslucentTB 不能同时启用（XAML 诊断消费者唯一）
- 视觉状态样式为实验特性（引擎支持解析/订阅，内置主题未使用）；{{}} 动态变量、WindhawkBlur 模糊、click-through 暂不支持
- macOS 27 Dock 主题默认隐藏系统托盘/时钟，且没有 hover 放大、真模糊、右侧分区（详见 docs/05）
- 未实现诊断句柄释放，长时间运行可能有内存缓慢增长；不用时建议禁用
- 在启用状态下重装/更新版本、或快速连续切换主题时，偶发 explorer 崩溃；重装前建议先禁用，
  崩溃后重启 explorer 即可恢复
- 仅在 Windows 11 26H2 build 26300 + Windhawk 2.0-alpha.3 验证

## 许可证与致谢

GPL-3.0。XAML 诊断 plumbing 改写自以下 GPL-3.0 项目：

- [m417z/windows-11-taskbar-styler](https://github.com/ramensoftware/windhawk-mods)：注入链、Style/Setter 解析、恢复逻辑
- [TranslucentTB/ExplorerTAP](https://github.com/TranslucentTB/TranslucentTB)：XAML 诊断消费者实现思路
- [ramensoftware/windhawk-mods](https://github.com/ramensoftware/windhawk-mods)：Windhawk mod 结构与钩子用法