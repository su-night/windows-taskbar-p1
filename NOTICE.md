# NOTICE / 第三方致谢

本仓库的原始代码与文档以 GPL-3.0-only 发布。以下项目为重要的上游来源或技术参考：

## Windows 11 Taskbar Styler

- 作者：m417z（ramensoftware）
- 仓库：<https://github.com/ramensoftware/windhawk-mods>
- 许可：GPL-3.0
- 用途：`taskbar-layout-p1/taskbar-layout-p1.wh.cpp` 是基于其 Windows 11 Taskbar Styler 的 fork。保留了上游 XAML 诊断注入、选择器/样式规则、主题数据、视觉状态与恢复逻辑，并在其上新增 P1 动态捕获、`p1Motion`、浮层锚点导出和定制布局。原始版权归 m417z 与上游贡献者所有。

## Windows 11 Taskbar Styling Guide

- 仓库：<https://github.com/ramensoftware/windows-11-taskbar-styling-guide>
- 用途：Taskbar Styler 的选择器写法、玻璃背景、分隔线、显示桌面线、hover 状态等主题技巧参考（GPL-3.0 生态）。

## Taskbar Styler Lite 的参考

`taskbar-styler-lite/` 是从零实现的独立简化版 Taskbar Styler，其 README / docs 中列出的技术参考包括：

- [m417z/windows-11-taskbar-styler](https://github.com/ramensoftware/windhawk-mods)：注入链、Style/Setter 解析、恢复逻辑
- [TranslucentTB/TranslucentTB](https://github.com/TranslucentTB/TranslucentTB)：XAML 诊断消费者实现思路
- [ramensoftware/windhawk-mods](https://github.com/ramensoftware/windhawk-mods)：Windhawk MOD 结构与 hook 用法

## Windhawk

- <https://github.com/ramensoftware/windhawk> / <https://windhawk.net/>
- Windhawk CLI、MOD 运行时与注入框架；本仓库不自带 Windhawk 本体或编译器。

## 其它

- 微软 Windows 11 的任务栏 XAML 类型名称、控件结构与行为属于 Microsoft；本项目仅为兼容性研究与个人定制，与 Microsoft / m417z / Windhawk 官方无隶属关系。
- `taskbar-layout-p1` 的布局常量与视觉调校由本项目完成；上游作者未审阅、未背书本 fork。
