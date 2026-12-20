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