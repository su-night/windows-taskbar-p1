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
