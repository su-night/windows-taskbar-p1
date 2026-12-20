// ==WindhawkMod==
// @id              taskbar-styler-lite
// @name            Taskbar Styler Lite
// @description     Customize the Windows 11 taskbar with cascading style rules and built-in themes
// @version         1.0.0
// @author          DSH
// @include         explorer.exe
// @architecture    x86-64
// @compilerOptions -static -lcomctl32 -lgdi32 -lole32 -loleaut32 -lruntimeobject -lshlwapi
// ==/WindhawkMod==

// ==WindhawkModReadme==
/*
# Taskbar Styler Lite（任务栏样式 Lite）

用类似 CSS 的「目标选择器 + 属性样式」规则美化 Windows 11 任务栏。
本 mod 是 [Windows 11 Taskbar
Styler](https://github.com/ramensoftware/windhawk-mods/tree/main/mods) 的简化实现，
用于学习 XAML 诊断（XAML Diagnostics）注入与 VisualTree 样式改写。

## 功能

- 内置主题：macOS 27 Dock、半透明、Dock 风格、Windows XP、简洁；
- 自定义样式：任意选中任务栏里的 XAML 元素，修改宽度、高度、颜色、边距、圆角、可见性等属性；
- 样式常量：定义一次，多处引用；
- 资源变量：覆盖任务栏 XAML 资源，例如 MediumTaskbarButtonExtent；
- 设置变更立即生效，禁用 mod 时自动恢复原始样式。

## 选择器语法

- 类名：Taskbar.TaskListButton 或 Windows.UI.Xaml.Shapes.Rectangle
- 名字：Taskbar.TaskListButton#TaskListButton
- 子元素序号：Class#Name[2]（从 1 开始）
- 属性条件：Class[自动化属性=值]，例如
  Taskbar.ExperienceToggleButton[AutomationProperties.AutomationId=StartButton]
- 父级链：Parent > Child，例如 Taskbar.TaskbarBackground > Grid > Rectangle#BackgroundFill
- 任意中间父级：A > * > B
- 根元素：:root > Class#Name
- 多个目标用英文逗号分隔
- 以 // 开头的目标或样式会被忽略（便于临时停用）

## 样式语法

- 属性=值，例如 Height=5、Fill=#80FF0000
- 属性:=XAML，例如
  Fill:=<LinearGradientBrush StartPoint="0.5,0" EndPoint="0.5,1"><GradientStop Offset="0" Color="DodgerBlue"/><GradientStop Offset="1" Color="Yellow"/></LinearGradientBrush>
- 属性:=  空值表示清除本地值
- 用 $名称 引用样式常量，例如 Fill=$primary
- 视觉状态样式（实验特性）：支持 target 里写 @视觉状态组、样式里写 Property@状态=值；
  内置主题暂未使用。{{}} 动态变量暂不支持。

## 示例

目标：Taskbar.TaskListButton
样式：CornerRadius=0

目标：Taskbar.TaskbarBackground#BackgroundControl > Grid > Windows.UI.Xaml.Shapes.Rectangle#BackgroundFill
样式：Fill=#00000000

## 致谢

XAML 诊断 plumbing 改写自 m417z 的 Windows 11 Taskbar Styler 与 TranslucentTB 的
ExplorerTAP（均为 GPL-3.0），本 mod 同样以 GPL-3.0 发布。
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- theme: ""
  $name: 主题
  $description: >-
    内置主题预设。选择后自动应用该主题的样式，可再用下面的自定义样式覆盖。
  $options:
  - "": 无
  - translucent: 半透明（玻璃）
  - dock: Dock 风格
  - macos-dock: macOS 27 Dock
  - winxp: Windows XP
  - clean: 简洁
- styleConstants: [""]
  $name: 样式常量
  $description: >-
    每条格式为 名称=值，在样式中用 $名称 引用，例如 primary=#FF0078D4。
- controlStyles:
  - - target: ""
      $name: 目标控件
    - styles: [""]
      $name: 样式
  $name: 自定义控件样式
  $description: >-
    按目标选择器匹配任务栏中的 XAML 元素，对其应用样式。
- themeResourceVariables: [""]
  $name: 资源变量
  $description: >-
    覆盖或新增任务栏 XAML 资源，格式 名称=值，例如 MediumTaskbarButtonExtent=48。
    暂不支持 Key@Dark/Key@Light 形式。
*/
// ==/WindhawkModSettings==