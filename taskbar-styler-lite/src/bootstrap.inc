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