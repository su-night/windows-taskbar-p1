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

// ===========================================================================
// 片段 2/10：src/bootstrap.inc
// ===========================================================================
// ---------------------------------------------------------------------------
// bootstrap.inc - 公共头文件、类型、工具函数、全局设置
// 该片段由 build.ps1 拼接在 meta.wh.cpp 之后，是全项目唯一的 #include 区。
// ---------------------------------------------------------------------------
#include <windows.h>
#include <commctrl.h>
#include <initguid.h>
#include <d2d1_1.h>
#include <d2d1effects.h>
#include <xamlom.h>

#include <algorithm>
#include <random>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <charconv>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#undef GetCurrentTime

#include <windhawk_utils.h>

#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Markup.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.Shapes.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.System.Power.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.Graphics.Effects.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Windows.Foundation.Numerics.h>

using namespace winrt::Windows::UI::Xaml;

namespace wf = winrt::Windows::Foundation;
namespace wux = winrt::Windows::UI::Xaml;
namespace wuc = winrt::Windows::UI::Composition;
namespace wge = winrt::Windows::Graphics::Effects;
namespace wuxh = winrt::Windows::UI::Xaml::Hosting;
// 注意：mingw 的 inspectable.h 在全局命名空间里也有 IInspectable（COM 接口），
// 不能把 winrt 的 IInspectable 用 using 引入全局，否则二义性。
using WinRtInspectable = winrt::Windows::Foundation::IInspectable;

// 主题数据结构：一组「目标选择器 -> 样式列表」，以及样式常量 / 资源变量。
struct ThemeTargetStyles {
    PCWSTR target;
    std::vector<PCWSTR> styles;
};

struct Theme {
    std::vector<ThemeTargetStyles> targetStyles;
    std::vector<PCWSTR> styleConstants;
    std::vector<PCWSTR> resourceVariables;
};

// mod 设置（从 Windhawk 设置读取，保留原始字符串，由样式引擎解析）
struct Settings {
    std::wstring theme;
    // 每条格式：名称=值
    std::vector<std::wstring> styleConstants;
    // 每条：目标选择器 + 样式列表
    std::vector<std::pair<std::wstring, std::vector<std::wstring>>> controlStyles;
    // 每条格式：Key=Value 或 Key:=XAML
    std::vector<std::wstring> resourceVariables;
};

inline Settings g_settings;

// ---- 日志 -----------------------------------------------------------------
#define STYLE_LOG(...) Wh_Log(__VA_ARGS__)

// ---- 字符串工具 -------------------------------------------------------------
inline std::wstring_view TrimStringView(std::wstring_view s) {
    while (!s.empty() && iswspace(s.front())) {
        s.remove_prefix(1);
    }
    while (!s.empty() && iswspace(s.back())) {
        s.remove_suffix(1);
    }
    return s;
}

inline std::wstring TrimString(std::wstring_view s) {
    return std::wstring(TrimStringView(s));
}

// winrt::hstring -> std::wstring
inline std::wstring ToWString(winrt::hstring const& str) {
    return std::wstring(str.c_str(), str.size());
}

// 转义为 XAML 属性值
inline std::wstring EscapeXmlAttribute(std::wstring_view str) {
    std::wstring result;
    result.reserve(str.size());
    for (wchar_t c : str) {
        switch (c) {
            case L'&': result += L"&amp;"; break;
            case L'<': result += L"&lt;"; break;
            case L'>': result += L"&gt;"; break;
            case L'"': result += L"&quot;"; break;
            case L'\'': result += L"&apos;"; break;
            default: result += c; break;
        }
    }
    return result;
}

// 判断是否以某前缀开头
inline bool StartsWith(std::wstring_view s, std::wstring_view prefix) {
    return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

// 把字符串按分隔符拆分（不处理嵌套），并 trim、丢弃空项
inline std::vector<std::wstring> SplitString(std::wstring_view str, wchar_t separator) {
    std::vector<std::wstring> result;
    size_t start = 0;
    while (start <= str.size()) {
        size_t pos = str.find(separator, start);
        std::wstring_view part = (pos == std::wstring_view::npos)
                                    ? str.substr(start)
                                    : str.substr(start, pos - start);
        std::wstring trimmed = TrimString(part);
        if (!trimmed.empty()) {
            result.push_back(std::move(trimmed));
        }
        if (pos == std::wstring_view::npos) {
            break;
        }
        start = pos + 1;
    }
    return result;
}

// 按顶层逗号拆分（忽略 [] 内的逗号；选择器 target 列表用）
inline std::vector<std::wstring> SplitTopLevelCommas(std::wstring_view str) {
    std::vector<std::wstring> result;
    std::wstring current;
    int bracketDepth = 0;
    for (wchar_t c : str) {
        if (c == L'[') {
            ++bracketDepth;
        } else if (c == L']') {
            if (bracketDepth > 0) {
                --bracketDepth;
            }
        }
        if (c == L',' && bracketDepth == 0) {
            std::wstring trimmed = TrimString(current);
            if (!trimmed.empty()) {
                result.push_back(std::move(trimmed));
            }
            current.clear();
            continue;
        }
        current += c;
    }
    std::wstring trimmed = TrimString(current);
    if (!trimmed.empty()) {
        result.push_back(std::move(trimmed));
    }
    return result;
}

// ---- Wh_GetStringSetting 的 RAII 包装 --------------------------------------
template <auto fn>
struct deleter_from_fn {
    template <typename T>
    constexpr void operator()(T* arg) const {
        fn(arg);
    }
};
using string_setting_unique_ptr =
    std::unique_ptr<const WCHAR[], deleter_from_fn<Wh_FreeStringSetting>>;

// ---- 内置主题查找（themes.inc 生成）-----------------------------------------
struct BuiltinTheme {
    PCWSTR id;
    const Theme* theme;
};

// 由 themes.inc 实现
const Theme* GetBuiltinTheme(std::wstring_view id);

// ===========================================================================
// 片段 3/10：src/selector.h
// ===========================================================================
// ---------------------------------------------------------------------------
// selector.h - 选择器与样式解析模块（接口）
// 实现：src/selector.inc（builder 负责）
// 该片段由 build.ps1 拼接在 bootstrap.inc 之后、themes.inc 之前。
// ---------------------------------------------------------------------------
namespace Selector {

// 选择器中的一段：类名 + 可选名字 + 可选序号 + 可选属性条件
struct Part {
    std::wstring type;  // 类名，如 Taskbar.TaskListButton；空表示不限制类型
    std::wstring name;  // # 后面的 x:Name；空表示不限制
    int oneBasedIndex = 0;  // [n] 子元素序号（1 起）；0 表示不限制
    std::vector<std::pair<std::wstring, std::wstring>> properties;  // [Prop=Value]
};

// 父级链中的特殊段
enum class PartKind {
    Element,   // 普通元素
    Wildcard,  // '*'：匹配任意多个中间祖先
    Root,      // ':root'：断言下一个元素的父级为空
};

struct TargetPart {
    PartKind kind = PartKind::Element;
    Part element;  // kind == Element 时有效
};

// 一个完整目标：parts 从最外层祖先到目标元素；parts.back() 是目标元素
struct Target {
    std::vector<TargetPart> parts;
};

// 一条样式：属性名 + 值（普通值或 XAML 值）
struct StyleRule {
    std::wstring propertyName;
    std::wstring value;
    bool isXamlValue = false;  // 是否 := 形式
    bool clearValue = false;   // := 空值 => 清除本地值
    bool visualState = false;  // 含 @视觉状态，v1 不支持（上层忽略并记录日志）
};

// 解析后的样式值：DependencyProperty + 已解析的 XAML 值
struct ResolvedValue {
    DependencyProperty property{nullptr};
    WinRtInspectable value{nullptr};
    bool clear = false;
};

// 解析 target 字符串（允许逗号分隔多个目标），结果追加到 outTargets。
// 格式错误的目标会被跳过并返回 false（只要至少成功一个就返回 true）。
bool ParseTargets(std::wstring_view targetStr, std::vector<Target>& outTargets);

// 解析一条样式 "Prop=Value" / "Prop:=Value" / "Prop:=<XAML>"。
// 空样式返回 false；以 // 开头的样式返回 false（由上层忽略）。
bool ParseStyle(std::wstring_view styleStr, StyleRule& outRule);

// 判断元素是否匹配单个目标选择器。
bool MatchTarget(FrameworkElement const& element, Target const& target);

// 解析属性名与值：typeName 为元素运行时类名（winrt::get_class_name）。
// 失败返回 false。
bool ResolveStyleValue(std::wstring_view typeName,
                       std::wstring_view propertyName,
                       std::wstring_view value,
                       bool isXamlValue,
                       bool clearValue,
                       ResolvedValue& out);

// 解析任意 XAML 值（不绑定具体类型），用于资源变量：
// 内部用 FrameworkElement.Tag 的 <Setter> 技巧。
bool ParseXamlValue(std::wstring_view value, bool isXamlValue, WinRtInspectable& out);

}  // namespace Selector

// ===========================================================================
// 片段 4/10：src/xaml-diag.h
// ===========================================================================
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

// ===========================================================================
// 片段 5/10：src/themes.inc
// ===========================================================================
// ---------------------------------------------------------------------------
// themes.inc - 内置主题数据（由 scripts/build.ps1 从 themes/*.json 自动生成，请勿手动修改）
// 主题顺序：translucent, dock, macos-dock, winxp, clean
// 数据结构 Theme / ThemeTargetStyles / BuiltinTheme 见 src/bootstrap.inc。
// 新增/修改主题请编辑 themes/*.json，然后重新运行 pwsh scripts/build.ps1。
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// 主题：半透明（translucent）
// ---------------------------------------------------------------------------
const Theme g_theme_translucent = {
    {
        ThemeTargetStyles{
            L"Taskbar.TaskbarFrame > Grid#RootGrid > Taskbar.TaskbarBackground > Grid > Rectangle#BackgroundFill",
            {
                L"Fill=$taskbarFill",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.TaskbarBackground#HoverFlyoutBackgroundControl > Grid > Rectangle#BackgroundFill",
            {
                L"Fill=$hoverFill",
            },
        },
        ThemeTargetStyles{
            L"Rectangle#BackgroundStroke",
            {
                L"Visibility=Collapsed",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.TaskbarFrame > Grid#RootGrid",
            {
                L"Background=Transparent",
            },
        },
    },
    {  // 样式常量
        L"taskbarFill=#33000000",
        L"hoverFill=#66000000",
    },
    {},  // 没有资源变量
};

// ---------------------------------------------------------------------------
// 主题：Dock 风格（dock）
// ---------------------------------------------------------------------------
const Theme g_theme_dock = {
    {
        ThemeTargetStyles{
            L"Taskbar.TaskbarFrame",
            {
                L"HorizontalAlignment=Center",
                L"Margin=250,0,250,0",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.TaskbarFrame > Grid#RootGrid",
            {
                L"Background=$dockBackground",
                L"Padding=6,0,6,0",
                L"CornerRadius=8,8,0,0",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.TaskbarFrame > Grid#RootGrid > Taskbar.TaskbarBackground > Grid > Rectangle#BackgroundFill",
            {
                L"Visibility=Collapsed",
            },
        },
        ThemeTargetStyles{
            L"Rectangle#BackgroundStroke",
            {
                L"Visibility=Collapsed",
            },
        },
        ThemeTargetStyles{
            L"StackPanel#SystemTrayFrameGrid, Grid#SystemTrayFrameGrid",
            {
                L"Background=$trayBackground",
                L"Margin=-4,-8,-4,-8",
                L"CornerRadius=10",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.AugmentedEntryPointButton#AugmentedEntryPointButton > Taskbar.TaskListButtonPanel#ExperienceToggleButtonRootPanel",
            {
                L"Margin=0",
            },
        },
        ThemeTargetStyles{
            L"SystemTray.Stack#ShowDesktopStack",
            {
                L"Margin=0,-4,-12,-4",
            },
        },
    },
    {  // 样式常量
        L"dockBackground=#CC1E1E1E",
        L"trayBackground=#CC1E1E1E",
    },
    {},  // 没有资源变量
};

// ---------------------------------------------------------------------------
// 主题：macOS 27 Dock（macos-dock）
// ---------------------------------------------------------------------------
const Theme g_theme_macos_dock = {
    {
        ThemeTargetStyles{
            L"Taskbar.TaskbarFrame",
            {
                L"HorizontalAlignment=Center",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.TaskbarFrame > Grid#RootGrid > Taskbar.TaskbarBackground",
            {
                L"Margin=-22,0,-22,0",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.TaskbarFrame > Grid#RootGrid > Taskbar.TaskbarBackground > Grid > Rectangle#BackgroundFill",
            {
                L"Fill:=<WindhawkBlur BlurAmount=\"18\" TintColor=\"#33101018\" TintOpacity=\"0.35\" TintLuminosityOpacity=\"0.5\" FallbackColor=\"#B31A1A22\" />",
                L"RadiusX=20",
                L"RadiusY=20",
                L"Margin=0,2,0,2",
                L"Stroke:=<SolidColorBrush Color=\"#33FFFFFF\" />",
                L"StrokeThickness=1",
            },
        },
        ThemeTargetStyles{
            L"Rectangle#BackgroundStroke",
            {
                L"Visibility=Collapsed",
            },
        },
        ThemeTargetStyles{
            L"Grid#IconPanel > Windows.UI.Xaml.Controls.Image#Icon, Taskbar.TaskListLabeledButtonPanel#IconPanel > Windows.UI.Xaml.Controls.Image#Icon",
            {
                L"Width=30",
                L"Height=30",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.ExperienceToggleButton#LaunchListButton > Taskbar.TaskListButtonPanel > Grid > Microsoft.UI.Xaml.Controls.AnimatedVisualPlayer#Icon, Taskbar.ExperienceToggleButton#LaunchListButton > Taskbar.TaskListButtonPanel > Microsoft.UI.Xaml.Controls.AnimatedVisualPlayer#Icon",
            {
                L"Width=30",
                L"Height=30",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.TaskListButtonPanel > Border#BackgroundElement, Taskbar.TaskListButtonPanel > Grid > Border#BackgroundElement",
            {
                L"Background=$tileFill",
                L"BorderBrush=$tileBorder",
                L"BorderThickness=1",
                L"CornerRadius=12",
                L"Margin=2",
                L"Width=38",
                L"Height=38",
            },
        },
        ThemeTargetStyles{
            L"Rectangle#RunningIndicator",
            {
                L"Height=4",
                L"Width=4",
                L"RadiusX=2",
                L"RadiusY=2",
                L"Fill=$dotFill",
                L"VerticalAlignment=Bottom",
                L"Margin=0,0,0,2",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.SearchBoxButton, SearchUx.SearchUI.SearchBoxButton, SearchUx.SearchUI.SearchIconButton",
            {
                L"Visibility=Collapsed",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.ExperienceToggleButton#LaunchListButton[AutomationProperties.Name=Task View]",
            {
                L"Visibility=Collapsed",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.AugmentedEntryPointButton#AugmentedEntryPointButton",
            {
                L"Visibility=Collapsed",
            },
        },
        ThemeTargetStyles{
            L"SystemTray.OmniButton#NotificationCenterButton",
            {
                L"Background=#A6202028",
                L"CornerRadius=14",
                L"Margin=0,4,8,4",
            },
        },
        ThemeTargetStyles{
            L"TextBlock#TimeInnerTextBlock, TextBlock#DateInnerTextBlock",
            {
                L"Foreground=#E6FFFFFF",
            },
        },
        ThemeTargetStyles{
            L"SystemTray.Stack#ShowDesktopStack",
            {
                L"Visibility=Collapsed",
            },
        },
    },
    {  // 样式常量
        L"tileFill=#1FFFFFFF",
        L"tileBorder=#33FFFFFF",
        L"dotFill=#F2FFFFFF",
    },
    {},  // 没有资源变量
};

// ---------------------------------------------------------------------------
// 主题：Windows XP（winxp）
// ---------------------------------------------------------------------------
const Theme g_theme_winxp = {
    {
        ThemeTargetStyles{
            L"Taskbar.TaskbarBackground#HoverFlyoutBackgroundControl > Grid > Rectangle#BackgroundFill",
            {
                L"Fill:=$xpBlue",
            },
        },
        ThemeTargetStyles{
            L"Rectangle#BackgroundStroke",
            {
                L"Fill:=$xpBlue",
                L"VerticalAlignment=Stretch",
                L"Height=Auto",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.ExperienceToggleButton#LaunchListButton[AutomationProperties.AutomationId=StartButton] > Taskbar.TaskListButtonPanel",
            {
                L"Padding=0",
                L"Width=60",
                L"CornerRadius=9",
                L"Background:=$xpGreen",
                L"BorderThickness=0,0,2,0",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.ExperienceToggleButton#LaunchListButton[AutomationProperties.AutomationId=StartButton] > Taskbar.TaskListButtonPanel > Grid > Border#BackgroundElement, Taskbar.ExperienceToggleButton#LaunchListButton[AutomationProperties.AutomationId=StartButton] > Taskbar.TaskListButtonPanel > Border#BackgroundElement",
            {
                L"Visibility=Collapsed",
            },
        },
        ThemeTargetStyles{
            L"TextBlock#TimeInnerTextBlock",
            {
                L"Foreground=White",
            },
        },
        ThemeTargetStyles{
            L"TextBlock#DateInnerTextBlock",
            {
                L"Foreground=White",
            },
        },
        ThemeTargetStyles{
            L"Grid#IconPanel > TextBlock#LabelControl, Taskbar.TaskListLabeledButtonPanel > TextBlock#LabelControl",
            {
                L"Foreground=White",
            },
        },
        ThemeTargetStyles{
            L"Rectangle#RunningIndicator",
            {
                L"Visibility=Collapsed",
            },
        },
    },
    {  // 样式常量
        L"xpBlue=<LinearGradientBrush StartPoint=\"0.5,0\" EndPoint=\"0.5,1\"><GradientStop Color=\"#3168D5\" Offset=\"0.0\"/><GradientStop Color=\"#4993E6\" Offset=\"0.08\"/><GradientStop Color=\"#245DD7\" Offset=\"0.18\"/><GradientStop Color=\"#2561DE\" Offset=\"0.9\"/><GradientStop Color=\"#1941A5\" Offset=\"1.0\"/></LinearGradientBrush>",
        L"xpGreen=<LinearGradientBrush StartPoint=\"0.5,0\" EndPoint=\"0.5,1\"><GradientStop Color=\"#2D6B2D\" Offset=\"0.0\"/><GradientStop Color=\"#7ED57E\" Offset=\"0.08\"/><GradientStop Color=\"#3DB43D\" Offset=\"0.35\"/><GradientStop Color=\"#2A752E\" Offset=\"0.85\"/><GradientStop Color=\"#144818\" Offset=\"1.0\"/></LinearGradientBrush>",
    },
    {},  // 没有资源变量
};

// ---------------------------------------------------------------------------
// 主题：简洁（clean）
// ---------------------------------------------------------------------------
const Theme g_theme_clean = {
    {
        ThemeTargetStyles{
            L"Taskbar.SearchBoxButton, SearchUx.SearchUI.SearchBoxButton, SearchUx.SearchUI.SearchIconButton",
            {
                L"Visibility=Collapsed",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.ExperienceToggleButton#LaunchListButton[AutomationProperties.Name=Task View]",
            {
                L"Visibility=Collapsed",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.AugmentedEntryPointButton#AugmentedEntryPointButton",
            {
                L"Visibility=Collapsed",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.TaskListButton#TaskListButton[AutomationProperties.Name=Copilot]",
            {
                L"Visibility=Collapsed",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.TaskbarFrame > Grid#RootGrid > Taskbar.TaskbarBackground > Grid > Rectangle#BackgroundFill",
            {
                L"Fill=$flatFill",
            },
        },
        ThemeTargetStyles{
            L"Rectangle#RunningIndicator",
            {
                L"Fill=Transparent",
            },
        },
        ThemeTargetStyles{
            L"Taskbar.TaskListButtonPanel",
            {
                L"Margin=-3,0,0,0",
            },
        },
    },
    {  // 样式常量
        L"flatFill=#F0202020",
    },
    {},  // 没有资源变量
};

// ---------------------------------------------------------------------------
// 内置主题表：id 与 meta.wh.cpp 中 theme 设置的下拉选项保持一致。
// ---------------------------------------------------------------------------
const BuiltinTheme g_builtinThemes[] = {
    {L"translucent", &g_theme_translucent},
    {L"dock", &g_theme_dock},
    {L"macos-dock", &g_theme_macos_dock},
    {L"winxp", &g_theme_winxp},
    {L"clean", &g_theme_clean},
};

// 按 id 查找内置主题；找不到时返回 nullptr。
const Theme* GetBuiltinTheme(std::wstring_view id) {
    for (const BuiltinTheme& builtinTheme : g_builtinThemes) {
        if (id == builtinTheme.id) {
            return builtinTheme.theme;
        }
    }
    return nullptr;
}

// ===========================================================================
// 片段 6/10：src/selector.inc
// ===========================================================================
// ---------------------------------------------------------------------------
// selector.inc - 选择器与样式解析模块（实现）
// 该片段由 build.ps1 拼接进单文件 .wh.cpp，位置在 bootstrap.inc / selector.h
// 之后，因此这里不要写 #include，也不要重复定义 bootstrap.inc 中的全局变量与
// 工具函数。接口声明见 src/selector.h，本文件只提供实现。
//
// 实现思路改写自 m417z/windows-11-taskbar-styler（GPL-3.0）：
//   - GetStyleFromXamlSetters / GetStyleFromXamlSettersWithFallbackType
//   - GetResolvedPropertyValues / TestElementMatcher / ElementMatcherFromString
//   - ParseXamlValue
// 原实现使用大量 XAML 诊断与动态变量特性，这里按本项目 v1 契约做精简重写。
// ---------------------------------------------------------------------------

namespace Selector {
namespace {

// ===========================================================================
// 常量
// ===========================================================================

// XamlReader::Load 无法用 "windhawkstyler:" 前缀创建某些内部类型时，会抛出
// StowedException（0x802B000A，例如 Taskbar 命名空间下的私有类型）。遇到该
// 错误码时改用基础类型重试。
constexpr HRESULT kStowedException = static_cast<HRESULT>(0x802B000A);

// 兜底类型：属性属于基类时仍可解析出 DependencyProperty。
// 写法与 winrt::name_of<FrameworkElement>() 一致。
constexpr std::wstring_view kFrameworkElementTypeName =
    L"Windows.UI.Xaml.FrameworkElement";

// 线程内解析缓存的上限，防止异常输入把缓存撑得无限大。
constexpr size_t kMaxResolutionCacheSize = 2048;

// 合成 XAML 时给 Style 使用的固定 x:Key（仅用于从资源字典里取回 Style）。
constexpr std::wstring_view kStyleDictionaryKey = L"windhawkstyler_style";

// ===========================================================================
// 基础工具
// ===========================================================================

// 取 WinRT 对象的运行时类名；失败返回空串。
std::wstring GetRuntimeClassName(winrt::Windows::Foundation::IInspectable const& value) {
    if (!value) {
        return {};
    }
    try {
        return std::wstring(winrt::get_class_name(value));
    } catch (...) {
        return {};
    }
}

// 把用户书写的类型前缀简写（taskbar: 等）转换为 WinRT 全名；其余原样返回。
std::wstring AdjustTypePrefixes(std::wstring_view type) {
    static const std::pair<std::wstring_view, std::wstring_view> kAdjustments[] = {
        {L"taskbar:", L"Taskbar."},
        {L"systemtray:", L"SystemTray."},
        {L"udk:", L"WindowsUdk.UI.Shell."},
        {L"muxc:", L"Microsoft.UI.Xaml.Controls."},
    };

    for (const auto& [prefix, replacement] : kAdjustments) {
        if (type.size() >= prefix.size() &&
            type.substr(0, prefix.size()) == prefix) {
            std::wstring result(replacement);
            result.append(type.data() + prefix.size(),
                          type.size() - prefix.size());
            return result;
        }
    }

    return std::wstring(type);
}

// 选择器里的类型名规范化（对应原 mod 的 AdjustTypeName）：
// 不带 '.'/':' 的简写默认归到 Windows.UI.Xaml.Controls（Rectangle 例外），
// 带 ':' 前缀的按前缀映射，其余原样返回。
std::wstring NormalizeTargetType(std::wstring_view type) {
    if (type.find_first_of(L".:") == std::wstring_view::npos) {
        if (type == L"Rectangle") {
            return L"Windows.UI.Xaml.Shapes.Rectangle";
        }
        std::wstring result = L"Windows.UI.Xaml.Controls.";
        result.append(type.data(), type.size());
        return result;
    }
    return AdjustTypePrefixes(type);
}

// 按顶层 '>' 拆分父级链；'[...]' 属性条件里的 '>' 不拆分。
// 兼容 "A > B > C" 与 "A>B>C" 两种写法。
std::vector<std::wstring_view> SplitTargetParts(std::wstring_view target) {
    std::vector<std::wstring_view> result;
    size_t partBegin = 0;
    int bracketDepth = 0;
    for (size_t i = 0; i < target.size(); i++) {
        const wchar_t c = target[i];
        if (c == L'[') {
            ++bracketDepth;
        } else if (c == L']') {
            if (bracketDepth > 0) {
                --bracketDepth;
            }
        } else if (c == L'>' && bracketDepth == 0) {
            result.push_back(target.substr(partBegin, i - partBegin));
            partBegin = i + 1;
        }
    }
    result.push_back(target.substr(partBegin));
    return result;
}

// 生成一条 <Setter> 的 XAML 片段。
// isAttributeValue 为 true 时值作为 Value="..." 属性（普通值），否则包在
// <Setter.Value>...</Setter.Value> 里按 XAML 解析（:= 形式）。
std::wstring BuildSetterXml(std::wstring_view propertyName,
                            bool isAttributeValue,
                            std::wstring_view value) {
    std::wstring xaml;
    xaml += L"        <Setter Property=\"";
    xaml += EscapeXmlAttribute(propertyName);
    xaml += L"\"";

    if (isAttributeValue) {
        xaml += L" Value=\"";
        if (value.empty()) {
            // 空值统一用 {x:Null} 占位：这里只关心解析出 DependencyProperty，
            // 真正“清除”由上层根据 ResolvedValue::clear 执行 ClearValue。
            xaml += L"{x:Null}";
        } else {
            xaml += EscapeXmlAttribute(value);
        }
        xaml += L"\" />\n";
    } else {
        xaml += L">\n            <Setter.Value>\n";
        xaml += value;
        xaml += L"\n            </Setter.Value>\n        </Setter>\n";
    }

    return xaml;
}

// ===========================================================================
// 合成 XAML <Style> 解析（对应原 mod 的 GetStyleFromXamlSetters）
// ===========================================================================

// 用一组 <Setter> 片段合成 ResourceDictionary + Style，并取出其中的 Style。
// type 为带命名空间的类型名（如 "Taskbar.TaskListButton"）时，按最后一个 '.'
// 拆成 xmlns:windhawkstyler="using:命名空间"；否则直接用默认 XAML 命名空间。
// 返回 false 表示样式无法取回（已记日志）；类型不可用等 XAML 解析错误仍以
// winrt::hresult_error 抛出，由调用方决定是否用兜底类型重试。
bool LoadStyleFromXamlSetters(std::wstring_view type,
                              std::wstring_view settersXml,
                              Style& outStyle) {
    if (type.empty()) {
        STYLE_LOG(L"样式类型名为空，无法合成 XAML");
        return false;
    }

    std::wstring xaml =
        LR"(<ResourceDictionary
    xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
    xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
    xmlns:d="http://schemas.microsoft.com/expression/blend/2008"
    xmlns:mc="http://schemas.openxmlformats.org/markup-compatibility/2006"
    xmlns:muxc="using:Microsoft.UI.Xaml.Controls")";

    const size_t dotPos = type.rfind(L'.');
    if (dotPos != std::wstring_view::npos) {
        const std::wstring_view typeNamespace = type.substr(0, dotPos);
        const std::wstring_view typeName = type.substr(dotPos + 1);
        if (typeName.empty()) {
            STYLE_LOG(L"样式类型名以 '.' 结尾：%.*s",
                      static_cast<int>(type.size()), type.data());
            return false;
        }

        xaml += L"\n    xmlns:windhawkstyler=\"using:";
        xaml += EscapeXmlAttribute(typeNamespace);
        xaml += L"\">\n    <Style x:Key=\"";
        xaml += EscapeXmlAttribute(kStyleDictionaryKey);
        xaml += L"\" TargetType=\"windhawkstyler:";
        xaml += EscapeXmlAttribute(typeName);
        xaml += L"\">\n";
    } else {
        xaml += L">\n    <Style x:Key=\"";
        xaml += EscapeXmlAttribute(kStyleDictionaryKey);
        xaml += L"\" TargetType=\"";
        xaml += EscapeXmlAttribute(type);
        xaml += L"\">\n";
    }

    xaml += settersXml;
    xaml += L"    </Style>\n</ResourceDictionary>";

    auto resourceDictionary =
        Markup::XamlReader::Load(winrt::hstring(xaml)).as<ResourceDictionary>();

    // 合成的 Style 带固定 x:Key，直接从资源字典按字符串键取出，避免依赖
    // ResourceDictionary 的迭代接口细节。
    auto styleInspectable = resourceDictionary.TryLookup(
        winrt::box_value(winrt::hstring(kStyleDictionaryKey)));
    if (!styleInspectable) {
        STYLE_LOG(L"解析后的资源字典里没有 Style");
        return false;
    }

    outStyle = styleInspectable.as<Style>();
    return true;
}

// 记录一次样式解析失败（含错误码、类型与失败的 Setter 片段）。
void LogStyleParseError(std::wstring_view type,
                        std::wstring_view settersXml,
                        winrt::hresult_error const& ex) {
    STYLE_LOG(L"解析样式失败 %08X: %s", ex.code(), ex.message().c_str());
    STYLE_LOG(L"  类型：%.*s", static_cast<int>(type.size()), type.data());
    STYLE_LOG(L"  Setter：%.*s", static_cast<int>(settersXml.size()),
              settersXml.data());
}

// 先按具体类型解析，遇到 0x802B000A（内部类型不可用）时用兜底类型重试一次。
bool LoadStyleWithFallbackType(std::wstring_view type,
                               std::wstring_view fallbackType,
                               std::wstring_view settersXml,
                               Style& outStyle) {
    try {
        return LoadStyleFromXamlSetters(type, settersXml, outStyle);
    } catch (winrt::hresult_error const& ex) {
        if (ex.code() != kStowedException || fallbackType.empty() ||
            fallbackType == type) {
            LogStyleParseError(type, settersXml, ex);
            return false;
        }

        STYLE_LOG(L"类型 '%.*s' 解析失败（%08X），改用兜底类型 '%.*s' 重试",
                  static_cast<int>(type.size()), type.data(), ex.code(),
                  static_cast<int>(fallbackType.size()), fallbackType.data());
        try {
            return LoadStyleFromXamlSetters(fallbackType, settersXml, outStyle);
        } catch (winrt::hresult_error const& fallbackEx) {
            LogStyleParseError(fallbackType, settersXml, fallbackEx);
            return false;
        } catch (std::exception const& fallbackEx) {
            STYLE_LOG(L"解析样式失败：%S", fallbackEx.what());
            return false;
        }
    } catch (std::exception const& ex) {
        STYLE_LOG(L"解析样式失败：%S", ex.what());
        return false;
    } catch (...) {
        STYLE_LOG(L"解析样式失败：未知异常");
        return false;
    }
}

// ===========================================================================
// 属性值拆箱与比较
// ===========================================================================

// 拆箱后的基础属性值。这里不用 std::variant 是因为 bootstrap.inc 没有包含
// <variant>，同时自定义结构更容易做“同类型才相等”的比较。
struct UnboxedPropertyValue {
    enum class Kind {
        String,
        Boolean,
        Char16,
        UInt8,
        Int16,
        UInt16,
        Int32,
        UInt32,
        Int64,
        UInt64,
        Single,
        Double,
    };

    Kind kind = Kind::String;
    std::wstring stringValue;
    int64_t integerValue = 0;   // 布尔/字符/整数统一存这里
    double floatingValue = 0.0; // Single/Double 存这里

    bool operator==(UnboxedPropertyValue const& other) const {
        if (kind != other.kind) {
            return false;
        }
        switch (kind) {
            case Kind::String:
                return stringValue == other.stringValue;
            case Kind::Boolean:
            case Kind::Char16:
            case Kind::UInt8:
            case Kind::Int16:
            case Kind::UInt16:
            case Kind::Int32:
            case Kind::UInt32:
            case Kind::Int64:
            case Kind::UInt64:
                return integerValue == other.integerValue;
            case Kind::Single:
                return static_cast<float>(floatingValue) ==
                       static_cast<float>(other.floatingValue);
            case Kind::Double:
                return floatingValue == other.floatingValue;
        }
        return false;
    }

    bool operator!=(UnboxedPropertyValue const& other) const {
        return !(*this == other);
    }
};

// 把装箱值拆成基础类型（对应原 mod 的 TryUnboxPropertyValue）。
// 非基础类型（画刷、Thickness 等不透明对象）返回 std::nullopt。
std::optional<UnboxedPropertyValue> TryUnboxPropertyValue(
    winrt::Windows::Foundation::IInspectable const& value) {
    using winrt::Windows::Foundation::IPropertyValue;
    using winrt::Windows::Foundation::PropertyType;

    if (!value) {
        return std::nullopt;
    }

    auto propertyValue = value.try_as<IPropertyValue>();
    if (!propertyValue) {
        return std::nullopt;
    }

    UnboxedPropertyValue result;
    switch (propertyValue.Type()) {
        case PropertyType::String:
            result.kind = UnboxedPropertyValue::Kind::String;
            result.stringValue = std::wstring(propertyValue.GetString());
            return result;
        case PropertyType::Boolean:
            result.kind = UnboxedPropertyValue::Kind::Boolean;
            result.integerValue = propertyValue.GetBoolean() ? 1 : 0;
            return result;
        case PropertyType::Char16:
            result.kind = UnboxedPropertyValue::Kind::Char16;
            result.integerValue =
                static_cast<int64_t>(propertyValue.GetChar16());
            return result;
        case PropertyType::UInt8:
            result.kind = UnboxedPropertyValue::Kind::UInt8;
            result.integerValue =
                static_cast<int64_t>(propertyValue.GetUInt8());
            return result;
        case PropertyType::Int16:
            result.kind = UnboxedPropertyValue::Kind::Int16;
            result.integerValue =
                static_cast<int64_t>(propertyValue.GetInt16());
            return result;
        case PropertyType::UInt16:
            result.kind = UnboxedPropertyValue::Kind::UInt16;
            result.integerValue =
                static_cast<int64_t>(propertyValue.GetUInt16());
            return result;
        case PropertyType::Int32:
            result.kind = UnboxedPropertyValue::Kind::Int32;
            result.integerValue =
                static_cast<int64_t>(propertyValue.GetInt32());
            return result;
        case PropertyType::UInt32:
            result.kind = UnboxedPropertyValue::Kind::UInt32;
            result.integerValue =
                static_cast<int64_t>(propertyValue.GetUInt32());
            return result;
        case PropertyType::Int64:
            result.kind = UnboxedPropertyValue::Kind::Int64;
            result.integerValue = propertyValue.GetInt64();
            return result;
        case PropertyType::UInt64:
            result.kind = UnboxedPropertyValue::Kind::UInt64;
            result.integerValue =
                static_cast<int64_t>(propertyValue.GetUInt64());
            return result;
        case PropertyType::Single:
            result.kind = UnboxedPropertyValue::Kind::Single;
            result.floatingValue =
                static_cast<double>(propertyValue.GetSingle());
            return result;
        case PropertyType::Double:
            result.kind = UnboxedPropertyValue::Kind::Double;
            result.floatingValue = propertyValue.GetDouble();
            return result;
        case PropertyType::OtherType: {
            // 枚举通常落在 OtherType，按 int32 拆箱比较。
            if (auto intValue = value.try_as<int32_t>()) {
                result.kind = UnboxedPropertyValue::Kind::Int32;
                result.integerValue = *intValue;
                return result;
            }
            return std::nullopt;
        }
        default:
            return std::nullopt;
    }
}

// 调试输出用的文本形式。
std::wstring FormatUnboxedPropertyValue(UnboxedPropertyValue const& value) {
    switch (value.kind) {
        case UnboxedPropertyValue::Kind::String:
            return value.stringValue;
        case UnboxedPropertyValue::Kind::Boolean:
            return value.integerValue ? L"True" : L"False";
        case UnboxedPropertyValue::Kind::Char16:
            return std::wstring(1, static_cast<wchar_t>(value.integerValue));
        case UnboxedPropertyValue::Kind::Single:
        case UnboxedPropertyValue::Kind::Double:
            return std::to_wstring(value.floatingValue);
        default:
            return std::to_wstring(value.integerValue);
    }
}

// ===========================================================================
// 读取元素本地属性值
// ===========================================================================

// 读取依赖属性的本地值；ReadLocalValue 返回 BindingExpression 时改用动画基值
// 作为比较依据（对应原 mod 的 ReadLocalValueWithWorkaround）。
// 读取失败返回 nullptr。
winrt::Windows::Foundation::IInspectable ReadLocalValueForCompare(
    DependencyObject const& elementDo,
    DependencyProperty const& property) {
    winrt::Windows::Foundation::IInspectable value = nullptr;
    try {
        value = elementDo.ReadLocalValue(property);
    } catch (winrt::hresult_error const& ex) {
        STYLE_LOG(L"读取本地属性值失败 %08X: %s", ex.code(),
                  ex.message().c_str());
        return nullptr;
    }

    if (value) {
        const std::wstring className = GetRuntimeClassName(value);
        if (className == L"Windows.UI.Xaml.Data.BindingExpressionBase" ||
            className == L"Windows.UI.Xaml.Data.BindingExpression") {
            // 绑定表达式无法直接取用，改用动画基值。
            try {
                value = elementDo.GetAnimationBaseValue(property);
            } catch (winrt::hresult_error const& ex) {
                STYLE_LOG(L"读取动画基值失败 %08X: %s", ex.code(),
                          ex.message().c_str());
                return nullptr;
            }
        }
    }

    return value;
}

// ===========================================================================
// 属性条件解析与缓存
// ===========================================================================

struct PropertyConditionResolution {
    DependencyProperty property{nullptr};
    winrt::Windows::Foundation::IInspectable expected{nullptr};
    bool ok = false;
};

// 线程内缓存：(目标类型, 兜底类型, 属性, 期望值) -> 解析结果。
// 同一个属性条件会被大量元素反复匹配，缓存可以避免重复走 XAML 解析。
// 故意不析构：线程退出时 XAML/WinRT 可能已经进入反初始化阶段。
std::unordered_map<std::wstring, PropertyConditionResolution>&
PropertyConditionCache() {
    static thread_local auto* cache =
        new std::unordered_map<std::wstring, PropertyConditionResolution>();
    return *cache;
}

// 拼接缓存键（'\x1f' 为分隔符，配置内容不会包含该控制字符）。
std::wstring MakeResolutionCacheKey(std::wstring_view type,
                                    std::wstring_view fallbackType,
                                    std::wstring_view propertyName,
                                    std::wstring_view value,
                                    wchar_t flags) {
    std::wstring key;
    key.reserve(type.size() + fallbackType.size() + propertyName.size() +
                value.size() + 8);
    key.append(type.data(), type.size());
    key.push_back(L'\x1f');
    key.append(fallbackType.data(), fallbackType.size());
    key.push_back(L'\x1f');
    key.append(propertyName.data(), propertyName.size());
    key.push_back(L'\x1f');
    key.push_back(flags);
    key.push_back(L'\x1f');
    key.append(value.data(), value.size());
    return key;
}

// 解析属性条件：用合成 <Setter Property="..." Value="..."/> 得到
// DependencyProperty 与装箱后的期望值。返回的引用在下一次本缓存插入前有效。
PropertyConditionResolution const& ResolvePropertyCondition(
    std::wstring_view typeName,
    std::wstring_view fallbackTypeName,
    std::wstring_view propertyName,
    std::wstring_view expectedValue) {
    auto& cache = PropertyConditionCache();
    std::wstring key = MakeResolutionCacheKey(typeName, fallbackTypeName,
                                              propertyName, expectedValue, L'c');
    if (auto it = cache.find(key); it != cache.end()) {
        return it->second;
    }

    PropertyConditionResolution result;
    const std::wstring setters = BuildSetterXml(propertyName, true, expectedValue);
    Style style{nullptr};
    if (LoadStyleWithFallbackType(typeName, fallbackTypeName, setters, style)) {
        try {
            auto setter = style.Setters().GetAt(0).as<Setter>();
            result.property = setter.Property();
            result.expected = setter.Value();
            // 用显式 bool 转换比较 WinRT 对象（避免依赖与 nullptr 的比较运算符）。
            result.ok = result.property && result.expected;
            if (!result.ok) {
                STYLE_LOG(L"属性条件无法解析：属性 '%.*s'，期望值 '%.*s'",
                          static_cast<int>(propertyName.size()),
                          propertyName.data(),
                          static_cast<int>(expectedValue.size()),
                          expectedValue.data());
            }
        } catch (winrt::hresult_error const& ex) {
            STYLE_LOG(L"解析属性条件失败 %08X: %s", ex.code(),
                      ex.message().c_str());
        }
    }

    if (cache.size() >= kMaxResolutionCacheSize) {
        cache.clear();
    }
    auto resultIt = cache.emplace(std::move(key), std::move(result));
    return resultIt.first->second;
}

// ===========================================================================
// 样式值解析缓存
// ===========================================================================

struct StyleValueResolution {
    ResolvedValue resolved;
    bool ok = false;
};

// 线程内缓存：(类型, 属性, 形态, 值) -> 解析后的 DependencyProperty/值。
// 注意：同一份解析结果（包括 XAML 创建的对象，如画刷）会被多个元素复用，
// 与 XAML Style Setter 的值语义一致；上层不应修改返回的 IInspectable。
std::unordered_map<std::wstring, StyleValueResolution>& StyleValueCache() {
    static thread_local auto* cache =
        new std::unordered_map<std::wstring, StyleValueResolution>();
    return *cache;
}

// ===========================================================================
// 选择器解析
// ===========================================================================

// 解析一个目标段：Class[#Name][[n]][[Prop=Value]...][@VisualState]。
bool ParseTargetPart(std::wstring_view partStr, TargetPart& out) {
    const std::wstring_view text = TrimStringView(partStr);
    if (text.empty()) {
        STYLE_LOG(L"目标段为空");
        return false;
    }
    if (text == L"*") {
        out = TargetPart{};
        out.kind = PartKind::Wildcard;
        return true;
    }
    if (text == L":root") {
        out = TargetPart{};
        out.kind = PartKind::Root;
        return true;
    }

    Part element;
    const size_t firstMarkerPos = text.find_first_of(L"#@[");
    const size_t typeEnd = (firstMarkerPos == std::wstring_view::npos)
                               ? text.size()
                               : firstMarkerPos;
    element.type = TrimString(text.substr(0, typeEnd));
    if (element.type.empty()) {
        STYLE_LOG(L"目标段缺少类型名：%.*s", static_cast<int>(text.size()),
                  text.data());
        return false;
    }
    element.type = NormalizeTargetType(element.type);

    // 设置末段名字（#Name 与 [#Name] 两种写法共用）。
    auto setName = [&element](std::wstring_view namePart) -> bool {
        if (!element.name.empty()) {
            STYLE_LOG(L"目标段里出现了多个 #Name");
            return false;
        }
        element.name = TrimString(namePart);
        if (element.name.empty()) {
            STYLE_LOG(L"目标段里 # 后的名字为空");
            return false;
        }
        return true;
    };

    // v1 不支持视觉状态组：语法上接受并忽略，仅记一条日志。
    auto ignoreVisualState = [](std::wstring_view visualStatePart) -> bool {
        const std::wstring_view visualState = TrimStringView(visualStatePart);
        if (visualState.empty()) {
            STYLE_LOG(L"目标段里 @ 后的视觉状态组名为空");
            return false;
        }
        STYLE_LOG(L"暂不支持视觉状态组 '%.*s'，该条件已忽略",
                  static_cast<int>(visualState.size()), visualState.data());
        return true;
    };

    size_t pos = firstMarkerPos;
    while (pos != std::wstring_view::npos) {
        const size_t nextPos = text.find_first_of(L"#@[", pos + 1);
        const std::wstring_view chunk =
            (nextPos == std::wstring_view::npos)
                ? text.substr(pos + 1)
                : text.substr(pos + 1, nextPos - (pos + 1));

        switch (text[pos]) {
            case L'#':
                if (!setName(chunk)) {
                    return false;
                }
                break;

            case L'@':
                if (!ignoreVisualState(chunk)) {
                    return false;
                }
                break;

            case L'[': {
                std::wstring_view rule = TrimStringView(chunk);
                if (rule.empty() || rule.back() != L']') {
                    STYLE_LOG(L"目标段的属性条件缺少结尾 ']'：%.*s",
                              static_cast<int>(text.size()), text.data());
                    return false;
                }
                rule = TrimStringView(rule.substr(0, rule.size() - 1));
                if (rule.empty()) {
                    STYLE_LOG(L"目标段的属性条件为空");
                    return false;
                }

                // 兼容 [#Name] / [@VisualState] 写法。
                if (rule.front() == L'#') {
                    if (!setName(rule.substr(1))) {
                        return false;
                    }
                    break;
                }
                if (rule.front() == L'@') {
                    if (!ignoreVisualState(rule.substr(1))) {
                        return false;
                    }
                    break;
                }

                // 纯数字 => 1 起子元素序号 [n]。
                const bool allDigits =
                    std::all_of(rule.begin(), rule.end(), [](wchar_t c) {
                        return c >= L'0' && c <= L'9';
                    });
                if (allDigits) {
                    if (rule.size() > 6) {
                        STYLE_LOG(L"目标段的子元素序号过大：%.*s",
                                  static_cast<int>(rule.size()), rule.data());
                        return false;
                    }
                    int index = 0;
                    for (wchar_t c : rule) {
                        index = index * 10 + static_cast<int>(c - L'0');
                    }
                    if (index <= 0) {
                        STYLE_LOG(L"目标段的子元素序号必须从 1 开始");
                        return false;
                    }
                    if (element.oneBasedIndex != 0) {
                        STYLE_LOG(L"目标段里出现了多个子元素序号");
                        return false;
                    }
                    element.oneBasedIndex = index;
                    break;
                }

                // 其余按 [Prop=Value] 处理；值里允许出现 '='、逗号与空格。
                const size_t eqPos = rule.find(L'=');
                if (eqPos == std::wstring_view::npos) {
                    STYLE_LOG(L"目标段的属性条件缺少 '='：%.*s",
                              static_cast<int>(rule.size()), rule.data());
                    return false;
                }
                const std::wstring_view propertyName =
                    TrimStringView(rule.substr(0, eqPos));
                if (propertyName.empty()) {
                    STYLE_LOG(L"目标段的属性条件名为空");
                    return false;
                }
                element.properties.emplace_back(
                    std::wstring(propertyName),
                    TrimString(rule.substr(eqPos + 1)));
                break;
            }

            default:
                STYLE_LOG(L"目标段语法错误：%.*s", static_cast<int>(text.size()),
                          text.data());
                return false;
        }

        pos = nextPos;
    }

    out = TargetPart{};
    out.kind = PartKind::Element;
    out.element = std::move(element);
    return true;
}

// 校验整条父级链的合法性（'*' 与 ':root' 的位置限制）。
bool ValidateTarget(Target const& target) {
    if (target.parts.empty()) {
        STYLE_LOG(L"目标选择器为空");
        return false;
    }
    if (target.parts.back().kind != PartKind::Element) {
        STYLE_LOG(L"目标选择器最内层段不能是 '*' 或 ':root'");
        return false;
    }
    if (target.parts.front().kind == PartKind::Wildcard) {
        STYLE_LOG(L"目标选择器最外层段不能是 '*'");
        return false;
    }

    for (size_t i = 0; i < target.parts.size(); i++) {
        const TargetPart& part = target.parts[i];
        if (part.kind == PartKind::Root) {
            if (i != 0) {
                STYLE_LOG(L"':root' 只能出现在目标选择器的最外层");
                return false;
            }
            if (target.parts.size() < 2 ||
                target.parts[1].kind != PartKind::Element) {
                STYLE_LOG(L"':root' 后面必须紧跟一个普通元素段");
                return false;
            }
        } else if (part.kind == PartKind::Wildcard) {
            if (i == 0 || i + 1 >= target.parts.size()) {
                STYLE_LOG(L"'*' 只能出现在目标元素与祖先之间");
                return false;
            }
            if (target.parts[i - 1].kind == PartKind::Wildcard ||
                target.parts[i + 1].kind == PartKind::Wildcard) {
                STYLE_LOG(L"两个 '*' 不能相邻");
                return false;
            }
        }
    }

    return true;
}

// 解析单个目标（已按逗号拆分、不含注释）。
bool ParseSingleTarget(std::wstring_view targetStr, Target& outTarget) {
    const std::vector<std::wstring_view> partStrings = SplitTargetParts(targetStr);
    Target target;
    target.parts.reserve(partStrings.size());
    for (const std::wstring_view partStr : partStrings) {
        TargetPart part;
        if (!ParseTargetPart(partStr, part)) {
            STYLE_LOG(L"跳过一个非法目标：%.*s",
                      static_cast<int>(targetStr.size()), targetStr.data());
            return false;
        }
        target.parts.push_back(std::move(part));
    }

    if (!ValidateTarget(target)) {
        STYLE_LOG(L"跳过一个非法目标：%.*s",
                  static_cast<int>(targetStr.size()), targetStr.data());
        return false;
    }

    outTarget = std::move(target);
    return true;
}

// ===========================================================================
// 元素匹配
// ===========================================================================

// 判断元素的单个属性条件是否成立。
bool MatchPropertyCondition(FrameworkElement const& element,
                            Part const& part,
                            std::wstring_view propertyName,
                            std::wstring_view expectedValue) {
    std::wstring typeName = part.type;
    std::wstring fallbackTypeName;
    if (typeName.empty()) {
        // 选择器未限制类型时，用元素自身的运行时类名解析属性。
        typeName = GetRuntimeClassName(element);
        if (typeName.empty()) {
            return false;
        }
    } else {
        // 原 mod 的做法：类型解析失败时用元素自身的运行时类名兜底。
        fallbackTypeName = GetRuntimeClassName(element);
        if (fallbackTypeName == typeName) {
            fallbackTypeName.clear();
        }
    }

    const PropertyConditionResolution& condition = ResolvePropertyCondition(
        typeName, fallbackTypeName, propertyName, expectedValue);
    if (!condition.ok) {
        return false;
    }

    DependencyObject elementDo = nullptr;
    try {
        elementDo = element.as<DependencyObject>();
    } catch (...) {
        return false;
    }
    if (!elementDo) {
        return false;
    }

    const winrt::Windows::Foundation::IInspectable actual =
        ReadLocalValueForCompare(elementDo, condition.property);
    if (!actual) {
        return false;
    }
    if (actual == DependencyProperty::UnsetValue()) {
        return false;
    }

    const auto expectedUnboxed = TryUnboxPropertyValue(condition.expected);
    const auto actualUnboxed = TryUnboxPropertyValue(actual);
    if (!expectedUnboxed || !actualUnboxed) {
        STYLE_LOG(L"属性条件值类型不支持比较（属性 '%.*s'，值类型 %s）",
                  static_cast<int>(propertyName.size()), propertyName.data(),
                  GetRuntimeClassName(actual).c_str());
        return false;
    }

    return *expectedUnboxed == *actualUnboxed;
}

// 判断元素是否匹配一个普通元素段（类型、名字、序号、属性条件）。
bool MatchSingleElement(FrameworkElement const& element, Part const& part) {
    if (!element) {
        return false;
    }

    if (!part.type.empty()) {
        std::wstring expectedType = part.type;
        if (expectedType.find(L'.') == std::wstring::npos) {
            expectedType = NormalizeTargetType(expectedType);
        }
        const std::wstring className = GetRuntimeClassName(element);
        if (className.empty() || expectedType != className) {
            return false;
        }
    }

    if (!part.name.empty()) {
        std::wstring elementName;
        try {
            elementName = std::wstring(element.Name());
        } catch (winrt::hresult_error const& ex) {
            STYLE_LOG(L"读取元素 Name 失败 %08X: %s", ex.code(),
                      ex.message().c_str());
            return false;
        }
        if (part.name != elementName) {
            return false;
        }
    }

    if (part.oneBasedIndex > 0) {
        DependencyObject parent = nullptr;
        try {
            parent = Media::VisualTreeHelper::GetParent(element);
        } catch (winrt::hresult_error const& ex) {
            STYLE_LOG(L"读取元素父级失败 %08X: %s", ex.code(),
                      ex.message().c_str());
            return false;
        }
        if (!parent) {
            return false;
        }

        const int index = part.oneBasedIndex - 1;
        int childCount = 0;
        try {
            childCount = Media::VisualTreeHelper::GetChildrenCount(parent);
        } catch (winrt::hresult_error const& ex) {
            STYLE_LOG(L"读取子元素个数失败 %08X: %s", ex.code(),
                      ex.message().c_str());
            return false;
        }
        if (index < 0 || index >= childCount) {
            return false;
        }

        try {
            if (Media::VisualTreeHelper::GetChild(parent, index) != element) {
                return false;
            }
        } catch (winrt::hresult_error const& ex) {
            STYLE_LOG(L"读取子元素失败 %08X: %s", ex.code(),
                      ex.message().c_str());
            return false;
        }
    }

    for (const auto& [propertyName, expectedValue] : part.properties) {
        if (!MatchPropertyCondition(element, part, propertyName,
                                    expectedValue)) {
            return false;
        }
    }

    return true;
}

}  // namespace

// ===========================================================================
// 公开接口（声明见 src/selector.h）
// ===========================================================================

bool ParseTargets(std::wstring_view targetStr,
                  std::vector<Target>& outTargets) {
    const std::vector<std::wstring> chunks = SplitTopLevelCommas(targetStr);
    if (chunks.empty()) {
        STYLE_LOG(L"目标选择器为空");
        return false;
    }

    bool anyParsed = false;
    bool anyMalformed = false;
    for (const std::wstring& chunk : chunks) {
        if (StartsWith(chunk, L"//")) {
            // 注释掉的目标：直接忽略，不算错误。
            continue;
        }

        Target target;
        if (!ParseSingleTarget(chunk, target)) {
            anyMalformed = true;
            continue;
        }
        outTargets.push_back(std::move(target));
        anyParsed = true;
    }

    // 至少解析出一个目标才算成功；整串都是注释时也视为正常（无可做之事）。
    return anyParsed || !anyMalformed;
}

bool ParseStyle(std::wstring_view styleStr, StyleRule& outRule) {
    outRule = StyleRule{};

    const std::wstring_view styleText = TrimStringView(styleStr);
    if (styleText.empty()) {
        STYLE_LOG(L"样式为空");
        return false;
    }
    if (StartsWith(styleText, L"//")) {
        // 注释样式：由上层忽略，不当作错误。
        return false;
    }

    const size_t eqPos = styleText.find(L'=');
    if (eqPos == std::wstring_view::npos) {
        STYLE_LOG(L"样式缺少 '='：%.*s", static_cast<int>(styleText.size()),
                  styleText.data());
        return false;
    }

    std::wstring_view name = styleText.substr(0, eqPos);
    const std::wstring_view value = TrimStringView(styleText.substr(eqPos + 1));

    // v1 不支持样式变量捕获（Prop=>Var），单独识别，避免把 ">Var" 当普通值。
    if (!value.empty() && value.front() == L'>') {
        STYLE_LOG(L"暂不支持样式变量捕获（Prop=>Var），已忽略：%.*s",
                  static_cast<int>(styleText.size()), styleText.data());
        return false;
    }

    // ":=" 形式：属性名以 ':' 结尾，值按 XAML 解析。
    if (!name.empty() && name.back() == L':') {
        outRule.isXamlValue = true;
        name = name.substr(0, name.size() - 1);
    }

    // "@视觉状态" 后缀：v1 不支持视觉状态，仅置位标记供上层忽略。
    const size_t atPos = name.find(L'@');
    if (atPos != std::wstring_view::npos) {
        const std::wstring_view visualState = TrimStringView(name.substr(atPos + 1));
        if (visualState.empty()) {
            STYLE_LOG(L"样式的 @ 后视觉状态名为空：%.*s",
                      static_cast<int>(styleText.size()), styleText.data());
            return false;
        }
        STYLE_LOG(L"暂不支持视觉状态样式 '%.*s'，该样式会被忽略",
                  static_cast<int>(visualState.size()), visualState.data());
        outRule.visualState = true;
        name = name.substr(0, atPos);
    }

    outRule.propertyName = TrimString(name);
    if (outRule.propertyName.empty()) {
        STYLE_LOG(L"样式的属性名为空：%.*s", static_cast<int>(styleText.size()),
                  styleText.data());
        return false;
    }

    outRule.value = std::wstring(value);
    // 空值（含空的 XAML 值）表示清除元素的本地值。
    outRule.clearValue = outRule.value.empty();
    return true;
}

bool MatchTarget(FrameworkElement const& element, Target const& target) {
    if (!element || target.parts.empty()) {
        return false;
    }
    if (target.parts.back().kind != PartKind::Element) {
        return false;
    }

    try {
        // 反转父级链：reversedParts[0] 是目标元素本身，reversedParts[1] 是
        // 它的父级，依此类推（与 Target::parts 的存储顺序相反）。
        std::vector<TargetPart const*> reversedParts;
        reversedParts.reserve(target.parts.size());
        for (auto it = target.parts.rbegin(); it != target.parts.rend(); ++it) {
            reversedParts.push_back(&*it);
        }

        // 先匹配目标元素本身。
        if (!MatchSingleElement(element, reversedParts[0]->element)) {
            return false;
        }

        // 递归匹配父级链；'*' 需要回溯，所以用递归 lambda 而非简单循环。
        auto matchParents = [&](auto& self, FrameworkElement const& current,
                                size_t index) -> bool {
            if (index >= reversedParts.size()) {
                return true;
            }

            const TargetPart& part = *reversedParts[index];
            if (part.kind == PartKind::Root) {
                // ':root' 断言 current（链上更内层已匹配的元素）没有父级。
                // 解析时已保证它只出现在链尾。
                if (index + 1 != reversedParts.size()) {
                    return false;
                }
                return !Media::VisualTreeHelper::GetParent(current);
            }

            if (part.kind == PartKind::Wildcard) {
                // '*' 匹配零个或多个中间祖先，其后必须紧跟一个普通元素段。
                if (index + 1 >= reversedParts.size() ||
                    reversedParts[index + 1]->kind != PartKind::Element) {
                    return false;
                }
                const Part& nextElement = reversedParts[index + 1]->element;
                auto candidate = current;
                while (true) {
                    auto parent =
                        Media::VisualTreeHelper::GetParent(candidate)
                            .try_as<FrameworkElement>();
                    if (!parent) {
                        return false;
                    }
                    candidate = parent;
                    if (MatchSingleElement(candidate, nextElement) &&
                        self(self, candidate, index + 2)) {
                        return true;
                    }
                }
            }

            auto parent =
                Media::VisualTreeHelper::GetParent(current)
                    .try_as<FrameworkElement>();
            if (!parent) {
                return false;
            }
            if (!MatchSingleElement(parent, part.element)) {
                return false;
            }
            return self(self, parent, index + 1);
        };

        return matchParents(matchParents, element, 1);
    } catch (winrt::hresult_error const& ex) {
        STYLE_LOG(L"匹配目标时出错 %08X: %s", ex.code(),
                  ex.message().c_str());
        return false;
    } catch (std::exception const& ex) {
        STYLE_LOG(L"匹配目标时出错：%S", ex.what());
        return false;
    } catch (...) {
        STYLE_LOG(L"匹配目标时出错：未知异常");
        return false;
    }
}

bool ResolveStyleValue(std::wstring_view typeName,
                       std::wstring_view propertyName,
                       std::wstring_view value,
                       bool isXamlValue,
                       bool clearValue,
                       ResolvedValue& out) {
    out = ResolvedValue{};

    const std::wstring_view trimmedPropertyName = TrimStringView(propertyName);
    if (trimmedPropertyName.empty()) {
        STYLE_LOG(L"样式属性名为空，无法解析");
        return false;
    }

    const std::wstring_view trimmedValue = TrimStringView(value);
    // 空值（或空 XAML 值）一律按清除本地值处理。
    const bool doClear = clearValue || trimmedValue.empty();

    std::wstring styleType = AdjustTypePrefixes(TrimStringView(typeName));
    if (styleType.empty()) {
        styleType = std::wstring(kFrameworkElementTypeName);
    }

    const wchar_t flags = doClear ? L'c' : (isXamlValue ? L'x' : L'v');
    std::wstring key = MakeResolutionCacheKey(styleType, std::wstring_view{},
                                              trimmedPropertyName, trimmedValue,
                                              flags);

    auto& cache = StyleValueCache();
    if (auto it = cache.find(key); it != cache.end()) {
        out = it->second.resolved;
        return it->second.ok;
    }

    ResolvedValue resolved;
    bool ok = false;

    const std::wstring setters =
        doClear ? BuildSetterXml(trimmedPropertyName, true, std::wstring_view{})
                : (isXamlValue
                       ? BuildSetterXml(trimmedPropertyName, false, trimmedValue)
                       : BuildSetterXml(trimmedPropertyName, true, trimmedValue));

    Style style{nullptr};
    if (LoadStyleWithFallbackType(styleType, kFrameworkElementTypeName, setters,
                                  style)) {
        try {
            auto setter = style.Setters().GetAt(0).as<Setter>();
            const DependencyProperty property = setter.Property();
            if (!property) {
                STYLE_LOG(L"样式属性 '%.*s' 未解析出 DependencyProperty",
                          static_cast<int>(trimmedPropertyName.size()),
                          trimmedPropertyName.data());
            } else {
                resolved.property = property;
                resolved.clear = doClear;
                if (!doClear) {
                    resolved.value = setter.Value();
                    if (!resolved.value) {
                        // 显式 {x:Null} 之类的值：按清除本地值处理。
                        resolved.clear = true;
                    }
                }
                ok = true;
            }
        } catch (winrt::hresult_error const& ex) {
            STYLE_LOG(L"读取解析后的 Setter 失败 %08X: %s", ex.code(),
                      ex.message().c_str());
        } catch (std::exception const& ex) {
            STYLE_LOG(L"读取解析后的 Setter 失败：%S", ex.what());
        }
    }

    if (cache.size() >= kMaxResolutionCacheSize) {
        cache.clear();
    }
    auto resultIt = cache.emplace(
        std::move(key), StyleValueResolution{resolved, ok});
    out = resultIt.first->second.resolved;
    return ok;
}

bool ParseXamlValue(std::wstring_view value,
                    bool isXamlValue,
                    winrt::Windows::Foundation::IInspectable& out) {
    out = nullptr;

    const std::wstring_view trimmedValue = TrimStringView(value);
    if (isXamlValue && trimmedValue.empty()) {
        // 空 XAML 值按 null 处理（例如清空资源）。
        return true;
    }

    // 用 FrameworkElement.Tag 的 Setter 技巧解析任意值：
    //   - XAML 值包在 <Setter.Value> 里；
    //   - 普通值放进 Value 属性（Tag 是 object，最终得到字符串）。
    const std::wstring setters =
        isXamlValue ? BuildSetterXml(L"Tag", false, trimmedValue)
                    : BuildSetterXml(L"Tag", true, trimmedValue);

    Style style{nullptr};
    if (!LoadStyleWithFallbackType(kFrameworkElementTypeName,
                                   std::wstring_view{}, setters, style)) {
        return false;
    }

    try {
        auto setter = style.Setters().GetAt(0).as<Setter>();
        out = setter.Value();
        return true;
    } catch (winrt::hresult_error const& ex) {
        STYLE_LOG(L"解析 XAML 值失败 %08X: %s", ex.code(),
                  ex.message().c_str());
        return false;
    } catch (std::exception const& ex) {
        STYLE_LOG(L"解析 XAML 值失败：%S", ex.what());
        return false;
    } catch (...) {
        STYLE_LOG(L"解析 XAML 值失败：未知异常");
        return false;
    }
}

// 调试辅助：把属性值转成可读文本（契约 4.2 提到，但 selector.h 未声明，
// 这里以 inline 形式额外提供，供 style-engine 记录日志使用）。
inline std::wstring ValueToString(
    winrt::Windows::Foundation::IInspectable const& value) {
    if (!value) {
        return L"(null)";
    }
    try {
        if (value == DependencyProperty::UnsetValue()) {
            return L"(unset)";
        }
        if (const auto unboxed = TryUnboxPropertyValue(value)) {
            return FormatUnboxedPropertyValue(*unboxed);
        }
        const std::wstring className = GetRuntimeClassName(value);
        if (className.empty()) {
            return L"(unknown)";
        }
        std::wstring result = L"<";
        result += className;
        result += L">";
        return result;
    } catch (...) {
        return L"(error)";
    }
}

}  // namespace Selector

// ===========================================================================
// 片段 7/10：src/xaml-diag.inc
// ===========================================================================
// ---------------------------------------------------------------------------
// xaml-diag.inc - XAML 诊断（TAP）模块实现
//
// 本文件的 plumbing 改写自：
//   - m417z/windows-11-taskbar-styler（GPL-3.0）
//   - TranslucentTB/ExplorerTAP（GPL-3.0）
// 仅保留 v1 需要的最小能力：元素增删回调；未实现诊断引用释放与多消费者屏蔽，
// 详见 docs/01-原Mod分析.md 与 docs/02-设计与实现.md 的「简化与取舍」。
// ---------------------------------------------------------------------------
namespace XamlDiag {

thread_local bool g_initializedForThread = false;
thread_local bool g_reportCompositionDiagAsDisabled = false;

namespace {

Callbacks g_callbacks{};
void* g_context = nullptr;
std::atomic<bool> g_started{false};
bool g_inInjectWindhawkTAP = false;

HMODULE GetCurrentModuleHandle() {
    HMODULE module = nullptr;
    GetModuleHandleEx(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                          GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                      L"", &module);
    return module;
}

using PFN_INITIALIZE_XAML_DIAGNOSTICS_EX =
    decltype(&InitializeXamlDiagnosticsEx);

// XAML 诊断站点对象（IObjectWithSite）：XAML 通过它把 IXamlDiagnostics 交给我们。
// 本类由 XAML 通过 DllGetClassObject 创建。
class WindhawkTAP : public winrt::implements<WindhawkTAP, IObjectWithSite,
                                             winrt::non_agile> {
public:
    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* pUnkSite) override;
    HRESULT STDMETHODCALLTYPE GetSite(REFIID riid, void** ppvSite) noexcept override;

private:
    winrt::com_ptr<IUnknown> m_site;
};

// {B3F3B2A1-6C6E-4E2D-9A6F-2F6F0E1D3C11}（本 mod 专属，勿与原 mod 冲突）
static constexpr CLSID CLSID_TaskbarStylerLiteTAP = {
    0xb3f3b2a1, 0x6c6e, 0x4e2d, {0x9a, 0x6f, 0x2f, 0x6f, 0x0e, 0x1d, 0x3c, 0x11}};

// 视觉树观察者：接收元素增删事件。
class VisualTreeWatcher
    : public winrt::implements<VisualTreeWatcher, IVisualTreeServiceCallback2,
                               winrt::non_agile> {
public:
    explicit VisualTreeWatcher(winrt::com_ptr<IUnknown> site);
    ~VisualTreeWatcher();

    VisualTreeWatcher(const VisualTreeWatcher&) = delete;
    VisualTreeWatcher& operator=(const VisualTreeWatcher&) = delete;

    void UnadviseVisualTreeChange();

private:
    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(
        ParentChildRelation relation,
        VisualElement element,
        VisualMutationType mutationType) override;
    HRESULT STDMETHODCALLTYPE OnElementStateChanged(InstanceHandle element,
                                                    VisualElementState elementState,
                                                    LPCWSTR context) noexcept override;

    WinRtInspectable FromHandle(InstanceHandle handle) {
        WinRtInspectable obj{nullptr};
        winrt::check_hresult(m_xamlDiagnostics->GetIInspectableFromHandle(
            handle, reinterpret_cast<::IInspectable**>(winrt::put_abi(obj))));
        return obj;
    }

    winrt::com_ptr<IXamlDiagnostics> m_xamlDiagnostics{nullptr};
};

winrt::com_ptr<VisualTreeWatcher> g_visualTreeWatcher;

}  // namespace

// ---------------------------------------------------------------------------
// VisualTreeWatcher 实现
// ---------------------------------------------------------------------------
VisualTreeWatcher::VisualTreeWatcher(winrt::com_ptr<IUnknown> site) :
    m_xamlDiagnostics(site.as<IXamlDiagnostics>()) {
    STYLE_LOG(L"[XamlDiag] Constructing VisualTreeWatcher");

    HANDLE thread = CreateThread(
        nullptr, 0,
        [](LPVOID lpParam) -> DWORD {
            auto watcher = reinterpret_cast<VisualTreeWatcher*>(lpParam);
            auto service = watcher->m_xamlDiagnostics.as<IVisualTreeService3>();

            // 见原 mod：避免 XAML 组合诊断在视觉树变化时多线程重建导致的堆损坏。
            g_reportCompositionDiagAsDisabled = true;
            HRESULT hr = service->AdviseVisualTreeChange(watcher);
            g_reportCompositionDiagAsDisabled = false;

            watcher->Release();
            if (FAILED(hr)) {
                STYLE_LOG(L"[XamlDiag] AdviseVisualTreeChange failed: %08X", hr);
            }
            return 0;
        },
        this, 0, nullptr);
    if (thread) {
        AddRef();
        CloseHandle(thread);
    } else {
        STYLE_LOG(L"[XamlDiag] CreateThread failed: %u", GetLastError());
    }
}

VisualTreeWatcher::~VisualTreeWatcher() {
    STYLE_LOG(L"[XamlDiag] Destructing VisualTreeWatcher");
}

void VisualTreeWatcher::UnadviseVisualTreeChange() {
    HRESULT hr = m_xamlDiagnostics.as<IVisualTreeService3>()->UnadviseVisualTreeChange(this);
    if (FAILED(hr)) {
        STYLE_LOG(L"[XamlDiag] UnadviseVisualTreeChange failed: %08X", hr);
    }
}

HRESULT VisualTreeWatcher::OnVisualTreeChange(ParentChildRelation relation,
                                              VisualElement element,
                                              VisualMutationType mutationType) try {
    if (!g_initializedForThread) {
        return S_OK;
    }

    if (mutationType == Add) {
        try {
            WinRtInspectable inspectable = FromHandle(element.Handle);
            if (inspectable) {
                if (g_callbacks.onElementAdded) {
                    g_callbacks.onElementAdded(g_context, element.Handle, inspectable);
                }
            }
        } catch (winrt::hresult_error const& ex) {
            STYLE_LOG(L"[XamlDiag] Add: FromHandle failed: %08X", ex.code());
        }
    } else if (mutationType == Remove) {
        try {
            if (g_callbacks.onElementRemoved) {
                g_callbacks.onElementRemoved(g_context, element.Handle);
            }
        } catch (winrt::hresult_error const& ex) {
            STYLE_LOG(L"[XamlDiag] Remove failed: %08X", ex.code());
        }
    }

    return S_OK;
} catch (...) {
    HRESULT hr = winrt::to_hresult();
    STYLE_LOG(L"[XamlDiag] OnVisualTreeChange error %08X", hr);
    // 返回错误会阻止后续事件，必须返回成功。
    return S_OK;
}

HRESULT VisualTreeWatcher::OnElementStateChanged(InstanceHandle, VisualElementState, LPCWSTR) noexcept {
    return S_OK;
}

// ---------------------------------------------------------------------------
// WindhawkTAP 实现
// ---------------------------------------------------------------------------
HRESULT WindhawkTAP::SetSite(IUnknown* pUnkSite) try {
    if (g_visualTreeWatcher) {
        g_visualTreeWatcher->UnadviseVisualTreeChange();
        g_visualTreeWatcher = nullptr;
    }

    m_site.copy_from(pUnkSite);

    if (m_site) {
        // 抵消 InitializeXamlDiagnosticsEx 对本 DLL 的引用计数增加。
        FreeLibrary(GetCurrentModuleHandle());
        g_visualTreeWatcher = winrt::make_self<VisualTreeWatcher>(m_site);
    }

    return S_OK;
} catch (...) {
    HRESULT hr = winrt::to_hresult();
    STYLE_LOG(L"[XamlDiag] WindhawkTAP::SetSite error %08X", hr);
    return hr;
}

HRESULT WindhawkTAP::GetSite(REFIID riid, void** ppvSite) noexcept {
    return m_site.as(riid, ppvSite);
}

// ---------------------------------------------------------------------------
// COM 类工厂：XAML 加载本 DLL 后按 CLSID 创建 WindhawkTAP
// ---------------------------------------------------------------------------
namespace {

template <class T>
struct SimpleFactory : winrt::implements<SimpleFactory<T>, IClassFactory,
                                         winrt::non_agile> {
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* pUnkOuter,
                                             REFIID riid,
                                             void** ppvObject) override try {
        if (!pUnkOuter) {
            *ppvObject = nullptr;
            return winrt::make<T>().as(riid, ppvObject);
        }
        return CLASS_E_NOAGGREGATION;
    } catch (...) {
        return winrt::to_hresult();
    }

    HRESULT STDMETHODCALLTYPE LockServer(BOOL) noexcept override {
        return S_OK;
    }
};

}  // namespace

// ---------------------------------------------------------------------------
// 注入与生命周期
// ---------------------------------------------------------------------------
namespace {

HRESULT InjectWindhawkTAP() noexcept {
    HMODULE module = GetCurrentModuleHandle();
    if (!module) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    WCHAR location[MAX_PATH];
    switch (GetModuleFileName(module, location, ARRAYSIZE(location))) {
        case 0:
        case ARRAYSIZE(location):
            return HRESULT_FROM_WIN32(GetLastError());
    }

    const HMODULE wux =
        LoadLibraryEx(L"Windows.UI.Xaml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!wux) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    const auto ixde = reinterpret_cast<PFN_INITIALIZE_XAML_DIAGNOSTICS_EX>(
        GetProcAddress(wux, "InitializeXamlDiagnosticsEx"));
    if (!ixde) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    // 依次尝试不同的连接名，直到不再是 ERROR_NOT_FOUND。
    // 参考：microsoft-ui-xaml DXamlCore.cpp
    g_inInjectWindhawkTAP = true;

    HRESULT hr = E_FAIL;
    for (int i = 0; i < 10000; i++) {
        WCHAR connectionName[256];
        wsprintf(connectionName, L"VisualDiagConnection%d", i + 1);

        hr = ixde(connectionName, GetCurrentProcessId(), L"", location,
                  CLSID_TaskbarStylerLiteTAP, nullptr);
        if (hr != HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) {
            break;
        }
    }

    g_inInjectWindhawkTAP = false;
    return hr;
}

}  // namespace

bool InitializeForCurrentThread() {
    g_initializedForThread = true;
    return true;
}

void UninitializeForCurrentThread() {
    g_initializedForThread = false;
}

bool Start(Callbacks const& callbacks, void* ctx) {
    if (g_started.exchange(true)) {
        return true;
    }

    g_callbacks = callbacks;
    g_context = ctx;

    HRESULT hr = InjectWindhawkTAP();
    if (FAILED(hr)) {
        STYLE_LOG(L"[XamlDiag] InjectWindhawkTAP failed: %08X", hr);
        g_started = false;
        return false;
    }

    STYLE_LOG(L"[XamlDiag] Started");
    return true;
}

void Stop() {
    g_started = false;
    if (g_visualTreeWatcher) {
        g_visualTreeWatcher->UnadviseVisualTreeChange();
        g_visualTreeWatcher = nullptr;
    }
    STYLE_LOG(L"[XamlDiag] Stopped");
}


// ---------------------------------------------------------------------------
// DLL 导出：XAML 通过这两个导出创建站点对象
// ---------------------------------------------------------------------------
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdll-attribute-on-redeclaration"

__declspec(dllexport) STDAPI DllGetClassObject(REFCLSID rclsid,
                                                          REFIID riid,
                                                          LPVOID* ppv) try {
    if (rclsid == CLSID_TaskbarStylerLiteTAP) {
        *ppv = nullptr;
        return winrt::make<SimpleFactory<WindhawkTAP>>().as(riid, ppv);
    }
    return CLASS_E_CLASSNOTAVAILABLE;
} catch (...) {
    return winrt::to_hresult();
}

__declspec(dllexport) STDAPI DllCanUnloadNow() {
    return winrt::get_module_lock() ? S_FALSE : S_OK;
}

#pragma clang diagnostic pop

}  // namespace XamlDiag

// ===========================================================================
// 片段 8/10：src/blur-brush.inc
// ===========================================================================
// ---------------------------------------------------------------------------
// blur-brush.inc - WindhawkBlur 自定义模糊刷（移植自原版 Taskbar Styler / TranslucentTB）
// GPL-3.0 派生代码，来源：
//   - m417z/windows-11-taskbar-styler (GPL-3.0)
//   - TranslucentTB/ExplorerTAP XamlBlurBrush (GPL-3.0)
// ---------------------------------------------------------------------------

// 参数结构（原版定义在 11589 附近）
struct XamlBlurBrushParams {
    float blurAmount;
    winrt::Windows::UI::Color tint;
    std::optional<uint8_t> tintOpacity;
    std::wstring tintThemeResourceKey;  // Empty if not from ThemeResource
    std::optional<float> tintLuminosityOpacity;
    std::optional<float> tintSaturation;
    std::optional<float> noiseOpacity;
    std::optional<float> noiseDensity;
    std::optional<winrt::Windows::UI::Color> fallbackColor;
    std::wstring fallbackThemeResourceKey;  // Empty if not from ThemeResource
};

////////////////////////////////////////////////////////////////////////////////
// Noise generation
//
// Generates a tileable noise BMP in memory. Density controls the brightness
// distribution curve via a power function (lower density = sparser bright
// pixels). Opacity is handled downstream by the composition effect graph.
winrt::Windows::Storage::Streams::IRandomAccessStream CreateNoiseStream(
    float density) {
    // Cache the last stream to avoid regenerating when density hasn't changed.
    // The cached stream is never read directly; callers get independent clones
    // via CloneStream() so they don't share a seek cursor.
    thread_local float cachedDensity = std::numeric_limits<float>::quiet_NaN();
    thread_local winrt::Windows::Storage::Streams::InMemoryRandomAccessStream
        cachedStream{nullptr};

    if (density == cachedDensity && cachedStream) {
        return cachedStream.CloneStream();
    }

    // Use 256x256 to minimize visible tiling seams.
    constexpr int kSize = 256;
    constexpr DWORD kBpp = 32;
    constexpr DWORD rowSize = kSize * (kBpp / 8);
    constexpr DWORD dataSize = rowSize * kSize;

    BITMAPFILEHEADER fileHeader{
        .bfType = 0x4D42,  // "BM"
        .bfSize =
            sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + dataSize,
        .bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER),
    };

    BITMAPINFOHEADER infoHeader{
        .biSize = sizeof(BITMAPINFOHEADER),
        .biWidth = kSize,
        .biHeight = kSize,
        .biPlanes = 1,
        .biBitCount = kBpp,
        .biSizeImage = dataSize,
    };

    std::vector<uint8_t> pixels(dataSize);

    // Precompute the density power curve as a lookup table so that
    // std::pow is called 256 times instead of once per pixel (65536).
    float safeDensity = std::clamp(density, 0.001f, 1.0f);
    float exponent = 1.0f / safeDensity;

    uint8_t lut[256];
    for (int i = 0; i < 256; i++) {
        lut[i] = static_cast<uint8_t>(std::pow(i / 255.0f, exponent) * 255.0f);
    }

    std::mt19937 rng(0);
    std::uniform_int_distribution<int> dist(0, 255);

    for (size_t i = 0; i < pixels.size(); i += 4) {
        uint8_t gray = lut[dist(rng)];

        // Fully opaque; opacity is applied downstream by ColorMatrixEffect.
        pixels[i] = gray;
        pixels[i + 1] = gray;
        pixels[i + 2] = gray;
        pixels[i + 3] = 255;
    }

    winrt::Windows::Storage::Streams::InMemoryRandomAccessStream stream;
    winrt::Windows::Storage::Streams::DataWriter writer(stream);
    writer.WriteBytes(winrt::array_view<const uint8_t>(
        reinterpret_cast<const uint8_t*>(&fileHeader), sizeof(fileHeader)));
    writer.WriteBytes(winrt::array_view<const uint8_t>(
        reinterpret_cast<const uint8_t*>(&infoHeader), sizeof(infoHeader)));
    writer.WriteBytes(pixels);
    writer.StoreAsync().get();
    writer.DetachStream();

    cachedStream = std::move(stream);
    cachedDensity = density;

    return cachedStream.CloneStream();
}

// Blur background implementation, copied from TranslucentTB.
////////////////////////////////////////////////////////////////////////////////
// clang-format off
template <> inline constexpr winrt::guid winrt::impl::guid_v<winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>>{
    winrt::impl::guid_v<winrt::Windows::Foundation::IPropertyValue>
};

typedef enum MY_D2D1_GAUSSIANBLUR_OPTIMIZATION
{
    MY_D2D1_GAUSSIANBLUR_OPTIMIZATION_SPEED = 0,
    MY_D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED = 1,
    MY_D2D1_GAUSSIANBLUR_OPTIMIZATION_QUALITY = 2,
    MY_D2D1_GAUSSIANBLUR_OPTIMIZATION_FORCE_DWORD = 0xffffffff

} MY_D2D1_GAUSSIANBLUR_OPTIMIZATION;

////////////////////////////////////////////////////////////////////////////////
// XamlBlurBrush.h
class XamlBlurBrush : public Media::XamlCompositionBrushBaseT<XamlBlurBrush>
{
public:
    XamlBlurBrush(UIElement element,
                  float blurAmount,
                  winrt::Windows::UI::Color tint,
                  std::optional<uint8_t> tintOpacity,
                  winrt::hstring tintThemeResourceKey,
                  std::optional<float> tintLuminosityOpacity,
                  std::optional<float> tintSaturation,
                  std::optional<float> noiseOpacity,
                  std::optional<float> noiseDensity,
                  std::optional<winrt::Windows::UI::Color> fallbackColor,
                  winrt::hstring fallbackThemeResourceKey);
    ~XamlBlurBrush();

    void OnConnected();
    void OnDisconnected();

private:
    void RefreshThemeTint();
    void RefreshFallbackColor();
    bool ShouldUseFallback() const;
    void RefreshBrush();
    wuc::CompositionBrush CreateEffectBrush();
    wuc::CompositionBrush CreateFallbackBrush();

    wuc::Compositor m_compositor;
    float m_blurAmount;
    winrt::Windows::UI::Color m_tint;
    std::optional<uint8_t> m_tintOpacity;
    winrt::hstring m_tintThemeResourceKey;
    std::optional<float> m_tintLuminosityOpacity;
    std::optional<float> m_tintSaturation;
    std::optional<float> m_noiseOpacity;
    std::optional<float> m_noiseDensity;
    std::optional<winrt::Windows::UI::Color> m_fallbackColor;
    winrt::hstring m_fallbackThemeResourceKey;
    Media::SolidColorBrush m_proxyBrush{nullptr};
    Media::SolidColorBrush m_fallbackProxyBrush{nullptr};
    winrt::weak_ref<FrameworkElement> m_weakProxyElement;
    winrt::hstring m_proxyKey;
    winrt::hstring m_fallbackProxyKey;
    winrt::Windows::UI::ViewManagement::UISettings m_uiSettings{nullptr};
    winrt::event_token m_advancedEffectsEnabledChangedToken{};
    winrt::event_token m_energySaverStatusChangedToken{};
    winrt::Windows::System::DispatcherQueue m_dispatcher{nullptr};
    HKEY m_powerKey{nullptr};
    HANDLE m_regNotifyEvent{nullptr};
    HANDLE m_regWaitHandle{nullptr};

    static void CALLBACK OnEnergySaverRegistryChanged(PVOID context,
                                                      BOOLEAN timerOrWaitFired);
};

////////////////////////////////////////////////////////////////////////////////
// windows.graphics.effects.interop.h
#ifndef BUILD_WINDOWS
namespace ABI {
#endif
namespace Windows {
namespace Graphics {
namespace Effects {

typedef interface IGraphicsEffectSource                         IGraphicsEffectSource;
typedef interface IGraphicsEffectD2D1Interop                    IGraphicsEffectD2D1Interop;


typedef enum GRAPHICS_EFFECT_PROPERTY_MAPPING
{
    GRAPHICS_EFFECT_PROPERTY_MAPPING_UNKNOWN,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_VECTORX,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_VECTORY,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_VECTORZ,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_VECTORW,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_RECT_TO_VECTOR4,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_RADIANS_TO_DEGREES,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_COLORMATRIX_ALPHA_MODE,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_COLOR_TO_VECTOR3,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_COLOR_TO_VECTOR4
} GRAPHICS_EFFECT_PROPERTY_MAPPING;

//+-----------------------------------------------------------------------------
//
//  Interface:
//      IGraphicsEffectD2D1Interop
//
//  Synopsis:
//      An interface providing a Interop counterpart to IGraphicsEffect
//      and allowing for metadata queries.
//
//------------------------------------------------------------------------------

#undef INTERFACE
#define INTERFACE IGraphicsEffectD2D1Interop
DECLARE_INTERFACE_IID_(IGraphicsEffectD2D1Interop, IUnknown, "2FC57384-A068-44D7-A331-30982FCF7177")
{
    STDMETHOD(GetEffectId)(
        _Out_ GUID * id
        ) PURE;

    STDMETHOD(GetNamedPropertyMapping)(
        LPCWSTR name,
        _Out_ UINT * index,
        _Out_ GRAPHICS_EFFECT_PROPERTY_MAPPING * mapping
        ) PURE;

    STDMETHOD(GetPropertyCount)(
        _Out_ UINT * count
        ) PURE;

    STDMETHOD(GetProperty)(
        UINT index,
        _Outptr_ winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue> ** value
        ) PURE;

    STDMETHOD(GetSource)(
        UINT index,
        _Outptr_ IGraphicsEffectSource ** source
        ) PURE;

    STDMETHOD(GetSourceCount)(
        _Out_ UINT * count
        ) PURE;
};


} // namespace Effects
} // namespace Graphics
} // namespace Windows
#ifndef BUILD_WINDOWS
} // namespace ABI
#endif

namespace awge = ABI::Windows::Graphics::Effects;

template <> inline constexpr winrt::guid winrt::impl::guid_v<ABI::Windows::Graphics::Effects::IGraphicsEffectD2D1Interop>{
    0x2FC57384, 0xA068, 0x44D7, { 0xA3, 0x31, 0x30, 0x98, 0x2F, 0xCF, 0x71, 0x77 }
};


////////////////////////////////////////////////////////////////////////////////
// CompositeEffect.h
struct CompositeEffect : winrt::implements<CompositeEffect, wge::IGraphicsEffect, wge::IGraphicsEffectSource, awge::IGraphicsEffectD2D1Interop>
{
public:
    // IGraphicsEffectD2D1Interop
    HRESULT STDMETHODCALLTYPE GetEffectId(GUID* id) noexcept override;
    HRESULT STDMETHODCALLTYPE GetNamedPropertyMapping(LPCWSTR name, UINT* index, awge::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept override;
    HRESULT STDMETHODCALLTYPE GetPropertyCount(UINT* count) noexcept override;
    HRESULT STDMETHODCALLTYPE GetProperty(UINT index, winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>** value) noexcept override;
    HRESULT STDMETHODCALLTYPE GetSource(UINT index, awge::IGraphicsEffectSource** source) noexcept override;
    HRESULT STDMETHODCALLTYPE GetSourceCount(UINT* count) noexcept override;

    // IGraphicsEffect
    winrt::hstring Name();
    void Name(winrt::hstring name);

    std::vector<wge::IGraphicsEffectSource> Sources;
    D2D1_COMPOSITE_MODE Mode = D2D1_COMPOSITE_MODE_SOURCE_OVER;
private:
    winrt::hstring m_name = L"CompositeEffect";
};

////////////////////////////////////////////////////////////////////////////////
// CompositeEffect.cpp
HRESULT CompositeEffect::GetEffectId(GUID* id) noexcept
{
    if (id == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    *id = CLSID_D2D1Composite;
    return S_OK;
}

HRESULT CompositeEffect::GetNamedPropertyMapping(LPCWSTR name, UINT* index, awge::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept
{
    if (index == nullptr || mapping == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    const std::wstring_view nameView(name);
    if (nameView == L"Mode")
    {
        *index = D2D1_COMPOSITE_PROP_MODE;
        *mapping = awge::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;

        return S_OK;
    }

    return E_INVALIDARG;
}

HRESULT CompositeEffect::GetPropertyCount(UINT* count) noexcept
{
    if (count == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    *count = 1;
    return S_OK;
}

HRESULT CompositeEffect::GetProperty(UINT index, winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>** value) noexcept try
{
    if (value == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    switch (index)
    {
        case D2D1_COMPOSITE_PROP_MODE:
            *value = wf::PropertyValue::CreateUInt32((UINT32)Mode).as<winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>>().detach();
            break;

        default:
            return E_BOUNDS;
    }

    return S_OK;
}
catch (...)
{
    return winrt::to_hresult();
}

HRESULT CompositeEffect::GetSource(UINT index, awge::IGraphicsEffectSource** source) noexcept try
{
    if (source == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    winrt::copy_to_abi(Sources.at(index), *reinterpret_cast<void**>(source));
    return S_OK;
}
catch (...)
{
    return winrt::to_hresult();
}

HRESULT CompositeEffect::GetSourceCount(UINT* count) noexcept
{
    if (count == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    *count = static_cast<UINT>(Sources.size());
    return S_OK;
}

winrt::hstring CompositeEffect::Name()
{
    return m_name;
}

void CompositeEffect::Name(winrt::hstring name)
{
    m_name = name;
}

////////////////////////////////////////////////////////////////////////////////
// FloodEffect.h
struct FloodEffect : winrt::implements<FloodEffect, wge::IGraphicsEffect, wge::IGraphicsEffectSource, awge::IGraphicsEffectD2D1Interop>
{
public:
    // IGraphicsEffectD2D1Interop
    HRESULT STDMETHODCALLTYPE GetEffectId(GUID* id) noexcept override;
    HRESULT STDMETHODCALLTYPE GetNamedPropertyMapping(LPCWSTR name, UINT* index, awge::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept override;
    HRESULT STDMETHODCALLTYPE GetPropertyCount(UINT* count) noexcept override;
    HRESULT STDMETHODCALLTYPE GetProperty(UINT index, winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>** value) noexcept override;
    HRESULT STDMETHODCALLTYPE GetSource(UINT index, awge::IGraphicsEffectSource** source) noexcept override;
    HRESULT STDMETHODCALLTYPE GetSourceCount(UINT* count) noexcept override;

    // IGraphicsEffect
    winrt::hstring Name();
    void Name(winrt::hstring name);

    winrt::Windows::UI::Color Color{};
private:
    winrt::hstring m_name = L"FloodEffect";
};

////////////////////////////////////////////////////////////////////////////////
// FloodEffect.cpp
HRESULT FloodEffect::GetEffectId(GUID* id) noexcept
{
    if (id == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    *id = CLSID_D2D1Flood;
    return S_OK;
}

HRESULT FloodEffect::GetNamedPropertyMapping(LPCWSTR name, UINT* index, awge::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept
{
    if (index == nullptr || mapping == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    const std::wstring_view nameView(name);
    if (nameView == L"Color")
    {
        *index = D2D1_FLOOD_PROP_COLOR;
        *mapping = awge::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;

        return S_OK;
    }

    return E_INVALIDARG;
}

HRESULT FloodEffect::GetPropertyCount(UINT* count) noexcept
{
    if (count == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    *count = 1;
    return S_OK;
}

HRESULT FloodEffect::GetProperty(UINT index, winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>** value) noexcept try
{
    if (value == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    switch (index)
    {
        case D2D1_FLOOD_PROP_COLOR:
            *value = wf::PropertyValue::CreateSingleArray({
                Color.R / 255.0f,
                Color.G / 255.0f,
                Color.B / 255.0f,
                Color.A / 255.0f,
            }).as<winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>>().detach();
            break;

        default:
            return E_BOUNDS;
    }

    return S_OK;
}
catch (...)
{
    return winrt::to_hresult();
}

HRESULT FloodEffect::GetSource(UINT, awge::IGraphicsEffectSource** source) noexcept
{
    if (source == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    return E_BOUNDS;
}

HRESULT FloodEffect::GetSourceCount(UINT* count) noexcept
{
    if (count == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    *count = 0;
    return S_OK;
}

winrt::hstring FloodEffect::Name()
{
    return m_name;
}

void FloodEffect::Name(winrt::hstring name)
{
    m_name = name;
}

////////////////////////////////////////////////////////////////////////////////
// BorderEffect.h
struct BorderEffect : winrt::implements<BorderEffect, wge::IGraphicsEffect, wge::IGraphicsEffectSource, awge::IGraphicsEffectD2D1Interop>
{
public:
    // IGraphicsEffectD2D1Interop
    HRESULT STDMETHODCALLTYPE GetEffectId(GUID* id) noexcept override;
    HRESULT STDMETHODCALLTYPE GetNamedPropertyMapping(LPCWSTR name, UINT* index, awge::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept override;
    HRESULT STDMETHODCALLTYPE GetPropertyCount(UINT* count) noexcept override;
    HRESULT STDMETHODCALLTYPE GetProperty(UINT index, winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>** value) noexcept override;
    HRESULT STDMETHODCALLTYPE GetSource(UINT index, awge::IGraphicsEffectSource** source) noexcept override;
    HRESULT STDMETHODCALLTYPE GetSourceCount(UINT* count) noexcept override;

    // IGraphicsEffect
    winrt::hstring Name();
    void Name(winrt::hstring name);

    wge::IGraphicsEffectSource Source{nullptr};
    D2D1_BORDER_EDGE_MODE ExtendX = D2D1_BORDER_EDGE_MODE_WRAP;
    D2D1_BORDER_EDGE_MODE ExtendY = D2D1_BORDER_EDGE_MODE_WRAP;
private:
    winrt::hstring m_name = L"BorderEffect";
};

////////////////////////////////////////////////////////////////////////////////
// BorderEffect.cpp
HRESULT BorderEffect::GetEffectId(GUID* id) noexcept
{
    if (!id)
    {
        return E_INVALIDARG;
    }

    *id = CLSID_D2D1Border;
    return S_OK;
}

HRESULT BorderEffect::GetNamedPropertyMapping(LPCWSTR name, UINT* index, awge::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept
{
    if (!index || !mapping)
    {
        return E_INVALIDARG;
    }

    const std::wstring_view nameView(name);
    if (nameView == L"ExtendX")
    {
        *index = D2D1_BORDER_PROP_EDGE_MODE_X;
        *mapping = awge::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;

        return S_OK;
    }

    if (nameView == L"ExtendY")
    {
        *index = D2D1_BORDER_PROP_EDGE_MODE_Y;
        *mapping = awge::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;

        return S_OK;
    }

    return E_INVALIDARG;
}

HRESULT BorderEffect::GetPropertyCount(UINT* count) noexcept
{
    if (!count)
    {
        return E_INVALIDARG;
    }

    *count = 2;
    return S_OK;
}

HRESULT BorderEffect::GetProperty(UINT index, winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>** value) noexcept try
{
    if (!value)
    {
        return E_INVALIDARG;
    }

    switch (index)
    {
        case D2D1_BORDER_PROP_EDGE_MODE_X:
            *value = wf::PropertyValue::CreateUInt32((UINT32)ExtendX).as<winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>>().detach();
            break;

        case D2D1_BORDER_PROP_EDGE_MODE_Y:
            *value = wf::PropertyValue::CreateUInt32((UINT32)ExtendY).as<winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>>().detach();
            break;

        default:
            return E_BOUNDS;
    }

    return S_OK;
}
catch (...)
{
    return winrt::to_hresult();
}

HRESULT BorderEffect::GetSource(UINT index, awge::IGraphicsEffectSource** source) noexcept
{
    if (!source)
    {
        return E_INVALIDARG;
    }

    if (index == 0 && Source)
    {
        winrt::copy_to_abi(Source, *reinterpret_cast<void**>(source));
        return S_OK;
    }

    return E_BOUNDS;
}

HRESULT BorderEffect::GetSourceCount(UINT* count) noexcept
{
    if (!count)
    {
        return E_INVALIDARG;
    }

    *count = 1;
    return S_OK;
}

winrt::hstring BorderEffect::Name()
{
    return m_name;
}

void BorderEffect::Name(winrt::hstring name)
{
    m_name = name;
}

////////////////////////////////////////////////////////////////////////////////
// GaussianBlurEffect.h
struct GaussianBlurEffect : winrt::implements<GaussianBlurEffect, wge::IGraphicsEffect, wge::IGraphicsEffectSource, awge::IGraphicsEffectD2D1Interop>
{
public:
    // IGraphicsEffectD2D1Interop
    HRESULT STDMETHODCALLTYPE GetEffectId(GUID* id) noexcept override;
    HRESULT STDMETHODCALLTYPE GetNamedPropertyMapping(LPCWSTR name, UINT* index, awge::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept override;
    HRESULT STDMETHODCALLTYPE GetPropertyCount(UINT* count) noexcept override;
    HRESULT STDMETHODCALLTYPE GetProperty(UINT index, winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>** value) noexcept override;
    HRESULT STDMETHODCALLTYPE GetSource(UINT index, awge::IGraphicsEffectSource** source) noexcept override;
    HRESULT STDMETHODCALLTYPE GetSourceCount(UINT* count) noexcept override;

    // IGraphicsEffect
    winrt::hstring Name();
    void Name(winrt::hstring name);

    wge::IGraphicsEffectSource Source;

    float BlurAmount = 3.0f;
    MY_D2D1_GAUSSIANBLUR_OPTIMIZATION Optimization = MY_D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED;
    D2D1_BORDER_MODE BorderMode = D2D1_BORDER_MODE_SOFT;
private:
    winrt::hstring m_name = L"GaussianBlurEffect";
};

////////////////////////////////////////////////////////////////////////////////
// GaussianBlurEffect.cpp
HRESULT GaussianBlurEffect::GetEffectId(GUID* id) noexcept
{
    if (id == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    *id = CLSID_D2D1GaussianBlur;
    return S_OK;
}

HRESULT GaussianBlurEffect::GetNamedPropertyMapping(LPCWSTR name, UINT* index, awge::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept
{
    if (index == nullptr || mapping == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    const std::wstring_view nameView(name);
    if (nameView == L"BlurAmount")
    {
        *index = D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION;
        *mapping = awge::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;

        return S_OK;
    }
    else if (nameView == L"Optimization")
    {
        *index = D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION;
        *mapping = awge::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;

        return S_OK;
    }
    else if (nameView == L"BorderMode")
    {
        *index = D2D1_GAUSSIANBLUR_PROP_BORDER_MODE;
        *mapping = awge::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;

        return S_OK;
    }

    return E_INVALIDARG;
}

HRESULT GaussianBlurEffect::GetPropertyCount(UINT* count) noexcept
{
    if (count == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    *count = 3;
    return S_OK;
}

HRESULT GaussianBlurEffect::GetProperty(UINT index, winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>** value) noexcept try
{
    if (value == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    switch (index)
    {
        case D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION:
            *value = wf::PropertyValue::CreateSingle(BlurAmount).as<winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>>().detach();
            break;

        case D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION:
            *value = wf::PropertyValue::CreateUInt32((UINT32)Optimization).as<winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>>().detach();
            break;

        case D2D1_GAUSSIANBLUR_PROP_BORDER_MODE:
            *value = wf::PropertyValue::CreateUInt32((UINT32)BorderMode).as<winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>>().detach();
            break;

        default:
            return E_BOUNDS;
    }

    return S_OK;
}
catch (...)
{
    return winrt::to_hresult();
}

HRESULT GaussianBlurEffect::GetSource(UINT index, awge::IGraphicsEffectSource** source) noexcept
{
    if (source == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    if (index == 0)
    {
        winrt::copy_to_abi(Source, *reinterpret_cast<void**>(source));
        return S_OK;
    }
    else
    {
        return E_BOUNDS;
    }
}

HRESULT GaussianBlurEffect::GetSourceCount(UINT* count) noexcept
{
    if (count == nullptr) [[unlikely]]
    {
        return E_INVALIDARG;
    }

    *count = 1;
    return S_OK;
}

winrt::hstring GaussianBlurEffect::Name()
{
    return m_name;
}

void GaussianBlurEffect::Name(winrt::hstring name)
{
    m_name = name;
}

////////////////////////////////////////////////////////////////////////////////
// ColorMatrixEffect.h
struct ColorMatrixEffect : winrt::implements<ColorMatrixEffect, wge::IGraphicsEffect, wge::IGraphicsEffectSource, awge::IGraphicsEffectD2D1Interop>
{
public:
    // IGraphicsEffectD2D1Interop
    HRESULT STDMETHODCALLTYPE GetEffectId(GUID* id) noexcept override;
    HRESULT STDMETHODCALLTYPE GetNamedPropertyMapping(LPCWSTR name, UINT* index, awge::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept override;
    HRESULT STDMETHODCALLTYPE GetPropertyCount(UINT* count) noexcept override;
    HRESULT STDMETHODCALLTYPE GetProperty(UINT index, winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>** value) noexcept override;
    HRESULT STDMETHODCALLTYPE GetSource(UINT index, awge::IGraphicsEffectSource** source) noexcept override;
    HRESULT STDMETHODCALLTYPE GetSourceCount(UINT* count) noexcept override;

    // IGraphicsEffect
    winrt::hstring Name();
    void Name(winrt::hstring name);

    wge::IGraphicsEffectSource Source{nullptr};

    // D2D1_MATRIX_5X4_F: 5 rows x 4 columns (20 floats), initialized to identity.
    float Matrix[20] = {
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1,
        0, 0, 0, 0,
    };

    uint32_t AlphaMode = D2D1_COLORMATRIX_ALPHA_MODE_PREMULTIPLIED;
    bool ClampOutput = false;
private:
    winrt::hstring m_name = L"ColorMatrixEffect";
};

////////////////////////////////////////////////////////////////////////////////
// ColorMatrixEffect.cpp
HRESULT ColorMatrixEffect::GetEffectId(GUID* id) noexcept
{
    if (!id)
    {
        return E_INVALIDARG;
    }

    *id = CLSID_D2D1ColorMatrix;
    return S_OK;
}

HRESULT ColorMatrixEffect::GetNamedPropertyMapping(LPCWSTR name, UINT* index, awge::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept
{
    if (!index || !mapping)
    {
        return E_INVALIDARG;
    }

    const std::wstring_view nameView(name);
    if (nameView == L"ColorMatrix")
    {
        *index = D2D1_COLORMATRIX_PROP_COLOR_MATRIX;
        *mapping = awge::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;

        return S_OK;
    }

    if (nameView == L"AlphaMode")
    {
        *index = D2D1_COLORMATRIX_PROP_ALPHA_MODE;
        *mapping = awge::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;

        return S_OK;
    }

    if (nameView == L"ClampOutput")
    {
        *index = D2D1_COLORMATRIX_PROP_CLAMP_OUTPUT;
        *mapping = awge::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;

        return S_OK;
    }

    return E_INVALIDARG;
}

HRESULT ColorMatrixEffect::GetPropertyCount(UINT* count) noexcept
{
    if (!count)
    {
        return E_INVALIDARG;
    }

    *count = 3;
    return S_OK;
}

HRESULT ColorMatrixEffect::GetProperty(UINT index, winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>** value) noexcept try
{
    if (!value)
    {
        return E_INVALIDARG;
    }

    switch (index)
    {
        case D2D1_COLORMATRIX_PROP_COLOR_MATRIX:
            *value = wf::PropertyValue::CreateSingleArray(
                winrt::array_view<const float>(Matrix, Matrix + 20)
            ).as<winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>>().detach();
            break;

        case D2D1_COLORMATRIX_PROP_ALPHA_MODE:
            *value = wf::PropertyValue::CreateUInt32(AlphaMode).as<winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>>().detach();
            break;

        case D2D1_COLORMATRIX_PROP_CLAMP_OUTPUT:
            *value = wf::PropertyValue::CreateBoolean(ClampOutput).as<winrt::impl::abi_t<winrt::Windows::Foundation::IPropertyValue>>().detach();
            break;

        default:
            return E_BOUNDS;
    }

    return S_OK;
}
catch (...)
{
    return winrt::to_hresult();
}

HRESULT ColorMatrixEffect::GetSource(UINT index, awge::IGraphicsEffectSource** source) noexcept
{
    if (!source)
    {
        return E_INVALIDARG;
    }

    if (index == 0 && Source)
    {
        winrt::copy_to_abi(Source, *reinterpret_cast<void**>(source));
        return S_OK;
    }

    return E_BOUNDS;
}

HRESULT ColorMatrixEffect::GetSourceCount(UINT* count) noexcept
{
    if (!count)
    {
        return E_INVALIDARG;
    }

    *count = 1;
    return S_OK;
}

winrt::hstring ColorMatrixEffect::Name()
{
    return m_name;
}

void ColorMatrixEffect::Name(winrt::hstring name)
{
    m_name = name;
}

////////////////////////////////////////////////////////////////////////////////
// XamlBlurBrush.cpp
XamlBlurBrush::XamlBlurBrush(UIElement element,
                             float blurAmount,
                             winrt::Windows::UI::Color tint,
                             std::optional<uint8_t> tintOpacity,
                             winrt::hstring tintThemeResourceKey,
                             std::optional<float> tintLuminosityOpacity,
                             std::optional<float> tintSaturation,
                             std::optional<float> noiseOpacity,
                             std::optional<float> noiseDensity,
                             std::optional<winrt::Windows::UI::Color> fallbackColor,
                             winrt::hstring fallbackThemeResourceKey) :
    m_compositor(wuxh::ElementCompositionPreview::GetElementVisual(element)
                     .Compositor()),
    m_blurAmount(blurAmount),
    m_tint(tint),
    m_tintOpacity(tintOpacity),
    m_tintThemeResourceKey(std::move(tintThemeResourceKey)),
    m_tintLuminosityOpacity(tintLuminosityOpacity),
    m_tintSaturation(tintSaturation),
    m_noiseOpacity(noiseOpacity),
    m_noiseDensity(noiseDensity),
    m_fallbackColor(fallbackColor),
    m_fallbackThemeResourceKey(std::move(fallbackThemeResourceKey))
{
    auto fe = element.try_as<FrameworkElement>();

    auto createProxy = [&](winrt::hstring const& themeResourceKey)
        -> Media::SolidColorBrush
    {
        if (!fe)
        {
            return nullptr;
        }
        std::wstring xaml =
            L"<SolidColorBrush"
            L" xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/"
            L"presentation\""
            L" Color=\"{ThemeResource " +
            std::wstring(themeResourceKey) + L"}\"/>";
        try
        {
            return Markup::XamlReader::Load(winrt::hstring(xaml))
                .try_as<Media::SolidColorBrush>();
        }
        catch (winrt::hresult_error const& ex)
        {
            Wh_Log(L"Failed to create proxy brush: %08X", ex.code());
            return nullptr;
        }
    };

    static std::atomic<uint64_t> s_proxyCounter{0};

    if (!m_tintThemeResourceKey.empty())
    {
        if (auto proxyBrush = createProxy(m_tintThemeResourceKey))
        {
            auto proxyKey = winrt::hstring(
                L"__WhBlurProxy_" +
                std::to_wstring(++s_proxyCounter));
            fe.Resources().Insert(
                winrt::box_value(proxyKey), proxyBrush);
            m_proxyBrush = proxyBrush;
            m_weakProxyElement = winrt::make_weak(fe);
            m_proxyKey = proxyKey;
            Wh_Log(L"Tint proxy brush for %s inserted with key %s",
                   m_tintThemeResourceKey.c_str(),
                   proxyKey.c_str());
        }

        if (m_proxyBrush)
        {
            m_proxyBrush.RegisterPropertyChangedCallback(
                Media::SolidColorBrush::ColorProperty(),
                [weakThis = get_weak()](auto&&, auto&&)
                {
                    if (auto self = weakThis.get())
                    {
                        Wh_Log(L"Tint theme color changed");
                        self->RefreshBrush();
                    }
                });
        }
    }

    if (!m_fallbackThemeResourceKey.empty())
    {
        if (auto proxyBrush = createProxy(m_fallbackThemeResourceKey))
        {
            auto proxyKey = winrt::hstring(
                L"__WhBlurFallbackProxy_" +
                std::to_wstring(++s_proxyCounter));
            fe.Resources().Insert(
                winrt::box_value(proxyKey), proxyBrush);
            m_fallbackProxyBrush = proxyBrush;
            if (!m_weakProxyElement.get())
            {
                m_weakProxyElement = winrt::make_weak(fe);
            }
            m_fallbackProxyKey = proxyKey;
            Wh_Log(L"Fallback proxy brush for %s inserted with key %s",
                   m_fallbackThemeResourceKey.c_str(),
                   proxyKey.c_str());
        }

        if (m_fallbackProxyBrush)
        {
            m_fallbackProxyBrush.RegisterPropertyChangedCallback(
                Media::SolidColorBrush::ColorProperty(),
                [weakThis = get_weak()](auto&&, auto&&)
                {
                    if (auto self = weakThis.get())
                    {
                        Wh_Log(L"Fallback theme color changed");
                        self->RefreshBrush();
                    }
                });
        }
    }

    if (m_fallbackColor || !m_fallbackThemeResourceKey.empty())
    {
        m_dispatcher =
            winrt::Windows::System::DispatcherQueue::GetForCurrentThread();

        try
        {
            m_uiSettings = winrt::Windows::UI::ViewManagement::UISettings();
            auto dispatcher = m_dispatcher;
            m_advancedEffectsEnabledChangedToken =
                m_uiSettings.AdvancedEffectsEnabledChanged(
                    [weakThis = get_weak(), dispatcher](auto&&, auto&&)
                    {
                        dispatcher.TryEnqueue([weakThis]
                        {
                            if (auto self = weakThis.get())
                            {
                                Wh_Log(L"AdvancedEffectsEnabled changed");
                                self->RefreshBrush();
                            }
                        });
                    });
            m_energySaverStatusChangedToken =
                winrt::Windows::System::Power::PowerManager::
                    EnergySaverStatusChanged(
                        [weakThis = get_weak(), dispatcher](auto&&, auto&&)
                        {
                            dispatcher.TryEnqueue([weakThis]
                            {
                                if (auto self = weakThis.get())
                                {
                                    Wh_Log(L"EnergySaverStatus changed");
                                    self->RefreshBrush();
                                }
                            });
                        });
        }
        catch (winrt::hresult_error const& ex)
        {
            Wh_Log(L"Failed to register fallback state listeners: %08X",
                   ex.code());
        }

        // Watch HKLM\SYSTEM\CurrentControlSet\Control\Power for changes to
        // EnergySaverState. On Windows 11 24H2+ neither the WinRT
        // PowerManager.EnergySaverStatus property nor the Win32
        // GetSystemPowerStatus.SystemStatusFlag flag reliably reflects the
        // "Always use energy saver" setting; the registry value is the only
        // signal that updates in that case. The wait callback re-arms the
        // notification and posts a brush refresh on the UI thread.
        LONG regStatus = RegOpenKeyExW(
            HKEY_LOCAL_MACHINE,
            L"SYSTEM\\CurrentControlSet\\Control\\Power", 0, KEY_NOTIFY,
            &m_powerKey);
        if (regStatus == ERROR_SUCCESS)
        {
            m_regNotifyEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            if (m_regNotifyEvent)
            {
                regStatus = RegNotifyChangeKeyValue(m_powerKey, FALSE,
                                                   REG_NOTIFY_CHANGE_LAST_SET,
                                                   m_regNotifyEvent, TRUE);
                if (regStatus == ERROR_SUCCESS)
                {
                    if (!RegisterWaitForSingleObject(
                            &m_regWaitHandle, m_regNotifyEvent,
                            OnEnergySaverRegistryChanged, this, INFINITE,
                            WT_EXECUTEINWAITTHREAD))
                    {
                        Wh_Log(L"RegisterWaitForSingleObject failed: %lu",
                               GetLastError());
                        m_regWaitHandle = nullptr;
                    }
                }
                else
                {
                    Wh_Log(L"RegNotifyChangeKeyValue failed: %ld", regStatus);
                    CloseHandle(m_regNotifyEvent);
                    m_regNotifyEvent = nullptr;
                    RegCloseKey(m_powerKey);
                    m_powerKey = nullptr;
                }
            }
            else
            {
                Wh_Log(L"CreateEvent failed: %lu", GetLastError());
                RegCloseKey(m_powerKey);
                m_powerKey = nullptr;
            }
        }
        else
        {
            Wh_Log(L"RegOpenKeyEx for Power key failed: %ld", regStatus);
        }
    }
}

void CALLBACK XamlBlurBrush::OnEnergySaverRegistryChanged(PVOID context,
                                                          BOOLEAN)
{
    auto* self = static_cast<XamlBlurBrush*>(context);

    // Re-arm before dispatching so a rapid second change isn't dropped.
    if (self->m_powerKey && self->m_regNotifyEvent)
    {
        RegNotifyChangeKeyValue(self->m_powerKey, FALSE,
                                REG_NOTIFY_CHANGE_LAST_SET,
                                self->m_regNotifyEvent, TRUE);
    }

    if (self->m_dispatcher)
    {
        auto weakThis = self->get_weak();
        self->m_dispatcher.TryEnqueue([weakThis]
        {
            if (auto strongThis = weakThis.get())
            {
                Wh_Log(L"Power registry key changed, refreshing brush");
                strongThis->RefreshBrush();
            }
        });
    }
}

XamlBlurBrush::~XamlBlurBrush()
{
    // Tear down the registry watch first so no more callbacks can fire while
    // we close the underlying handles.
    if (m_regWaitHandle)
    {
        UnregisterWaitEx(m_regWaitHandle, INVALID_HANDLE_VALUE);
        m_regWaitHandle = nullptr;
    }
    if (m_regNotifyEvent)
    {
        CloseHandle(m_regNotifyEvent);
        m_regNotifyEvent = nullptr;
    }
    if (m_powerKey)
    {
        RegCloseKey(m_powerKey);
        m_powerKey = nullptr;
    }

    if (m_uiSettings && m_advancedEffectsEnabledChangedToken.value)
    {
        try
        {
            m_uiSettings.AdvancedEffectsEnabledChanged(
                m_advancedEffectsEnabledChangedToken);
        }
        catch (...)
        {
            Wh_Log(L"Error %08X", winrt::to_hresult());
        }
    }

    if (m_energySaverStatusChangedToken.value)
    {
        try
        {
            winrt::Windows::System::Power::PowerManager::
                EnergySaverStatusChanged(m_energySaverStatusChangedToken);
        }
        catch (...)
        {
            Wh_Log(L"Error %08X", winrt::to_hresult());
        }
    }

    if (auto element = m_weakProxyElement.get())
    {
        try
        {
            if (!m_proxyKey.empty())
            {
                element.Resources().Remove(winrt::box_value(m_proxyKey));
            }
            if (!m_fallbackProxyKey.empty())
            {
                element.Resources().Remove(
                    winrt::box_value(m_fallbackProxyKey));
            }
        }
        catch (...)
        {
            HRESULT hr = winrt::to_hresult();
            Wh_Log(L"Error %08X", hr);
        }
    }
}

void XamlBlurBrush::OnConnected()
{
    if (!CompositionBrush())
    {
        RefreshThemeTint();
        RefreshFallbackColor();

        CompositionBrush(ShouldUseFallback() ? CreateFallbackBrush()
                                             : CreateEffectBrush());
    }
}

wuc::CompositionBrush XamlBlurBrush::CreateFallbackBrush()
{
    return m_compositor.CreateColorBrush(m_fallbackColor.value_or(m_tint));
}

wuc::CompositionBrush XamlBlurBrush::CreateEffectBrush()
{
    auto backdropBrush = m_compositor.CreateBackdropBrush();

    // Rec. 709 luma coefficients, used for saturation and luminosity.
    constexpr float kLumaR = 0.2126f;
    constexpr float kLumaG = 0.7152f;
    constexpr float kLumaB = 0.0722f;

    // 1. Blur
    auto blurEffect = winrt::make_self<GaussianBlurEffect>();
    blurEffect->Source = wuc::CompositionEffectSourceParameter(L"backdrop");
    blurEffect->BlurAmount = m_blurAmount;
    blurEffect->Name(L"BlurEffect");

    wge::IGraphicsEffectSource topOfStack = *blurEffect;

    // 2. Saturation (optional)
    if (m_tintSaturation && *m_tintSaturation != 1.0f)
    {
        float s = std::max(*m_tintSaturation, 0.0f);
        float invS = 1.0f - s;

        auto satMatrix = winrt::make_self<ColorMatrixEffect>();
        satMatrix->Source = topOfStack;

        // Standard saturation matrix: lerp between luminance and identity.
        auto& m = satMatrix->Matrix;
        m[0]  = invS * kLumaR + s; m[1]  = invS * kLumaR;     m[2]  = invS * kLumaR;     m[3]  = 0.0f;
        m[4]  = invS * kLumaG;     m[5]  = invS * kLumaG + s; m[6]  = invS * kLumaG;     m[7]  = 0.0f;
        m[8]  = invS * kLumaB;     m[9]  = invS * kLumaB;     m[10] = invS * kLumaB + s; m[11] = 0.0f;
        m[12] = 0.0f;              m[13] = 0.0f;              m[14] = 0.0f;              m[15] = 1.0f;

        satMatrix->Name(L"SaturationEffect");
        topOfStack = *satMatrix;
    }

    // 3. Luminosity (optional) - shifts pixel luminance towards the tint's
    // luminance, blended by the opacity factor.
    if (m_tintLuminosityOpacity && *m_tintLuminosityOpacity > 0.0f)
    {
        float op = std::clamp(*m_tintLuminosityOpacity, 0.0f, 1.0f);

        float tintLum = (m_tint.R / 255.0f) * kLumaR +
                        (m_tint.G / 255.0f) * kLumaG +
                        (m_tint.B / 255.0f) * kLumaB;

        auto lumMatrix = winrt::make_self<ColorMatrixEffect>();
        lumMatrix->Source = topOfStack;

        auto& m = lumMatrix->Matrix;
        m[0]  = 1.0f - (kLumaR * op); m[1]  = -(kLumaR * op);       m[2]  = -(kLumaR * op);       m[3]  = 0.0f;
        m[4]  = -(kLumaG * op);       m[5]  = 1.0f - (kLumaG * op); m[6]  = -(kLumaG * op);       m[7]  = 0.0f;
        m[8]  = -(kLumaB * op);       m[9]  = -(kLumaB * op);       m[10] = 1.0f - (kLumaB * op); m[11] = 0.0f;
        m[12] = 0.0f;                 m[13] = 0.0f;                 m[14] = 0.0f;                 m[15] = 1.0f;
        m[16] = tintLum * op;         m[17] = tintLum * op;         m[18] = tintLum * op;         m[19] = 0.0f;

        lumMatrix->Name(L"LuminosityBlend");
        topOfStack = *lumMatrix;
    }

    // 4. Noise overlay (optional) - procedural tiled noise with adjustable
    // density and opacity.
    wuc::CompositionSurfaceBrush noiseBrush{nullptr};
    if (m_noiseOpacity && *m_noiseOpacity > 0.0f)
    {
        float density = m_noiseDensity.value_or(1.0f);

        auto stream = CreateNoiseStream(density);
        auto surface =
            Media::LoadedImageSurface::StartLoadFromStream(stream);
        noiseBrush = m_compositor.CreateSurfaceBrush(surface);
        noiseBrush.Stretch(wuc::CompositionStretch::None);

        // Tile via border effect (wrap mode).
        auto borderEffect = winrt::make_self<BorderEffect>();
        borderEffect->Source =
            wuc::CompositionEffectSourceParameter(L"NoiseSource");

        // Scale all channels by opacity for premultiplied blending.
        float nOp = std::clamp(*m_noiseOpacity, 0.0f, 1.0f);

        auto opacityEffect = winrt::make_self<ColorMatrixEffect>();
        opacityEffect->Source = *borderEffect;
        // Matrix: Scale all channels by opacity (for premultiplied blending).
        opacityEffect->Matrix[0] = nOp;
        opacityEffect->Matrix[5] = nOp;
        opacityEffect->Matrix[10] = nOp;
        opacityEffect->Matrix[15] = nOp;
        opacityEffect->Name(L"NoiseOpacityEffect");

        // Composite noise over the current stack.
        auto noiseComposite = winrt::make_self<CompositeEffect>();
        noiseComposite->Mode = D2D1_COMPOSITE_MODE_SOURCE_OVER;
        noiseComposite->Sources.push_back(topOfStack);
        noiseComposite->Sources.push_back(*opacityEffect);
        noiseComposite->Name(L"NoiseComposite");
        topOfStack = *noiseComposite;
    }

    // 5. Tint (flood color composited over the stack).
    auto floodEffect = winrt::make_self<FloodEffect>();
    floodEffect->Color = m_tint;
    floodEffect->Name(L"FloodEffect");

    auto compositeEffect = winrt::make_self<CompositeEffect>();
    compositeEffect->Mode = D2D1_COMPOSITE_MODE_SOURCE_OVER;
    compositeEffect->Sources.push_back(topOfStack);
    compositeEffect->Sources.push_back(*floodEffect);

    auto factory = m_compositor.CreateEffectFactory(*compositeEffect);
    auto brush = factory.CreateBrush();

    brush.SetSourceParameter(L"backdrop", backdropBrush);

    // Bind the noise brush if we created one.
    if (noiseBrush)
    {
        brush.SetSourceParameter(L"NoiseSource", noiseBrush);
    }

    return brush;
}

void XamlBlurBrush::OnDisconnected()
{
    if (const auto brush = CompositionBrush())
    {
        brush.Close();
        CompositionBrush(nullptr);
    }
}

void XamlBlurBrush::RefreshThemeTint()
{
    if (!m_proxyBrush)
    {
        return;
    }

    m_tint = m_proxyBrush.Color();
    if (m_tintOpacity)
    {
        m_tint.A = *m_tintOpacity;
    }
}

void XamlBlurBrush::RefreshFallbackColor()
{
    if (!m_fallbackProxyBrush)
    {
        return;
    }

    m_fallbackColor = m_fallbackProxyBrush.Color();
}

bool XamlBlurBrush::ShouldUseFallback() const
{
    if (!m_fallbackColor && m_fallbackThemeResourceKey.empty())
    {
        return false;
    }

    // The HKLM\SYSTEM\CurrentControlSet\Control\Power\EnergySaverState value
    // is the only signal that consistently reflects "Always use energy saver"
    // on Windows 11 24H2+; the WinRT and Win32 power-status APIs can stay
    // stuck in the off state on those builds. 1 = enabled, 2 = disabled.
    bool energySaverActive = false;
    HKEY key{};
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SYSTEM\\CurrentControlSet\\Control\\Power", 0,
                      KEY_QUERY_VALUE, &key) == ERROR_SUCCESS)
    {
        DWORD value = 0;
        DWORD type = 0;
        DWORD size = sizeof(value);
        if (RegQueryValueExW(key, L"EnergySaverState", nullptr, &type,
                             reinterpret_cast<LPBYTE>(&value),
                             &size) == ERROR_SUCCESS &&
            type == REG_DWORD)
        {
            energySaverActive = (value == 1);
        }
        RegCloseKey(key);
    }

    // Backup for older Windows where the registry value above isn't populated.
    if (!energySaverActive)
    {
        SYSTEM_POWER_STATUS powerStatus{};
        if (GetSystemPowerStatus(&powerStatus) &&
            powerStatus.SystemStatusFlag != 0)
        {
            energySaverActive = true;
        }
    }

    bool advancedEffectsOff = false;
    if (m_uiSettings)
    {
        try
        {
            advancedEffectsOff = !m_uiSettings.AdvancedEffectsEnabled();
        }
        catch (...)
        {
            Wh_Log(L"AdvancedEffectsEnabled query failed: %08X",
                   winrt::to_hresult());
        }
    }

    return energySaverActive || advancedEffectsOff;
}

void XamlBlurBrush::RefreshBrush()
{
    if (const auto brush = CompositionBrush())
    {
        brush.Close();
        CompositionBrush(nullptr);
        OnConnected();
    }
}


// ---------------------------------------------------------------------------
// 本 mod 集成层：解析 <WindhawkBlur .../> 并创建刷子
// ---------------------------------------------------------------------------
namespace {

bool ParseBlurColor(std::wstring_view text, winrt::Windows::UI::Color& outColor) {
    std::wstring value(TrimString(text));
    if (!value.empty() && value[0] == L'#') {
        value = value.substr(1);
    }
    if (value.size() != 6 && value.size() != 8) {
        return false;
    }
    try {
        auto number = std::stoul(value, nullptr, 16);
        uint8_t a = value.size() == 8 ? static_cast<uint8_t>(HIBYTE(HIWORD(number))) : 255;
        uint8_t r = static_cast<uint8_t>(LOBYTE(HIWORD(number)));
        uint8_t g = static_cast<uint8_t>(HIBYTE(LOWORD(number)));
        uint8_t b = static_cast<uint8_t>(LOBYTE(LOWORD(number)));
        outColor = winrt::Windows::UI::Color{a, r, g, b};
        return true;
    } catch (...) {
        return false;
    }
}

bool ParseBlurFloat(std::wstring_view text, float& outValue) {
    try {
        outValue = std::stof(std::wstring(TrimStringView(text)));
        return true;
    } catch (...) {
        return false;
    }
}

}  // namespace

// 判断一个样式值是否是 WindhawkBlur 语法（供样式引擎快速判断）
bool IsWindhawkBlurValue(std::wstring_view value) {
    std::wstring_view trimmed = TrimStringView(value);
    return StartsWith(trimmed, L"<WindhawkBlur ");
}

// 解析 <WindhawkBlur BlurAmount=".." TintColor="#AARRGGBB" TintOpacity=".."
// TintLuminosityOpacity=".." TintSaturation=".." NoiseOpacity=".."
// NoiseDensity=".." FallbackColor="#AARRGGBB" />
bool ParseWindhawkBlurParams(std::wstring_view value,
                             XamlBlurBrushParams& params) {
    constexpr std::wstring_view kPrefix = L"<WindhawkBlur ";
    constexpr std::wstring_view kSuffix = L"/>";

    std::wstring_view trimmed = TrimStringView(value);
    STYLE_LOG(L"[Blur] Parse: value=<<%s>> len=%zu", std::wstring(trimmed).c_str(), trimmed.size());
    if (!StartsWith(trimmed, kPrefix) || !trimmed.ends_with(kSuffix)) {
        STYLE_LOG(L"[Blur] Parse: prefix=%d suffix=%d", StartsWith(trimmed, kPrefix) ? 1 : 0, trimmed.ends_with(kSuffix) ? 1 : 0);
        return false;
    }

    trimmed = TrimStringView(trimmed.substr(
        kPrefix.size(), trimmed.size() - kPrefix.size() - kSuffix.size()));

    params = XamlBlurBrushParams{};
    params.blurAmount = 0.0f;
    params.tint = winrt::Windows::UI::Color{0, 0, 0, 0};

    std::optional<float> tintOpacity;
    std::optional<float> tintLuminosityOpacity;
    std::optional<float> tintSaturation;
    std::optional<float> noiseOpacity;
    std::optional<float> noiseDensity;

    for (const auto& token : SplitString(trimmed, L' ')) {
        auto equalsPos = token.find(L"=\"");
        STYLE_LOG(L"[Blur] token=%s eqpos=%zu", token.c_str(), equalsPos);
        if (equalsPos == std::wstring::npos || token.back() != L'"') {
            STYLE_LOG(L"[Blur] 无法解析参数: %s", token.c_str());
            return false;
        }

        std::wstring key = token.substr(0, equalsPos);
        std::wstring_view val = TrimStringView(
            token.substr(equalsPos + 2, token.size() - equalsPos - 3));

        if (key == L"BlurAmount") {
            if (!ParseBlurFloat(val, params.blurAmount)) {
                return false;
            }
        } else if (key == L"TintColor") {
            if (!ParseBlurColor(val, params.tint)) {
                return false;
            }
        } else if (key == L"TintOpacity") {
            float v = 0.0f;
                STYLE_LOG(L"[Blur] TintOpacity 解析失败: %s", std::wstring(val).c_str());
            if (!ParseBlurFloat(val, v)) {
                return false;
            }
            tintOpacity = v;
        } else if (key == L"TintLuminosityOpacity") {
            float v = 0.0f;
            if (!ParseBlurFloat(val, v)) {
                return false;
            }
            tintLuminosityOpacity = v;
        } else if (key == L"TintSaturation") {
            float v = 0.0f;
            if (!ParseBlurFloat(val, v)) {
                return false;
            }
            tintSaturation = v;
        } else if (key == L"NoiseOpacity") {
            float v = 0.0f;
            if (!ParseBlurFloat(val, v)) {
                return false;
            }
            noiseOpacity = v;
        } else if (key == L"NoiseDensity") {
            float v = 0.0f;
            if (!ParseBlurFloat(val, v)) {
                return false;
            }
            noiseDensity = v;
        } else if (key == L"FallbackColor") {
            winrt::Windows::UI::Color color{};
            if (!ParseBlurColor(val, color)) {
                return false;
            }
            params.fallbackColor = color;
        } else {
            STYLE_LOG(L"[Blur] 不支持的属性: %s", key.c_str());
            return false;
        }
    }

    if (tintOpacity) {
        float opacity = std::clamp(*tintOpacity, 0.0f, 1.0f);
        params.tint.A = static_cast<uint8_t>(opacity * 255.0f);
        params.tintOpacity = params.tint.A;
    }
    params.tintLuminosityOpacity = tintLuminosityOpacity;
    params.tintSaturation = tintSaturation;
    params.noiseOpacity = noiseOpacity;
    params.noiseDensity = noiseDensity;

    return true;
}

// 创建 WindhawkBlur 刷子；成功时 out 为 XamlBlurBrush 对象
bool CreateWindhawkBlurBrush(FrameworkElement const& element,
                             std::wstring_view value,
                             WinRtInspectable& out) {
    XamlBlurBrushParams params{};
    if (!ParseWindhawkBlurParams(value, params)) {
        STYLE_LOG(L"[Blur] 参数解析失败: %s", std::wstring(value).c_str());
        return false;
    }

    auto uiElement = element.try_as<UIElement>();
    if (!uiElement) {
        STYLE_LOG(L"[Blur] 目标元素不是 UIElement");
        return false;
    }

    try {
        out = winrt::make<XamlBlurBrush>(
            uiElement, params.blurAmount, params.tint, params.tintOpacity,
            winrt::hstring(params.tintThemeResourceKey),
            params.tintLuminosityOpacity, params.tintSaturation,
            params.noiseOpacity, params.noiseDensity, params.fallbackColor,
            winrt::hstring(params.fallbackThemeResourceKey));
        return out != nullptr;
    } catch (winrt::hresult_error const& ex) {
        STYLE_LOG(L"[Blur] 创建刷子失败: %08X %s", ex.code(),
                  ex.message().c_str());
        return false;
    } catch (...) {
        STYLE_LOG(L"[Blur] 创建刷子失败(未知异常)");
        return false;
    }
}

// ===========================================================================
// 片段 9/10：src/style-engine.inc
// ===========================================================================
// ---------------------------------------------------------------------------
// style-engine.inc - 样式应用引擎
//
// 职责：
//   1. 把「主题预设 + 设置里的自定义样式」解析成规则表；
//   2. 在 XAML 元素加入视觉树时，用选择器匹配规则并 SetValue 应用样式；
//   3. 记录被修改属性的原值，元素移除 / 设置变更 / 禁用 mod 时恢复；
//   4. 应用资源变量（覆盖任务栏 XAML 资源）。
// ---------------------------------------------------------------------------
namespace {

// 一条样式规则（带可选视觉状态名；为空表示基础样式，任何状态都应用）
struct EngineStyle {
    Selector::StyleRule rule;
    std::wstring visualStateName;
};

// 一条规则：若干目标选择器 + 若干样式（来自一个 target 设置项或主题条目）。
// visualStateGroup 非空时，@State 样式只在该视觉状态组当前状态匹配时生效。
struct EngineRule {
    std::vector<Selector::Target> targets;
    std::vector<EngineStyle> styles;
    std::wstring visualStateGroup;
    // -1 = 所有任务栏；0 = 仅主屏任务栏；1 = 仅副屏任务栏
    int taskbarScope = -1;
};

// 已应用的属性，用于恢复原值
struct AppliedProperty {
    DependencyProperty property{nullptr};
    WinRtInspectable originalValue{nullptr};
    bool hadLocalValue = false;
};

// 已订阅的视觉状态组（用于状态变化时重新计算 hover/pressed 等样式）
struct VisualStateSubscription {
    VisualStateGroup group{nullptr};
    winrt::event_token token{};
    std::wstring lastStateName;
};

// 每个被改过的元素的状态（按 XAML 诊断句柄索引，线程内）
struct ElementState {
    winrt::weak_ref<FrameworkElement> element{nullptr};
    std::vector<AppliedProperty> applied;
    std::vector<VisualStateSubscription> visualStateSubscriptions;
};

// 已插入的资源变量，用于恢复
struct AppliedResource {
    std::wstring key;
    WinRtInspectable originalValue{nullptr};
    bool existed = false;
};

std::vector<EngineRule> g_engineRules;
std::vector<std::pair<std::wstring, std::wstring>> g_engineStyleConstants;
std::vector<std::wstring> g_engineResourceVariables;

thread_local std::unordered_map<InstanceHandle, ElementState> g_elementStates;
thread_local std::vector<AppliedResource> g_appliedResources;

// 样式值解析缓存：XamlReader 解析较慢，按（类型+属性+值）缓存。
thread_local std::unordered_map<std::wstring, Selector::ResolvedValue> g_resolveCache;
thread_local std::unordered_set<std::wstring> g_failedResolveKeys;
bool g_visualStateWarningLogged = false;
// 当前线程对应的任务栏类型：0 = 主屏/未知，1 = 副屏（Shell_SecondaryTrayWnd）
thread_local int g_currentTaskbarScope = 0;

// 防止视觉状态变化回调里重新应用样式时递归触发状态变化
thread_local bool g_reapplyingElement = false;

// 视觉状态轮询兜底：某些父级视觉状态组的 CurrentStateChanged 事件在任务栏里
// 不一定可靠触发（实测 hover 时事件未回调），因此用 DispatcherQueue 定时器
// 轮询当前状态名，发现变化即重算该元素样式。
thread_local winrt::Windows::System::DispatcherQueueTimer g_visualStatePollTimer{nullptr};
thread_local winrt::event_token g_visualStatePollToken{};
thread_local bool g_visualStatePollFailing = false;

// ---- 样式常量替换（与原生 mod 行为一致：按名字长度优先替换长的）----
std::wstring EngineApplyStyleConstants(std::wstring_view style) {
    std::wstring result;
    size_t lastPos = 0;
    size_t findPos = 0;

    while ((findPos = style.find(L'$', lastPos)) != std::wstring_view::npos) {
        result.append(style.data() + lastPos, findPos - lastPos);

        const std::pair<std::wstring, std::wstring>* constant = nullptr;
        for (const auto& c : g_engineStyleConstants) {
            if (c.first.size() <= style.size() - findPos - 1 &&
                c.first == style.substr(findPos + 1, c.first.size())) {
                constant = &c;
                break;
            }
        }

        if (constant) {
            result += constant->second;
            lastPos = findPos + 1 + constant->first.size();
        } else {
            result += L'$';
            lastPos = findPos + 1;
        }
    }

    result.append(style.data() + lastPos, style.size() - lastPos);
    return result;
}

// 解析一条 "名称=值" 样式常量并加入表（长名字优先，重名后加入者覆盖）
void EngineAddStyleConstant(std::wstring_view entry) {
    if (StartsWith(TrimStringView(entry), L"//")) {
        return;
    }

    auto eqPos = entry.find(L'=');
    if (eqPos == std::wstring_view::npos) {
        STYLE_LOG(L"[Engine] 忽略无等号的样式常量: %.*s", (int)entry.size(), entry.data());
        return;
    }

    std::wstring key(TrimStringView(entry.substr(0, eqPos)));
    std::wstring value(TrimStringView(entry.substr(eqPos + 1)));
    if (key.empty()) {
        return;
    }

    value = EngineApplyStyleConstants(value);

    // 保持按名字长度降序，便于最长匹配；同长度时后出现者在前（覆盖优先）。
    auto insertPos = g_engineStyleConstants.begin();
    while (insertPos != g_engineStyleConstants.end() &&
           insertPos->first.size() >= key.size()) {
        ++insertPos;
    }
    g_engineStyleConstants.insert(insertPos, {std::move(key), std::move(value)});
}

// 解析一条资源变量 "Key=Value" / "Key:=XAML"，先存原始字符串，应用时再解析值。
void EngineAddResourceVariable(std::wstring_view entry) {
    auto trimmed = TrimStringView(entry);
    if (trimmed.empty() || StartsWith(trimmed, L"//")) {
        return;
    }

    auto eqPos = trimmed.find(L'=');
    if (eqPos == std::wstring_view::npos) {
        STYLE_LOG(L"[Engine] 忽略无等号的资源变量: %.*s", (int)trimmed.size(), trimmed.data());
        return;
    }

    std::wstring key(TrimStringView(trimmed.substr(0, eqPos)));
    std::wstring value(TrimStringView(trimmed.substr(eqPos + 1)));
    if (key.empty()) {
        return;
    }

    if (key.find(L'@') != std::wstring::npos) {
        STYLE_LOG(L"[Engine] v1 暂不支持主题感知资源变量: %s", key.c_str());
        return;
    }

    // 记录是否 XAML 值：key 末尾带 ':' 表示 :=
    bool isXaml = false;
    if (!key.empty() && key.back() == L':') {
        isXaml = true;
        key.pop_back();
        key = TrimString(key);
    }

    std::wstring entryText = isXaml ? (key + L":=" + std::wstring(EngineApplyStyleConstants(value)))
                                    : (key + L"=" + std::wstring(EngineApplyStyleConstants(value)));
    g_engineResourceVariables.push_back(std::move(entryText));
    STYLE_LOG(L"[Engine] 资源变量: %s", g_engineResourceVariables.back().c_str());
}

// 提取并移除 target 前缀里的 :primary / :secondary 任务栏范围标记。
// 语法示例：":secondary Taskbar.TaskbarFrame"、":primary > ..." 不允许，直接跟选择器。
void EngineExtractTaskbarScope(std::wstring& target, int& scope) {
    std::wstring trimmed = TrimString(target);
    auto stripPrefix = [&](std::wstring_view prefix) -> bool {
        if (trimmed.size() >= prefix.size() &&
            trimmed.compare(0, prefix.size(), prefix) == 0) {
            trimmed = TrimString(trimmed.substr(prefix.size()));
            target = trimmed;
            return true;
        }
        return false;
    };

    if (stripPrefix(L":secondary")) {
        scope = 1;
    } else if (stripPrefix(L":primary")) {
        scope = 0;
    }
}

// 从 target 字符串里提取并移除顶层的 @视觉状态组名（只支持一个）。
// 例如 "Taskbar.TaskListButtonPanel@CommonStates > Border#BackgroundElement"
// => target 变为 "... > Border#BackgroundElement"，group 变为 "CommonStates"。
bool EngineExtractVisualStateGroup(std::wstring& target, std::wstring& groupName) {
    bool found = false;
    std::wstring result;
    result.reserve(target.size());

    int bracketDepth = 0;
    for (size_t i = 0; i < target.size();) {
        wchar_t c = target[i];
        if (c == L'[') {
            ++bracketDepth;
        } else if (c == L']') {
            if (bracketDepth > 0) {
                --bracketDepth;
            }
        } else if (c == L'@' && bracketDepth == 0) {
            size_t start = i + 1;
            size_t end = start;
            while (end < target.size() && target[end] != L' ' &&
                   target[end] != L'>' && target[end] != L',') {
                ++end;
            }
            std::wstring name = target.substr(start, end - start);
            if (!name.empty()) {
                groupName = name;
                found = true;
            }
            i = end;
            continue;
        }

        result += c;
        ++i;
    }

    target = std::move(result);
    return found;
}

// 解析一条样式，支持 "Prop=Value"、"Prop:=XAML"、"Prop@State=Value"、
// "Prop@State:=XAML"。视觉状态名会单独返回；其余部分交给 Selector::ParseStyle。
bool EngineParseStyleWithState(std::wstring expanded,
                               Selector::StyleRule& outRule,
                               std::wstring& outVisualStateName) {
    outVisualStateName.clear();

    if (StartsWith(TrimStringView(expanded), L"//")) {
        return false;
    }

    size_t eqPos = expanded.find(L'=');
    if (eqPos == std::wstring::npos) {
        return Selector::ParseStyle(expanded, outRule);
    }

    std::wstring head = expanded.substr(0, eqPos);
    std::wstring tail = expanded.substr(eqPos + 1);

    bool isXamlForm = !head.empty() && head.back() == L':';
    if (isXamlForm) {
        head.pop_back();
    }

    size_t atPos = head.find(L'@');
    if (atPos != std::wstring::npos) {
        outVisualStateName = TrimString(head.substr(atPos + 1));
        head = head.substr(0, atPos);
    }

    std::wstring normalized = TrimString(head) + (isXamlForm ? L":=" : L"=") + tail;
    if (!Selector::ParseStyle(normalized, outRule)) {
        return false;
    }

    // 属性名本身带 @ 但未成功拆出状态名时，视为不支持。
    if (outRule.visualState) {
        if (!g_visualStateWarningLogged) {
            g_visualStateWarningLogged = true;
            STYLE_LOG(L"[Engine] 无法解析视觉状态样式，已忽略: %s", expanded.c_str());
        }
        return false;
    }

    return true;
}

// 把一条 target + styles 加入规则表（自动解析顶层 @视觉状态组与 @State 样式）
void EngineAddRule(std::wstring targetStr, const std::vector<std::wstring>& styles) {
    EngineRule rule;
    EngineExtractTaskbarScope(targetStr, rule.taskbarScope);
    EngineExtractVisualStateGroup(targetStr, rule.visualStateGroup);

    std::vector<Selector::Target> targets;
    if (!Selector::ParseTargets(targetStr, targets) || targets.empty()) {
        STYLE_LOG(L"[Engine] 无法解析目标: %.*s", (int)targetStr.size(),
                  targetStr.data());
        return;
    }
    rule.targets = std::move(targets);

    for (const auto& styleText : styles) {
        std::wstring expanded = EngineApplyStyleConstants(styleText);
        EngineStyle engineStyle;
        if (!EngineParseStyleWithState(expanded, engineStyle.rule,
                                       engineStyle.visualStateName)) {
            continue;
        }
        rule.styles.push_back(std::move(engineStyle));
    }

    if (!rule.styles.empty()) {
        STYLE_LOG(L"[Engine] 规则: scope=%d group=%s, styles=%zu",
                  rule.taskbarScope, rule.visualStateGroup.c_str(),
                  rule.styles.size());
        g_engineRules.push_back(std::move(rule));
    }
}

// 读取一个资源变量条目，拆成 key / value / isXaml
bool EngineParseResourceEntry(std::wstring_view entry, std::wstring& key,
                              std::wstring& value, bool& isXaml) {
    auto eqPos = entry.find(L'=');
    if (eqPos == std::wstring_view::npos) {
        return false;
    }

    key = TrimString(entry.substr(0, eqPos));
    value = TrimString(entry.substr(eqPos + 1));
    isXaml = false;
    if (!key.empty() && key.back() == L':') {
        isXaml = true;
        key.pop_back();
        key = TrimString(key);
    }
    return !key.empty();
}

}  // namespace

// 由 hooks.inc 在每个任务栏 UI 线程初始化时调用：标记主屏/副屏任务栏。
void EngineSetCurrentThreadTaskbarKind(bool secondary) {
    g_currentTaskbarScope = secondary ? 1 : 0;
}

// ---------------------------------------------------------------------------
// 规则构建：Wh_ModInit / 设置变更时调用（不涉及 XAML 对象，可任意线程）
// ---------------------------------------------------------------------------
void EngineBuildRules() {
    g_engineRules.clear();
    g_engineStyleConstants.clear();
    g_engineResourceVariables.clear();
    g_visualStateWarningLogged = false;

    // 1. 主题预设（先加入，设置里的自定义样式后加入 => 覆盖主题）
    const Theme* theme = GetBuiltinTheme(g_settings.theme);
    if (theme) {
        STYLE_LOG(L"[Engine] 应用内置主题: %s", g_settings.theme.c_str());
        for (const auto& constant : theme->styleConstants) {
            EngineAddStyleConstant(constant);
        }
        for (const auto& resourceVariable : theme->resourceVariables) {
            EngineAddResourceVariable(resourceVariable);
        }
        for (const auto& targetStyles : theme->targetStyles) {
            std::vector<std::wstring> styles;
            styles.reserve(targetStyles.styles.size());
            for (const auto style : targetStyles.styles) {
                styles.emplace_back(style);
            }
            EngineAddRule(targetStyles.target, styles);
        }
    } else if (!g_settings.theme.empty()) {
        STYLE_LOG(L"[Engine] 未知主题: %s", g_settings.theme.c_str());
    }

    // 2. 设置里的样式常量 / 资源变量
    for (const auto& constant : g_settings.styleConstants) {
        EngineAddStyleConstant(constant);
    }
    for (const auto& resourceVariable : g_settings.resourceVariables) {
        EngineAddResourceVariable(resourceVariable);
    }

    // 3. 设置里的自定义控件样式
    for (const auto& [target, styles] : g_settings.controlStyles) {
        EngineAddRule(target, styles);
    }

    STYLE_LOG(L"[Engine] 规则数=%zu, 常量数=%zu, 资源变量数=%zu",
              g_engineRules.size(), g_engineStyleConstants.size(),
              g_engineResourceVariables.size());
}

// ---------------------------------------------------------------------------
// 资源变量应用 / 恢复（XAML UI 线程）
// ---------------------------------------------------------------------------
void EngineApplyResourcesForCurrentThread() {
    if (g_engineResourceVariables.empty()) {
        return;
    }

    try {
        auto resources = Application::Current().Resources();

        for (const auto& entry : g_engineResourceVariables) {
            std::wstring key, value;
            bool isXaml = false;
            if (!EngineParseResourceEntry(entry, key, value, isXaml)) {
                continue;
            }

            try {
                WinRtInspectable parsedValue{nullptr};
                if (!Selector::ParseXamlValue(value, isXaml, parsedValue) || !parsedValue) {
                    STYLE_LOG(L"[Engine] 无法解析资源变量值: %s", entry.c_str());
                    continue;
                }

                auto boxedKey = winrt::box_value(winrt::hstring(key));
                bool existed = resources.HasKey(boxedKey);
                WinRtInspectable original = existed ? resources.Lookup(boxedKey) : nullptr;

                resources.Insert(boxedKey, parsedValue);
                g_appliedResources.push_back({key, original, existed});
                STYLE_LOG(L"[Engine] 资源变量已应用: %s", key.c_str());
            } catch (winrt::hresult_error const& ex) {
                STYLE_LOG(L"[Engine] 资源变量 %s 应用失败: %08X %s", key.c_str(),
                          ex.code(), ex.message().c_str());
            }
        }
    } catch (winrt::hresult_error const& ex) {
        STYLE_LOG(L"[Engine] 获取 Application.Resources 失败: %08X", ex.code());
    } catch (...) {
        STYLE_LOG(L"[Engine] 应用资源变量失败");
    }
}

void EngineUnapplyResourcesForCurrentThread() {
    if (g_appliedResources.empty()) {
        return;
    }

    try {
        auto resources = Application::Current().Resources();
        for (auto it = g_appliedResources.rbegin(); it != g_appliedResources.rend(); ++it) {
            try {
                auto boxedKey = winrt::box_value(winrt::hstring(it->key));
                if (it->existed) {
                    resources.Insert(boxedKey, it->originalValue);
                } else {
                    resources.Remove(boxedKey);
                }
            } catch (winrt::hresult_error const& ex) {
                STYLE_LOG(L"[Engine] 恢复资源变量 %s 失败: %08X", it->key.c_str(), ex.code());
            }
        }
    } catch (...) {
    }

    g_appliedResources.clear();
}

// ---------------------------------------------------------------------------
// 属性值读取 / 应用 / 恢复
// ---------------------------------------------------------------------------
namespace {

bool IsUnsetValue(WinRtInspectable const& value) {
    return !value || value == DependencyProperty::UnsetValue();
}

WinRtInspectable ReadLocalValueWithWorkaround(DependencyObject const& elementDo,
                                          DependencyProperty const& property) {
    WinRtInspectable value = elementDo.ReadLocalValue(property);
    if (value) {
        try {
            auto className = winrt::get_class_name(value);
            if (className == L"Windows.UI.Xaml.Data.BindingExpressionBase" ||
                className == L"Windows.UI.Xaml.Data.BindingExpression") {
                value = elementDo.GetAnimationBaseValue(property);
            }
        } catch (...) {
        }
    }
    return value;
}

// 解析一条样式（带线程内缓存）
const Selector::ResolvedValue* ResolveStyleCached(
    std::wstring const& typeName,
    Selector::StyleRule const& style) {
    std::wstring cacheKey = typeName;
    cacheKey += L'\x01';
    cacheKey += style.propertyName;
    cacheKey += L'\x01';
    cacheKey += style.value;
    cacheKey += style.isXamlValue ? L'\x02' : L'\x03';
    cacheKey += style.clearValue ? L'\x04' : L'\x05';

    auto it = g_resolveCache.find(cacheKey);
    if (it != g_resolveCache.end()) {
        return &it->second;
    }

    if (g_failedResolveKeys.find(cacheKey) != g_failedResolveKeys.end()) {
        return nullptr;
    }

    Selector::ResolvedValue resolved;
    if (!Selector::ResolveStyleValue(typeName, style.propertyName, style.value,
                                     style.isXamlValue, style.clearValue, resolved) ||
        !resolved.property) {
        g_failedResolveKeys.insert(std::move(cacheKey));
        return nullptr;
    }

    auto [insertedIt, _] = g_resolveCache.emplace(std::move(cacheKey), std::move(resolved));
    return &insertedIt->second;
}

ElementState& GetOrCreateElementState(InstanceHandle handle,
                                      FrameworkElement const& element) {
    auto it = g_elementStates.find(handle);
    if (it == g_elementStates.end()) {
        ElementState state;
        try {
            state.element = winrt::make_weak(element);
        } catch (winrt::hresult_error const& ex) {
            STYLE_LOG(L"[Engine] make_weak 失败: %08X", ex.code());
        }
        it = g_elementStates.emplace(handle, std::move(state)).first;
    }
    return it->second;
}

// 只恢复已应用的属性值，不处理视觉状态订阅（视觉状态变化重算时用）
void RestoreAppliedProperties(ElementState& state) {
    auto element = state.element.get();
    if (!element) {
        state.applied.clear();
        return;
    }

    DependencyObject elementDo = element.as<DependencyObject>();
    for (const auto& applied : state.applied) {
        try {
            if (applied.hadLocalValue) {
                elementDo.SetValue(applied.property, applied.originalValue);
            } else {
                elementDo.ClearValue(applied.property);
            }
        } catch (winrt::hresult_error const& ex) {
            STYLE_LOG(L"[Engine] 恢复属性失败: %08X", ex.code());
        } catch (...) {
        }
    }
    state.applied.clear();
}

// 解除视觉状态组的事件订阅
void ReleaseVisualStateSubscriptions(ElementState& state) {
    for (auto& subscription : state.visualStateSubscriptions) {
        try {
            if (subscription.group) {
                subscription.group.CurrentStateChanged(subscription.token);
            }
        } catch (...) {
        }
    }
    state.visualStateSubscriptions.clear();
}

void RestoreElementState(ElementState& state) {
    RestoreAppliedProperties(state);
    ReleaseVisualStateSubscriptions(state);
}

void ApplyResolvedValue(InstanceHandle handle,
                        FrameworkElement const& element,
                        Selector::ResolvedValue const& resolved) {
    if (!resolved.property) {
        return;
    }

    DependencyObject elementDo = element.as<DependencyObject>();
    ElementState& state = GetOrCreateElementState(handle, element);

    // 同一元素同一属性只记录一次原值；后续规则直接覆盖值。
    for (auto& applied : state.applied) {
        if (applied.property == resolved.property) {
            try {
                if (resolved.clear) {
                    elementDo.ClearValue(resolved.property);
                } else {
                    elementDo.SetValue(resolved.property, resolved.value);
                }
            } catch (winrt::hresult_error const& ex) {
                STYLE_LOG(L"[Engine] SetValue 失败: %08X", ex.code());
            }
            return;
        }
    }

    WinRtInspectable originalValue = ReadLocalValueWithWorkaround(elementDo, resolved.property);
    bool hadLocalValue = !IsUnsetValue(originalValue);

    try {
        if (resolved.clear) {
            elementDo.ClearValue(resolved.property);
        } else {
            elementDo.SetValue(resolved.property, resolved.value);
        }
        state.applied.push_back({resolved.property, originalValue, hadLocalValue});
    } catch (winrt::hresult_error const& ex) {
        STYLE_LOG(L"[Engine] 应用样式失败: %08X %s", ex.code(), ex.message().c_str());
    }
}

void ApplyRulesToElement(InstanceHandle handle,
                         FrameworkElement const& element,
                         bool subscribeVisualStates);

// 应用 <WindhawkBlur .../> 样式：解析参数、创建模糊刷子并 SetValue
void ApplyWindhawkBlur(InstanceHandle handle,
                       FrameworkElement const& element,
                       std::wstring const& typeName,
                       Selector::StyleRule const& style) {
    WinRtInspectable brush{nullptr};
    if (!CreateWindhawkBlurBrush(element, style.value, brush)) {
        return;
    }

    // 用任意合法 Brush 值把属性名解析成 DependencyProperty
    Selector::ResolvedValue resolvedDp;
    if (!Selector::ResolveStyleValue(typeName, style.propertyName,
                                     L"Transparent", false, false,
                                     resolvedDp) ||
        !resolvedDp.property) {
        STYLE_LOG(L"[Blur] 无法解析属性: %s", style.propertyName.c_str());
        return;
    }

    Selector::ResolvedValue resolved;
    resolved.property = resolvedDp.property;
    resolved.value = brush;
    resolved.clear = false;
    ApplyResolvedValue(handle, element, resolved);
}

// 在元素及其祖先上查找指定名字的 VisualStateGroup。
// 选择器里的 @Group 可能标在父级元素上（例如 Taskbar.TaskListButtonPanel@CommonStates > Border#...），
// 因此需要沿视觉树向上找；找到后由目标元素负责订阅与重算。
VisualStateGroup FindVisualStateGroup(FrameworkElement const& element,
                                      std::wstring const& groupName) {
    if (groupName.empty()) {
        return nullptr;
    }

    FrameworkElement current = element;
    for (int depth = 0; depth < 32 && current; depth++) {
        try {
            auto groups = VisualStateManager::GetVisualStateGroups(current);
            for (const auto& group : groups) {
                if (!group) {
                    continue;
                }
                if (ToWString(group.Name()) == groupName) {
                    return group;
                }
            }
        } catch (winrt::hresult_error const& ex) {
            STYLE_LOG(L"[Engine] 获取 VisualStateGroups 失败: %08X", ex.code());
        } catch (...) {
        }

        try {
            current = Media::VisualTreeHelper::GetParent(current)
                          .try_as<FrameworkElement>();
        } catch (...) {
            break;
        }
    }

    return nullptr;
}

void ReapplyElementForVisualStateChange(InstanceHandle handle,
                                        FrameworkElement const& element);

// 读取视觉状态组当前状态名
std::wstring GetCurrentVisualStateName(VisualStateGroup const& group) {
    try {
        auto currentState = group.CurrentState();
        if (currentState) {
            return ToWString(currentState.Name());
        }
    } catch (...) {
    }
    return std::wstring();
}

void StartVisualStatePolling() {
    if (g_visualStatePollTimer || g_visualStatePollFailing) {
        return;
    }

    try {
        auto dispatcherQueue = winrt::Windows::System::DispatcherQueue::GetForCurrentThread();
        if (!dispatcherQueue) {
            g_visualStatePollFailing = true;
            STYLE_LOG(L"[Engine] 无 DispatcherQueue，视觉状态改为事件驱动");
            return;
        }

        auto timer = dispatcherQueue.CreateTimer();
        timer.Interval(std::chrono::milliseconds(120));
        timer.IsRepeating(true);
        g_visualStatePollToken = timer.Tick(
            [](winrt::Windows::System::DispatcherQueueTimer const&,
               winrt::Windows::Foundation::IInspectable const&) {
                for (auto& [handle, state] : g_elementStates) {
                    if (state.visualStateSubscriptions.empty()) {
                        continue;
                    }

                    bool changed = false;
                    for (auto& subscription : state.visualStateSubscriptions) {
                        std::wstring currentName =
                            GetCurrentVisualStateName(subscription.group);
                        if (currentName != subscription.lastStateName) {
                            subscription.lastStateName = currentName;
                            changed = true;
                        }
                    }

                    if (!changed) {
                        continue;
                    }

                    auto element = state.element.get();
                    if (element) {
                        ReapplyElementForVisualStateChange(handle, element);
                    }
                }
            });
        timer.Start();
        g_visualStatePollTimer = timer;
        STYLE_LOG(L"[Engine] 视觉状态轮询已启动");
    } catch (winrt::hresult_error const& ex) {
        g_visualStatePollFailing = true;
        STYLE_LOG(L"[Engine] 启动视觉状态轮询失败: %08X", ex.code());
    } catch (...) {
        g_visualStatePollFailing = true;
    }
}

void StopVisualStatePolling() {
    if (g_visualStatePollTimer) {
        try {
            g_visualStatePollTimer.Stop();
        } catch (...) {
        }
    }
    g_visualStatePollTimer = nullptr;
    g_visualStatePollToken = {};
}

// 订阅指定视觉状态组的 CurrentStateChanged，状态变化时重新计算该元素样式
void EnsureVisualStateSubscription(InstanceHandle handle,
                                   FrameworkElement const& element,
                                   VisualStateGroup const& group) {
    ElementState& state = GetOrCreateElementState(handle, element);

    for (const auto& subscription : state.visualStateSubscriptions) {
        if (subscription.group == group) {
            return;
        }
    }

    try {
        winrt::weak_ref<FrameworkElement> weakElement = winrt::make_weak(element);
        auto token = group.CurrentStateChanged(
            [handle, weakElement](winrt::Windows::Foundation::IInspectable const&,
                                  VisualStateChangedEventArgs const&) {
                auto element = weakElement.get();
                if (!element) {
                    return;
                }
                try {
                    ReapplyElementForVisualStateChange(handle, element);
                } catch (winrt::hresult_error const& ex) {
                    STYLE_LOG(L"[Engine] 视觉状态切换处理失败: %08X", ex.code());
                } catch (...) {
                }
            });

        state.visualStateSubscriptions.push_back(
            {group, token, GetCurrentVisualStateName(group)});
        StartVisualStatePolling();
    } catch (winrt::hresult_error const& ex) {
        STYLE_LOG(L"[Engine] 订阅视觉状态失败: %08X", ex.code());
    } catch (...) {
    }
}

// 视觉状态变化后：先恢复该元素所有被改属性，再按新的当前状态重新应用规则。
void ReapplyElementForVisualStateChange(InstanceHandle handle,
                                        FrameworkElement const& element) {
    if (g_reapplyingElement) {
        return;
    }
    g_reapplyingElement = true;

    auto it = g_elementStates.find(handle);
    if (it != g_elementStates.end()) {
        for (auto& subscription : it->second.visualStateSubscriptions) {
            subscription.lastStateName =
                GetCurrentVisualStateName(subscription.group);
        }
        RestoreAppliedProperties(it->second);
        ApplyRulesToElement(handle, element, /*subscribeVisualStates=*/false);
    }

    g_reapplyingElement = false;
}

void ApplyRulesToElement(InstanceHandle handle,
                         FrameworkElement const& element,
                         bool subscribeVisualStates) {
    std::wstring typeName;
    try {
        typeName = ToWString(winrt::get_class_name(element));
    } catch (...) {
        return;
    }

    for (const auto& rule : g_engineRules) {
        if (rule.taskbarScope >= 0 && rule.taskbarScope != g_currentTaskbarScope) {
            continue;
        }

        bool matched = false;
        for (const auto& target : rule.targets) {
            bool isMatch = false;
            try {
                isMatch = Selector::MatchTarget(element, target);
            } catch (winrt::hresult_error const& ex) {
                STYLE_LOG(L"[Engine] 匹配目标错误: %08X", ex.code());
            }
            if (isMatch) {
                matched = true;
                break;
            }
        }

        if (!matched) {
            continue;
        }

        // 计算该规则对应的视觉状态组当前状态名
        VisualStateGroup visualStateGroup{nullptr};
        std::wstring currentVisualStateName;
        if (!rule.visualStateGroup.empty()) {
            visualStateGroup = FindVisualStateGroup(element, rule.visualStateGroup);
            if (visualStateGroup) {
                if (subscribeVisualStates) {
                    EnsureVisualStateSubscription(handle, element, visualStateGroup);
                }
                try {
                    auto currentState = visualStateGroup.CurrentState();
                    if (currentState) {
                        currentVisualStateName = ToWString(currentState.Name());
                    }
                } catch (winrt::hresult_error const& ex) {
                    STYLE_LOG(L"[Engine] 读取当前视觉状态失败: %08X", ex.code());
                }
            }
        }

        for (const auto& style : rule.styles) {
            if (!style.visualStateName.empty() &&
                style.visualStateName != currentVisualStateName) {
                continue;
            }

            if (style.rule.isXamlValue &&
                IsWindhawkBlurValue(style.rule.value)) {
                ApplyWindhawkBlur(handle, element, typeName, style.rule);
                continue;
            }

            const Selector::ResolvedValue* resolved =
                ResolveStyleCached(typeName, style.rule);
            if (resolved) {
                ApplyResolvedValue(handle, element, *resolved);
            }
        }
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// XAML 诊断回调
// ---------------------------------------------------------------------------
void EngineOnElementAdded(void* /*ctx*/, InstanceHandle handle, WinRtInspectable const& element) {
    if (!element) {
        return;
    }

    auto frameworkElement = element.try_as<FrameworkElement>();
    if (!frameworkElement) {
        return;  // v1 只处理 FrameworkElement
    }

    try {
        ApplyRulesToElement(handle, frameworkElement, /*subscribeVisualStates=*/true);
    } catch (winrt::hresult_error const& ex) {
        STYLE_LOG(L"[Engine] 应用元素样式失败: %08X %s", ex.code(), ex.message().c_str());
    } catch (...) {
        STYLE_LOG(L"[Engine] 应用元素样式失败(未知异常)");
    }
}

void EngineOnElementRemoved(void* /*ctx*/, InstanceHandle handle) {
    auto it = g_elementStates.find(handle);
    if (it == g_elementStates.end()) {
        return;
    }

    try {
        RestoreElementState(it->second);
    } catch (...) {
        STYLE_LOG(L"[Engine] 元素移除时恢复样式失败");
    }

    g_elementStates.erase(it);
}

// ---------------------------------------------------------------------------
// 线程级清理（禁用 mod / 设置变更时，在 XAML UI 线程调用）
// ---------------------------------------------------------------------------
void EngineRestoreAllForCurrentThread() {
    StopVisualStatePolling();
    for (auto& [handle, state] : g_elementStates) {
        RestoreElementState(state);
    }
    g_elementStates.clear();
    g_resolveCache.clear();
    g_failedResolveKeys.clear();
    STYLE_LOG(L"[Engine] 已恢复本线程所有样式");
}

// ===========================================================================
// 片段 10/10：src/hooks.inc
// ===========================================================================
// ---------------------------------------------------------------------------
// hooks.inc - Windhawk 生命周期与窗口钩子
//
// 职责：
//   1. Wh_ModInit：读取设置、构建规则、安装 CreateWindow* / Reg* 钩子；
//   2. Wh_ModAfterInit：找到任务栏 XAML 窗口并初始化线程，注入 XAML 诊断；
//   3. Wh_ModUninit：停止诊断、恢复所有样式与资源；
//   4. Wh_ModSettingsChanged：停 -> 还原 -> 重新读取 -> 重建 -> 重新注入。
// ---------------------------------------------------------------------------
// ---- 前向声明（style-engine.inc 实现的全局函数）----------------------------
void EngineBuildRules();
void EngineApplyResourcesForCurrentThread();
void EngineUnapplyResourcesForCurrentThread();
void EngineRestoreAllForCurrentThread();
void EngineOnElementAdded(void* ctx, InstanceHandle handle, WinRtInspectable const& element);
void EngineOnElementRemoved(void* ctx, InstanceHandle handle);
void EngineSetCurrentThreadTaskbarKind(bool secondary);

namespace {

// Windhawk 可能连续/并发投递设置变更事件；用互斥量串行化，避免 teardown 与
// 重新注入 TAP 相互踩踏（实测快速连续切换主题时曾出现 explorer 崩溃）。
std::mutex g_settingsChangeMutex;

// ---- 设置读取 --------------------------------------------------------------
void LoadSettings() {
    g_settings = Settings{};

    {
        string_setting_unique_ptr themeSetting(Wh_GetStringSetting(L"theme"));
        g_settings.theme = themeSetting.get();
        if (!g_settings.theme.empty()) {
            STYLE_LOG(L"[Settings] theme=%s", g_settings.theme.c_str());
        }
    }

    for (int i = 0;; i++) {
        string_setting_unique_ptr setting(
            Wh_GetStringSetting(L"styleConstants[%d]", i));
        if (!*setting.get()) {
            break;
        }
        g_settings.styleConstants.emplace_back(setting.get());
    }

    for (int i = 0;; i++) {
        string_setting_unique_ptr targetSetting(
            Wh_GetStringSetting(L"controlStyles[%d].target", i));
        if (!*targetSetting.get()) {
            break;
        }

        std::vector<std::wstring> styles;
        for (int j = 0;; j++) {
            string_setting_unique_ptr styleSetting(
                Wh_GetStringSetting(L"controlStyles[%d].styles[%d]", i, j));
            if (!*styleSetting.get()) {
                break;
            }
            styles.emplace_back(styleSetting.get());
        }

        g_settings.controlStyles.emplace_back(targetSetting.get(), std::move(styles));
    }

    for (int i = 0;; i++) {
        string_setting_unique_ptr setting(
            Wh_GetStringSetting(L"themeResourceVariables[%d]", i));
        if (!*setting.get()) {
            break;
        }
        g_settings.resourceVariables.emplace_back(setting.get());
    }

    STYLE_LOG(L"[Settings] 已读取: %zu 条控件样式, %zu 条资源变量",
              g_settings.controlStyles.size(), g_settings.resourceVariables.size());
}

// ---- 任务栏 / XAML 宿主窗口查找 --------------------------------------------
HWND FindCurrentProcessTaskbarWnd() {
    HWND hTaskbarWnd = nullptr;

    EnumWindows(
        [](HWND hWnd, LPARAM lParam) -> BOOL {
            DWORD dwProcessId = 0;
            WCHAR className[32];
            if (GetWindowThreadProcessId(hWnd, &dwProcessId) &&
                dwProcessId == GetCurrentProcessId() &&
                GetClassName(hWnd, className, ARRAYSIZE(className)) &&
                _wcsicmp(className, L"Shell_TrayWnd") == 0) {
                *reinterpret_cast<HWND*>(lParam) = hWnd;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&hTaskbarWnd));

    return hTaskbarWnd;
}

HWND GetTaskbarUiWnd() {
    HWND hTaskbarWnd = FindCurrentProcessTaskbarWnd();
    if (!hTaskbarWnd) {
        return nullptr;
    }

    return FindWindowEx(hTaskbarWnd, nullptr,
                        L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr);
}

// 找出所有副屏任务栏（Shell_SecondaryTrayWnd）下的 XAML bridge 窗口
std::vector<HWND> GetSecondaryTaskbarUiWnds() {
    std::vector<HWND> hWnds;

    EnumWindows(
        [](HWND hWnd, LPARAM lParam) -> BOOL {
            auto* hWnds = reinterpret_cast<std::vector<HWND>*>(lParam);

            DWORD dwProcessId = 0;
            if (!GetWindowThreadProcessId(hWnd, &dwProcessId) ||
                dwProcessId != GetCurrentProcessId()) {
                return TRUE;
            }

            WCHAR className[32];
            if (GetClassName(hWnd, className, ARRAYSIZE(className)) == 0 ||
                _wcsicmp(className, L"Shell_SecondaryTrayWnd") != 0) {
                return TRUE;
            }

            HWND bridge = FindWindowEx(
                hWnd, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge",
                nullptr);
            if (bridge) {
                hWnds->push_back(bridge);
            }

            return TRUE;
        },
        reinterpret_cast<LPARAM>(&hWnds));

    return hWnds;
}

// 判断 bridge 窗口是否属于副屏任务栏（父窗口类名 Shell_SecondaryTrayWnd）
bool IsSecondaryTaskbarBridge(HWND hWnd) {
    HWND parent = GetParent(hWnd);
    if (!parent) {
        return false;
    }

    WCHAR className[64];
    return GetClassName(parent, className, ARRAYSIZE(className)) &&
           _wcsicmp(className, L"Shell_SecondaryTrayWnd") == 0;
}

std::vector<HWND> GetXamlHostWnds() {
    std::vector<HWND> hWnds;

    EnumWindows(
        [](HWND hWnd, LPARAM lParam) -> BOOL {
            auto* hWnds = reinterpret_cast<std::vector<HWND>*>(lParam);

            DWORD dwProcessId = 0;
            if (!GetWindowThreadProcessId(hWnd, &dwProcessId) ||
                dwProcessId != GetCurrentProcessId()) {
                return TRUE;
            }

            WCHAR className[32];
            if (GetClassName(hWnd, className, ARRAYSIZE(className)) == 0) {
                return TRUE;
            }

            if (_wcsicmp(className, L"XamlExplorerHostIslandWindow") == 0 ||
                _wcsicmp(className, L"Shell_InputSwitchTopLevelWindow") == 0) {
                hWnds->push_back(hWnd);
            }

            return TRUE;
        },
        reinterpret_cast<LPARAM>(&hWnds));

    return hWnds;
}

// ---- 在指定窗口线程执行回调（引自原 mod，Windhawk 示例常用做法）-----------
using RunFromWindowThreadProc_t = void(WINAPI*)(PVOID parameter);

bool RunFromWindowThread(HWND hWnd, RunFromWindowThreadProc_t proc, PVOID procParam) {
    static const UINT runFromWindowThreadRegisteredMsg = RegisterWindowMessage(
        L"Windhawk_RunFromWindowThread_" WH_MOD_ID);

    struct RUN_FROM_WINDOW_THREAD_PARAM {
        RunFromWindowThreadProc_t proc;
        PVOID procParam;
    };

    DWORD dwThreadId = GetWindowThreadProcessId(hWnd, nullptr);
    if (dwThreadId == 0) {
        return false;
    }

    if (dwThreadId == GetCurrentThreadId()) {
        proc(procParam);
        return true;
    }

    HHOOK hook = SetWindowsHookEx(
        WH_CALLWNDPROC,
        [](int nCode, WPARAM wParam, LPARAM lParam) -> LRESULT {
            if (nCode == HC_ACTION) {
                const CWPSTRUCT* cwp = reinterpret_cast<const CWPSTRUCT*>(lParam);
                if (cwp->message == runFromWindowThreadRegisteredMsg) {
                    auto* param =
                        reinterpret_cast<RUN_FROM_WINDOW_THREAD_PARAM*>(cwp->lParam);
                    param->proc(param->procParam);
                }
            }
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        },
        nullptr, dwThreadId);
    if (!hook) {
        return false;
    }

    RUN_FROM_WINDOW_THREAD_PARAM param{proc, procParam};
    SendMessage(hWnd, runFromWindowThreadRegisteredMsg, 0,
                reinterpret_cast<LPARAM>(&param));

    UnhookWindowsHookEx(hook);
    return true;
}

// ---- 线程初始化 / 反初始化 -------------------------------------------------
void WINAPI InitCurrentThreadProc(PVOID param) {
    HWND hWnd = reinterpret_cast<HWND>(param);
    bool secondaryTaskbar = hWnd && IsSecondaryTaskbarBridge(hWnd);
    EngineSetCurrentThreadTaskbarKind(secondaryTaskbar);
    EngineApplyResourcesForCurrentThread();
    XamlDiag::InitializeForCurrentThread();
    STYLE_LOG(L"[Hooks] 线程 %u 初始化完成（taskbar=%s）", GetCurrentThreadId(),
              secondaryTaskbar ? L"secondary" : L"primary");
}

void WINAPI UninitCurrentThreadProc(PVOID) {
    EngineRestoreAllForCurrentThread();
    EngineUnapplyResourcesForCurrentThread();
    XamlDiag::UninitializeForCurrentThread();
    STYLE_LOG(L"[Hooks] 线程 %u 反初始化完成", GetCurrentThreadId());
}

bool InitializeAllWindows() {
    bool any = false;

    HWND hTaskbarUiWnd = GetTaskbarUiWnd();
    if (hTaskbarUiWnd) {
        STYLE_LOG(L"[Hooks] 初始化任务栏 XAML 窗口: %p", hTaskbarUiWnd);
        RunFromWindowThread(hTaskbarUiWnd, InitCurrentThreadProc, nullptr);
        any = true;
    }

    for (HWND hWnd : GetSecondaryTaskbarUiWnds()) {
        STYLE_LOG(L"[Hooks] 初始化副屏任务栏 XAML 窗口: %p", hWnd);
        RunFromWindowThread(hWnd, InitCurrentThreadProc,
                            reinterpret_cast<PVOID>(hWnd));
        any = true;
    }

    for (HWND hWnd : GetXamlHostWnds()) {
        STYLE_LOG(L"[Hooks] 初始化 XAML 宿主窗口: %p", hWnd);
        RunFromWindowThread(hWnd, InitCurrentThreadProc,
                            reinterpret_cast<PVOID>(hWnd));
        any = true;
    }

    return any;
}

void UninitializeAllWindows() {
    HWND hTaskbarUiWnd = GetTaskbarUiWnd();
    if (hTaskbarUiWnd) {
        RunFromWindowThread(hTaskbarUiWnd, UninitCurrentThreadProc, nullptr);
    }

    for (HWND hWnd : GetSecondaryTaskbarUiWnds()) {
        RunFromWindowThread(hWnd, UninitCurrentThreadProc, nullptr);
    }

    for (HWND hWnd : GetXamlHostWnds()) {
        RunFromWindowThread(hWnd, UninitCurrentThreadProc, nullptr);
    }
}

// ---- 启动 / 停止 XAML 诊断 -------------------------------------------------
void EnsureXamlDiagStarted() {
    XamlDiag::Callbacks callbacks{EngineOnElementAdded, EngineOnElementRemoved};
    if (!XamlDiag::Start(callbacks, nullptr)) {
        STYLE_LOG(L"[Hooks] XAML 诊断启动失败（可能有其它程序占用 XAML 诊断）");
    }
}

// ---- 窗口创建钩子 ----------------------------------------------------------
void OnWindowCreated(HWND hWnd, HWND hWndParent, LPCWSTR lpClassName, PCSTR funcName) {
    BOOL bTextualClassName = ((ULONG_PTR)lpClassName & ~(ULONG_PTR)0xffff) != 0;

    WCHAR className[64];
    if (hWndParent && GetClassName(hWnd, className, ARRAYSIZE(className)) &&
        _wcsicmp(className, L"Windows.UI.Composition.DesktopWindowContentBridge") == 0 &&
        GetClassName(hWndParent, className, ARRAYSIZE(className)) &&
        _wcsicmp(className, L"Shell_TrayWnd") == 0) {
        STYLE_LOG(L"[Hooks] 检测到任务栏 XAML 窗口创建（%S）", funcName);
        RunFromWindowThread(hWnd, InitCurrentThreadProc,
                            reinterpret_cast<PVOID>(hWnd));
        EnsureXamlDiagStarted();
        return;
    }

    if (hWndParent && GetClassName(hWnd, className, ARRAYSIZE(className)) &&
        _wcsicmp(className, L"Windows.UI.Composition.DesktopWindowContentBridge") == 0 &&
        GetClassName(hWndParent, className, ARRAYSIZE(className)) &&
        _wcsicmp(className, L"Shell_SecondaryTrayWnd") == 0) {
        STYLE_LOG(L"[Hooks] 检测到副屏任务栏 XAML 窗口创建（%S）", funcName);
        RunFromWindowThread(hWnd, InitCurrentThreadProc,
                            reinterpret_cast<PVOID>(hWnd));
        EnsureXamlDiagStarted();
        return;
    }

    if (bTextualClassName &&
        (_wcsicmp(lpClassName, L"XamlExplorerHostIslandWindow") == 0 ||
         _wcsicmp(lpClassName, L"Shell_InputSwitchTopLevelWindow") == 0)) {
        STYLE_LOG(L"[Hooks] 检测到 XAML 宿主窗口创建: %p（%S）", hWnd, funcName);
        RunFromWindowThread(hWnd, InitCurrentThreadProc,
                            reinterpret_cast<PVOID>(hWnd));
        EnsureXamlDiagStarted();
    }
}

using CreateWindowExW_t = decltype(&CreateWindowExW);
CreateWindowExW_t CreateWindowExW_Original;
HWND WINAPI CreateWindowExW_Hook(DWORD dwExStyle, LPCWSTR lpClassName,
                                 LPCWSTR lpWindowName, DWORD dwStyle, int X,
                                 int Y, int nWidth, int nHeight, HWND hWndParent,
                                 HMENU hMenu, HINSTANCE hInstance, PVOID lpParam) {
    HWND hWnd = CreateWindowExW_Original(dwExStyle, lpClassName, lpWindowName,
                                         dwStyle, X, Y, nWidth, nHeight,
                                         hWndParent, hMenu, hInstance, lpParam);
    if (!hWnd) {
        return hWnd;
    }

    OnWindowCreated(hWnd, hWndParent, lpClassName, __FUNCTION__);
    return hWnd;
}

using CreateWindowInBand_t = HWND(WINAPI*)(DWORD dwExStyle, LPCWSTR lpClassName,
                                          LPCWSTR lpWindowName, DWORD dwStyle,
                                          int X, int Y, int nWidth, int nHeight,
                                          HWND hWndParent, HMENU hMenu,
                                          HINSTANCE hInstance, PVOID lpParam,
                                          DWORD dwBand);
CreateWindowInBand_t CreateWindowInBand_Original;
HWND WINAPI CreateWindowInBand_Hook(DWORD dwExStyle, LPCWSTR lpClassName,
                                    LPCWSTR lpWindowName, DWORD dwStyle, int X,
                                    int Y, int nWidth, int nHeight, HWND hWndParent,
                                    HMENU hMenu, HINSTANCE hInstance, PVOID lpParam,
                                    DWORD dwBand) {
    HWND hWnd = CreateWindowInBand_Original(dwExStyle, lpClassName, lpWindowName,
                                            dwStyle, X, Y, nWidth, nHeight,
                                            hWndParent, hMenu, hInstance, lpParam,
                                            dwBand);
    if (!hWnd) {
        return hWnd;
    }

    OnWindowCreated(hWnd, hWndParent, lpClassName, __FUNCTION__);
    return hWnd;
}

using CreateWindowInBandEx_t = HWND(WINAPI*)(
    DWORD dwExStyle, LPCWSTR lpClassName, LPCWSTR lpWindowName, DWORD dwStyle,
    int X, int Y, int nWidth, int nHeight, HWND hWndParent, HMENU hMenu,
    HINSTANCE hInstance, PVOID lpParam, DWORD dwBand, DWORD dwTypeFlags);
CreateWindowInBandEx_t CreateWindowInBandEx_Original;
HWND WINAPI CreateWindowInBandEx_Hook(
    DWORD dwExStyle, LPCWSTR lpClassName, LPCWSTR lpWindowName, DWORD dwStyle,
    int X, int Y, int nWidth, int nHeight, HWND hWndParent, HMENU hMenu,
    HINSTANCE hInstance, PVOID lpParam, DWORD dwBand, DWORD dwTypeFlags) {
    HWND hWnd = CreateWindowInBandEx_Original(
        dwExStyle, lpClassName, lpWindowName, dwStyle, X, Y, nWidth, nHeight,
        hWndParent, hMenu, hInstance, lpParam, dwBand, dwTypeFlags);
    if (!hWnd) {
        return hWnd;
    }

    OnWindowCreated(hWnd, hWndParent, lpClassName, __FUNCTION__);
    return hWnd;
}

// ---- 注册表钩子：让 XAML 跳过组合诊断（避免多线程堆损坏 bug）----------------
using RegOpenKeyExW_t = decltype(&RegOpenKeyExW);
RegOpenKeyExW_t RegOpenKeyExW_Original;
LSTATUS WINAPI RegOpenKeyExW_Hook(HKEY hKey, LPCWSTR lpSubKey, DWORD ulOptions,
                                  REGSAM samDesired, PHKEY phkResult) {
    LSTATUS result =
        RegOpenKeyExW_Original(hKey, lpSubKey, ulOptions, samDesired, phkResult);
    if (result == ERROR_SUCCESS || !XamlDiag::g_reportCompositionDiagAsDisabled ||
        hKey != HKEY_LOCAL_MACHINE || !lpSubKey ||
        _wcsicmp(lpSubKey, L"Software\\Microsoft\\XAML\\Debug") != 0) {
        return result;
    }

    // 该键通常不存在；提供一个存在的键让读取继续。
    return RegOpenKeyExW_Original(HKEY_LOCAL_MACHINE, L"Software\\Microsoft",
                                  ulOptions, samDesired, phkResult);
}

using RegQueryValueExW_t = decltype(&RegQueryValueExW);
RegQueryValueExW_t RegQueryValueExW_Original;
LSTATUS WINAPI RegQueryValueExW_Hook(HKEY hKey, LPCWSTR lpValueName,
                                     LPDWORD lpReserved, LPDWORD lpType,
                                     LPBYTE lpData, LPDWORD lpcbData) {
    if (!XamlDiag::g_reportCompositionDiagAsDisabled || !lpValueName ||
        _wcsicmp(lpValueName, L"DisableCompositionDiag") != 0) {
        return RegQueryValueExW_Original(hKey, lpValueName, lpReserved, lpType,
                                         lpData, lpcbData);
    }

    if (lpType) {
        *lpType = REG_DWORD;
    }

    if (lpData && (!lpcbData || *lpcbData < sizeof(DWORD))) {
        if (lpcbData) {
            *lpcbData = sizeof(DWORD);
        }
        return ERROR_MORE_DATA;
    }

    if (lpData) {
        *reinterpret_cast<DWORD*>(lpData) = 1;
    }

    if (lpcbData) {
        *lpcbData = sizeof(DWORD);
    }

    return ERROR_SUCCESS;
}

// ---- Windhawk 生命周期 -----------------------------------------------------
void InstallHooks() {
    WindhawkUtils::SetFunctionHook(CreateWindowExW, CreateWindowExW_Hook,
                                   &CreateWindowExW_Original);

    HMODULE user32Module =
        LoadLibraryEx(L"user32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (user32Module) {
        auto pCreateWindowInBand = reinterpret_cast<CreateWindowInBand_t>(
            GetProcAddress(user32Module, "CreateWindowInBand"));
        if (pCreateWindowInBand) {
            WindhawkUtils::SetFunctionHook(pCreateWindowInBand,
                                           CreateWindowInBand_Hook,
                                           &CreateWindowInBand_Original);
        }

        auto pCreateWindowInBandEx = reinterpret_cast<CreateWindowInBandEx_t>(
            GetProcAddress(user32Module, "CreateWindowInBandEx"));
        if (pCreateWindowInBandEx) {
            WindhawkUtils::SetFunctionHook(pCreateWindowInBandEx,
                                           CreateWindowInBandEx_Hook,
                                           &CreateWindowInBandEx_Original);
        }
    }

    HMODULE kernelBaseModule = GetModuleHandle(L"kernelbase.dll");
    if (kernelBaseModule) {
        auto pRegOpenKeyExW = reinterpret_cast<RegOpenKeyExW_t>(
            GetProcAddress(kernelBaseModule, "RegOpenKeyExW"));
        if (pRegOpenKeyExW) {
            WindhawkUtils::SetFunctionHook(pRegOpenKeyExW, RegOpenKeyExW_Hook,
                                           &RegOpenKeyExW_Original);
        }

        auto pRegQueryValueExW = reinterpret_cast<RegQueryValueExW_t>(
            GetProcAddress(kernelBaseModule, "RegQueryValueExW"));
        if (pRegQueryValueExW) {
            WindhawkUtils::SetFunctionHook(pRegQueryValueExW, RegQueryValueExW_Hook,
                                           &RegQueryValueExW_Original);
        }
    }
}

}  // namespace

BOOL Wh_ModInit() {
    STYLE_LOG(L"[Hooks] >>> Taskbar Styler Lite 启动");

    LoadSettings();
    EngineBuildRules();
    InstallHooks();

    return TRUE;
}

void Wh_ModAfterInit() {
    STYLE_LOG(L"[Hooks] Wh_ModAfterInit");

    if (InitializeAllWindows()) {
        EnsureXamlDiagStarted();
    } else {
        STYLE_LOG(L"[Hooks] 暂未找到任务栏 XAML 窗口，等待窗口创建钩子");
    }
}

void Wh_ModUninit() {
    STYLE_LOG(L"[Hooks] Wh_ModUninit");

    XamlDiag::Stop();
    UninitializeAllWindows();

    STYLE_LOG(L"[Hooks] <<< Taskbar Styler Lite 已停止");
}

void Wh_ModSettingsChanged() {
    // 串行化设置变更：后到的事件排队等待，而不是与上一次的 teardown 并发执行。
    std::lock_guard<std::mutex> settingsChangeGuard(g_settingsChangeMutex);

    STYLE_LOG(L"[Hooks] Wh_ModSettingsChanged");

    XamlDiag::Stop();
    UninitializeAllWindows();

    LoadSettings();
    EngineBuildRules();

    if (InitializeAllWindows()) {
        EnsureXamlDiagStarted();
    }
}
