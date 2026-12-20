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