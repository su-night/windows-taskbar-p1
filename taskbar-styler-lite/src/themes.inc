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
