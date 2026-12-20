<#
.SYNOPSIS
    构建 Taskbar Styler Lite：校验主题 JSON、生成 src/themes.inc、拼接 dist/taskbar-styler-lite.wh.cpp。

.DESCRIPTION
    根据 docs/00-项目契约.md：
    1) 读取并校验 themes/*.json（格式、id 固定集合、与 meta.wh.cpp 的下拉选项一致性）；
    2) 从 themes/*.json 生成 src/themes.inc（UTF-8 无 BOM，含 g_theme_<id> 常量、g_builtinThemes、GetBuiltinTheme）；
    3) 按契约第 3 节的固定顺序拼接 9 个源码片段；
    4) 写出 dist/taskbar-styler-lite.wh.cpp（UTF-8 无 BOM），最后一行打印产物路径与总行数。

    本脚本只做「校验 + 拼接」，不调用编译器、不安装/启用 mod、不修改系统设置。

.PARAMETER Root
    项目根目录，默认为本脚本所在 scripts/ 的上一级目录。

.PARAMETER ThemesDir
    主题 JSON 目录，默认 <Root>/themes。

.PARAMETER SrcDir
    源码片段目录，默认 <Root>/src。

.PARAMETER DistDir
    产物目录，默认 <Root>/dist。

.PARAMETER AllowMissingFragments
    分阶段开发用：允许部分片段尚未创建，缺失的片段写入占位注释并继续拼接。正常构建不要加此开关。

.PARAMETER GenerateOnly
    只校验主题 JSON 并生成 src/themes.inc，不拼接 dist 产物。

.EXAMPLE
    pwsh scripts/build.ps1

.EXAMPLE
    pwsh scripts/build.ps1 -AllowMissingFragments

.EXAMPLE
    pwsh scripts/build.ps1 -GenerateOnly -ThemesDir .\fixtures\themes -SrcDir .\out\src
#>
[CmdletBinding()]
param(
    [string]$Root = '',
    [string]$ThemesDir = '',
    [string]$SrcDir = '',
    [string]$DistDir = '',
    [switch]$AllowMissingFragments,
    [switch]$GenerateOnly
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# ---- 常量与路径 -------------------------------------------------------------
$ModId = 'taskbar-styler-lite'
$FixedThemeIds = @('translucent', 'dock', 'macos-dock', 'winxp', 'clean')
$FragmentOrder = @(
    'src/meta.wh.cpp',
    'src/bootstrap.inc',
    'src/selector.h',
    'src/xaml-diag.h',
    'src/themes.inc',
    'src/selector.inc',
    'src/xaml-diag.inc',
    'src/blur-brush.inc',
    'src/style-engine.inc',
    'src/hooks.inc'
)
$Utf8NoBom = [System.Text.UTF8Encoding]::new($false)
$Lf = [string][char]10
$Nl = [Environment]::NewLine

if (-not $Root) { $Root = Split-Path -Parent $PSScriptRoot }
$Root = [System.IO.Path]::GetFullPath($Root)
if (-not $ThemesDir) { $ThemesDir = [System.IO.Path]::Combine($Root, 'themes') }
if (-not $SrcDir) { $SrcDir = [System.IO.Path]::Combine($Root, 'src') }
if (-not $DistDir) { $DistDir = [System.IO.Path]::Combine($Root, 'dist') }
$ThemesDir = [System.IO.Path]::GetFullPath($ThemesDir)
$SrcDir = [System.IO.Path]::GetFullPath($SrcDir)
$DistDir = [System.IO.Path]::GetFullPath($DistDir)

$script:Warnings = [System.Collections.Generic.List[string]]::new()

# ---- 通用辅助函数 -----------------------------------------------------------
function Write-Step {
    param([string]$Text)
    Write-Host "==> $Text" -ForegroundColor Cyan
}

function Write-Ok {
    param([string]$Text)
    Write-Host "    $Text" -ForegroundColor Green
}

function Write-Warning2 {
    param([string]$Text)
    $script:Warnings.Add($Text)
    Write-Host "    [警告] $Text" -ForegroundColor Yellow
}

function Fail {
    param([string]$Text)
    Write-Host ''
    Write-Host "[失败] $Text" -ForegroundColor Red
    exit 1
}

function Read-Utf8Text {
    param([string]$Path)
    return [System.IO.File]::ReadAllText($Path, [System.Text.Encoding]::UTF8)
}

function Write-Utf8NoBomText {
    param([string]$Path, [string]$Text)
    [System.IO.File]::WriteAllText($Path, $Text, $script:Utf8NoBom)
}

function Get-JsonProp {
    param($Object, [string]$Name)
    if ($null -eq $Object) { return $null }
    $prop = $Object.PSObject.Properties[$Name]
    if ($null -eq $prop) { return $null }
    return $prop.Value
}

function Get-LineCount {
    param([string]$Text)
    if ([string]::IsNullOrEmpty($Text)) { return 0 }
    $count = ([regex]::Matches($Text, '\n')).Count
    if (-not $Text.EndsWith($Lf)) { $count++ }
    return $count
}

# 把任意字符串转成 C++ 宽字符串字面量，非 ASCII 字符一律转 \uXXXX / \UXXXXXXXX，
# 这样生成的 themes.inc 与编译器源文件编码无关（中文只出现在注释里）。
function ConvertTo-CppWideLiteral {
    param([string]$Value)
    $sb = [System.Text.StringBuilder]::new()
    [void]$sb.Append('L"')
    $i = 0
    while ($i -lt $Value.Length) {
        $ch = $Value[$i]
        $code = [int]$ch
        if ($code -eq 0x5C) {
            [void]$sb.Append('\\')
        } elseif ($code -eq 0x22) {
            [void]$sb.Append('\"')
        } elseif ($code -eq 0x0A) {
            [void]$sb.Append('\n')
        } elseif ($code -eq 0x0D) {
            [void]$sb.Append('\r')
        } elseif ($code -eq 0x09) {
            [void]$sb.Append('\t')
        } elseif ($code -lt 0x20) {
            [void]$sb.Append(('\u{0:X4}' -f $code))
        } elseif ($code -gt 0x7E) {
            if ([char]::IsHighSurrogate($ch) -and (($i + 1) -lt $Value.Length) -and [char]::IsLowSurrogate($Value[$i + 1])) {
                $codePoint = [char]::ConvertToUtf32($ch, $Value[$i + 1])
                [void]$sb.Append(('\U{0:X8}' -f $codePoint))
                $i++
            } else {
                [void]$sb.Append(('\u{0:X4}' -f $code))
            }
        } else {
            [void]$sb.Append($ch)
        }
        $i++
    }
    [void]$sb.Append('"')
    return $sb.ToString()
}

# ---- 主题 JSON 校验 ---------------------------------------------------------
function Test-TargetSelector {
    param([string]$Selector, [string]$Where)
    if ([string]::IsNullOrWhiteSpace($Selector)) {
        Fail "$Where：target 选择器不能为空字符串。"
    }
    $trimmed = $Selector.Trim()
    if ($trimmed.StartsWith('//')) { return }
    if ($trimmed.Contains('{{') -or $trimmed.Contains('}}')) {
        Write-Warning2 "$Where：target '$Selector' 含 {{}} 动态变量，v1 不支持。"
    }
}

function Test-StyleEntry {
    param([string]$Style, [string]$Where)
    if ([string]::IsNullOrWhiteSpace($Style)) {
        Fail "$Where：样式条目不能为空字符串。"
    }
    $trimmed = $Style.Trim()
    if ($trimmed.StartsWith('//')) { return }
    $eq = $trimmed.IndexOf('=')
    if ($eq -lt 1) {
        Fail "$Where：样式 '$Style' 缺少 '='（应为 属性=值 或 属性:=XAML）。"
    }
    $propPart = $trimmed.Substring(0, $eq).Trim().TrimEnd(':').Trim()
    if ([string]::IsNullOrEmpty($propPart)) {
        Fail "$Where：样式 '$Style' 的属性名为空。"
    }
    if ($trimmed.Contains('{{') -or $trimmed.Contains('}}')) {
        Write-Warning2 "$Where：样式 '$Style' 含 {{}} 动态变量，v1 不支持。"
    }
    if ($trimmed.Contains('WindhawkBlur')) {
        Write-Warning2 "$Where：样式 '$Style' 用到了 WindhawkBlur 自定义元素，v1 不支持（应改用普通 Brush）。"
    }
    if ($trimmed.Contains('{ThemeResource')) {
        Write-Warning2 "$Where：样式 '$Style' 引用了 {ThemeResource}，v1 未验证资源解析，建议改用字面颜色。"
    }
}

function Test-ConstantEntry {
    param([string]$Entry, [string]$Where)
    if ([string]::IsNullOrWhiteSpace($Entry)) {
        Fail "$Where：条目不能为空字符串。"
    }
    if ($Entry.Trim().StartsWith('//')) { return }
    $eq = $Entry.IndexOf('=')
    if ($eq -lt 1) {
        Fail "$Where：'$Entry' 缺少 '='（应为 名称=值）。"
    }
    $name = $Entry.Substring(0, $eq).Trim()
    if ($name -notmatch '^[A-Za-z_][A-Za-z0-9_]*$') {
        Fail "$Where：名称 '$name' 不合法（只允许字母、数字、下划线，且不能以数字开头）。"
    }
}

function Test-ResourceVariableEntry {
    param([string]$Entry, [string]$Where)
    if ([string]::IsNullOrWhiteSpace($Entry)) {
        Fail "$Where：条目不能为空字符串。"
    }
    if ($Entry.Trim().StartsWith('//')) { return }
    $eq = $Entry.IndexOf('=')
    if ($eq -lt 1) {
        Fail "$Where：'$Entry' 缺少 '='（应为 资源键=值）。"
    }
    $name = $Entry.Substring(0, $eq).Trim()
    if ($name -notmatch '^[A-Za-z_][A-Za-z0-9_.]*$') {
        Fail "$Where：资源键 '$name' 不合法（只允许字母、数字、下划线、点，且不能以数字开头）。"
    }
    if ($name -match '@(Dark|Light)$') {
        Write-Warning2 "$Where：资源键 '$name' 使用了 @Dark/@Light 形式，v1 不支持（应用时该条会被忽略）。"
    }
}

function Read-ThemeJsonFile {
    param([string]$Path)
    $raw = Read-Utf8Text $Path
    if ([string]::IsNullOrWhiteSpace($raw)) {
        Fail "主题文件为空：$Path"
    }
    $obj = $null
    try {
        $obj = $raw | ConvertFrom-Json -Depth 20
    } catch {
        Fail ("JSON 解析失败：{0}{1}{2}" -f $Path, $Nl, $_.Exception.Message)
    }
    if ($null -eq $obj -or $obj -isnot [pscustomobject]) {
        Fail "主题文件顶层必须是 JSON 对象：$Path"
    }
    $fileName = [System.IO.Path]::GetFileName($Path)
    $id = [string](Get-JsonProp $obj 'id')
    $name = [string](Get-JsonProp $obj 'name')
    if ([string]::IsNullOrWhiteSpace($id)) {
        Fail "缺少 id 字段（非空字符串）：$Path"
    }
    if ($id -notmatch '^[a-z][a-z0-9-]*$') {
        Fail "id '$id' 不合法（只允许小写字母、数字、连字符，且以字母开头）：$Path"
    }
    if (($id + '.json') -ne $fileName) {
        Fail "文件名必须与 id 一致：期望 '$id.json'，实际是 '$fileName'（$Path）"
    }
    if ([string]::IsNullOrWhiteSpace($name)) {
        Fail "缺少 name 字段（非空字符串）：$Path"
    }

    $targetsRaw = Get-JsonProp $obj 'targets'
    if ($null -eq $targetsRaw) {
        Fail "缺少 targets 数组：$Path"
    }
    $targetsList = @($targetsRaw)
    if ($targetsList.Count -lt 1) {
        Fail "targets 至少需要 1 条：$Path"
    }
    if (($targetsList.Count -lt 3) -or ($targetsList.Count -gt 14)) {
        Write-Warning2 "主题 '$id' 有 $($targetsList.Count) 条 target（建议 3-14 条，画面效果更可控）。"
    }

    $parsedTargets = [System.Collections.Generic.List[object]]::new()
    $targetIndex = 0
    foreach ($targetItem in $targetsList) {
        $targetIndex++
        $where = "主题 '$id' 第 $targetIndex 条 target"
        if ($null -eq $targetItem -or $targetItem -isnot [pscustomobject]) {
            Fail "$where 必须是 JSON 对象。"
        }
        $selector = [string](Get-JsonProp $targetItem 'target')
        Test-TargetSelector $selector $where
        $stylesRaw = Get-JsonProp $targetItem 'styles'
        if ($null -eq $stylesRaw) {
            Fail "$where 缺少 styles 数组。"
        }
        $stylesList = @($stylesRaw)
        if ($stylesList.Count -lt 1) {
            Fail "$where 的 styles 至少需要 1 条。"
        }
        $parsedStyles = [System.Collections.Generic.List[string]]::new()
        $styleIndex = 0
        foreach ($styleItem in $stylesList) {
            $styleIndex++
            if ($styleItem -isnot [string]) {
                Fail "$where 第 $styleIndex 条样式必须是字符串。"
            }
            Test-StyleEntry $styleItem "$where 第 $styleIndex 条样式"
            $parsedStyles.Add($styleItem)
        }
        $parsedTargets.Add([pscustomobject]@{
                Target = $selector
                Styles = $parsedStyles.ToArray()
            })
    }

    $constants = [System.Collections.Generic.List[string]]::new()
    $constantsRaw = Get-JsonProp $obj 'styleConstants'
    if ($null -ne $constantsRaw) {
        foreach ($constantItem in @($constantsRaw)) {
            if ($constantItem -isnot [string]) {
                Fail "styleConstants 只能是字符串数组：$Path"
            }
            Test-ConstantEntry $constantItem "主题 '$id' 的 styleConstants"
            $constants.Add($constantItem)
        }
    }
    $constantNames = @{}
    foreach ($constantEntry in $constants) {
        $constantName = $constantEntry.Substring(0, $constantEntry.IndexOf('=')).Trim()
        if ($constantNames.ContainsKey($constantName)) {
            Fail "styleConstants 里重复定义了常量 '$constantName'：$Path"
        }
        $constantNames[$constantName] = $true
    }
    $referencePattern = [regex]'\$([A-Za-z_][A-Za-z0-9_]*)'
    foreach ($targetEntry in $parsedTargets) {
        foreach ($styleEntry in $targetEntry.Styles) {
            foreach ($referenceMatch in $referencePattern.Matches($styleEntry)) {
                $referenceName = $referenceMatch.Groups[1].Value
                if (-not $constantNames.ContainsKey($referenceName)) {
                    Fail ("样式 '{0}' 引用了未定义的样式常量（名称：{1}；主题 '{2}' 的 styleConstants 里没有它）。" -f $styleEntry, $referenceName, $id)
                }
            }
        }
    }

    $resources = [System.Collections.Generic.List[string]]::new()
    $resourcesRaw = Get-JsonProp $obj 'resourceVariables'
    if ($null -ne $resourcesRaw) {
        foreach ($resourceItem in @($resourcesRaw)) {
            if ($resourceItem -isnot [string]) {
                Fail "resourceVariables 只能是字符串数组：$Path"
            }
            Test-ResourceVariableEntry $resourceItem "主题 '$id' 的 resourceVariables"
            $resources.Add($resourceItem)
        }
    }
    $resourceNames = @{}
    foreach ($resourceEntry in $resources) {
        $resourceName = $resourceEntry.Substring(0, $resourceEntry.IndexOf('=')).Trim()
        if ($resourceNames.ContainsKey($resourceName)) {
            Fail "resourceVariables 里重复定义了资源键 '$resourceName'：$Path"
        }
        $resourceNames[$resourceName] = $true
    }

    return [pscustomobject]@{
        Id = $id
        Name = $name
        File = $Path
        Targets = $parsedTargets.ToArray()
        StyleConstants = $constants.ToArray()
        ResourceVariables = $resources.ToArray()
    }
}

# ---- 从 meta.wh.cpp 读取 theme 下拉选项 -------------------------------------
function Get-MetaThemeOptions {
    param([string]$MetaPath)
    if (-not (Test-Path -LiteralPath $MetaPath -PathType Leaf)) {
        Fail "找不到元数据文件：$MetaPath"
    }
    $text = Read-Utf8Text $MetaPath

    $idMatch = [regex]::Match($text, '(?m)^//\s*@id\s+(\S+)\s*$')
    if (-not $idMatch.Success) {
        Fail "meta.wh.cpp 里找不到 '// @id' 行：$MetaPath"
    }
    $metaId = $idMatch.Groups[1].Value
    if ($metaId -ne $ModId) {
        Fail "meta.wh.cpp 的 @id 是 '$metaId'，与构建脚本约定的 '$ModId' 不一致。"
    }

    $settingsMatch = [regex]::Match($text, '(?s)// ==WindhawkModSettings==(.*?)// ==/WindhawkModSettings==')
    if (-not $settingsMatch.Success) {
        Fail "meta.wh.cpp 里找不到 // ==WindhawkModSettings== ... // ==/WindhawkModSettings== 段。"
    }
    $settingsLines = $settingsMatch.Groups[1].Value -split '\r?\n'

    $themeStart = -1
    for ($i = 0; $i -lt $settingsLines.Count; $i++) {
        if ($settingsLines[$i] -match '^-\s+theme\s*:') { $themeStart = $i; break }
    }
    if ($themeStart -lt 0) {
        Fail "meta.wh.cpp 的设置 schema 里找不到 '- theme:' 设置项。"
    }
    $themeEnd = $settingsLines.Count
    for ($i = $themeStart + 1; $i -lt $settingsLines.Count; $i++) {
        if ($settingsLines[$i] -match '^-\s') { $themeEnd = $i; break }
    }

    $options = [System.Collections.Generic.List[string]]::new()
    $inOptions = $false
    for ($i = $themeStart + 1; $i -lt $themeEnd; $i++) {
        $line = $settingsLines[$i]
        if ($line -match '^\s*\$options:\s*$') { $inOptions = $true; continue }
        if (-not $inOptions) { continue }
        $optionMatch = [regex]::Match($line, '^\s*-\s*(?:"([^"]*)"|''([^'']*)''|([^\s:]+))\s*:\s*')
        if ($optionMatch.Success) {
            $value = ''
            if ($optionMatch.Groups[1].Success) {
                $value = $optionMatch.Groups[1].Value
            } elseif ($optionMatch.Groups[2].Success) {
                $value = $optionMatch.Groups[2].Value
            } else {
                $value = $optionMatch.Groups[3].Value
            }
            if (-not [string]::IsNullOrWhiteSpace($value)) {
                $options.Add($value)
            }
        }
    }
    if ($options.Count -eq 0) {
        Fail "meta.wh.cpp 的 theme 设置没有解析到任何 $options 选项。"
    }
    return $options.ToArray()
}

# ---- 生成 src/themes.inc ----------------------------------------------------
function New-ThemesIncContent {
    param([object[]]$Themes)
    $byId = @{}
    foreach ($theme in $Themes) {
        $byId[$theme.Id] = $theme
    }
    $sb = [System.Text.StringBuilder]::new()
    [void]$sb.AppendLine('// ---------------------------------------------------------------------------')
    [void]$sb.AppendLine('// themes.inc - 内置主题数据（由 scripts/build.ps1 从 themes/*.json 自动生成，请勿手动修改）')
    [void]$sb.AppendLine("// 主题顺序：$($FixedThemeIds -join ', ')")
    [void]$sb.AppendLine('// 数据结构 Theme / ThemeTargetStyles / BuiltinTheme 见 src/bootstrap.inc。')
    [void]$sb.AppendLine('// 新增/修改主题请编辑 themes/*.json，然后重新运行 pwsh scripts/build.ps1。')
    [void]$sb.AppendLine('// ---------------------------------------------------------------------------')
    [void]$sb.AppendLine('')

    foreach ($themeId in $FixedThemeIds) {
        $theme = $byId[$themeId]
        $cppName = 'g_theme_' + ($themeId -replace '-', '_')
        [void]$sb.AppendLine('// ---------------------------------------------------------------------------')
        [void]$sb.AppendLine("// 主题：$($theme.Name)（$themeId）")
        [void]$sb.AppendLine('// ---------------------------------------------------------------------------')
        [void]$sb.AppendLine("const Theme $cppName = {")
        [void]$sb.AppendLine('    {')
        foreach ($targetEntry in $theme.Targets) {
            [void]$sb.AppendLine('        ThemeTargetStyles{')
            [void]$sb.AppendLine('            ' + (ConvertTo-CppWideLiteral $targetEntry.Target) + ',')
            [void]$sb.AppendLine('            {')
            foreach ($styleEntry in $targetEntry.Styles) {
                [void]$sb.AppendLine('                ' + (ConvertTo-CppWideLiteral $styleEntry) + ',')
            }
            [void]$sb.AppendLine('            },')
            [void]$sb.AppendLine('        },')
        }
        [void]$sb.AppendLine('    },')
        if ($theme.StyleConstants.Count -eq 0) {
            [void]$sb.AppendLine('    {},  // 没有样式常量')
        } else {
            [void]$sb.AppendLine('    {  // 样式常量')
            foreach ($constantEntry in $theme.StyleConstants) {
                [void]$sb.AppendLine('        ' + (ConvertTo-CppWideLiteral $constantEntry) + ',')
            }
            [void]$sb.AppendLine('    },')
        }
        if ($theme.ResourceVariables.Count -eq 0) {
            [void]$sb.AppendLine('    {},  // 没有资源变量')
        } else {
            [void]$sb.AppendLine('    {  // 资源变量')
            foreach ($resourceEntry in $theme.ResourceVariables) {
                [void]$sb.AppendLine('        ' + (ConvertTo-CppWideLiteral $resourceEntry) + ',')
            }
            [void]$sb.AppendLine('    },')
        }
        [void]$sb.AppendLine('};')
        [void]$sb.AppendLine('')
    }

    [void]$sb.AppendLine('// ---------------------------------------------------------------------------')
    [void]$sb.AppendLine('// 内置主题表：id 与 meta.wh.cpp 中 theme 设置的下拉选项保持一致。')
    [void]$sb.AppendLine('// ---------------------------------------------------------------------------')
    [void]$sb.AppendLine('const BuiltinTheme g_builtinThemes[] = {')
    foreach ($themeId in $FixedThemeIds) {
        $cppName = 'g_theme_' + ($themeId -replace '-', '_')
        [void]$sb.AppendLine('    {L"' + $themeId + '", &' + $cppName + '},')
    }
    [void]$sb.AppendLine('};')
    [void]$sb.AppendLine('')
    [void]$sb.AppendLine('// 按 id 查找内置主题；找不到时返回 nullptr。')
    [void]$sb.AppendLine('const Theme* GetBuiltinTheme(std::wstring_view id) {')
    [void]$sb.AppendLine('    for (const BuiltinTheme& builtinTheme : g_builtinThemes) {')
    [void]$sb.AppendLine('        if (id == builtinTheme.id) {')
    [void]$sb.AppendLine('            return builtinTheme.theme;')
    [void]$sb.AppendLine('        }')
    [void]$sb.AppendLine('    }')
    [void]$sb.AppendLine('    return nullptr;')
    [void]$sb.AppendLine('}')
    return $sb.ToString()
}

# ---- 主流程 -----------------------------------------------------------------
Write-Host ''
Write-Host 'Taskbar Styler Lite - 构建' -ForegroundColor White
Write-Host "项目根目录：$Root"
Write-Host "主题目录：  $ThemesDir"
Write-Host "源码目录：  $SrcDir"
Write-Host "产物目录：  $DistDir"
Write-Host ''

# [1/5] 校验主题 JSON
Write-Step '[1/5] 校验主题 JSON'
if (-not (Test-Path -LiteralPath $ThemesDir -PathType Container)) {
    Fail "主题目录不存在：$ThemesDir"
}
$themeFiles = @(Get-ChildItem -LiteralPath $ThemesDir -Filter '*.json' -File | Sort-Object Name)
if ($themeFiles.Count -eq 0) {
    Fail "主题目录里没有 .json 文件：$ThemesDir"
}
$themes = [System.Collections.Generic.List[object]]::new()
foreach ($themeFile in $themeFiles) {
    $themes.Add((Read-ThemeJsonFile $themeFile.FullName))
}
$themeIds = @($themes | ForEach-Object { $_.Id })
$missingIds = @($FixedThemeIds | Where-Object { $themeIds -notcontains $_ })
$extraIds = @($themeIds | Where-Object { $FixedThemeIds -notcontains $_ })
if ($missingIds.Count -gt 0) {
    Fail "缺少固定主题：$($missingIds -join ', ')。契约第 5 节规定主题 id 固定为 $($FixedThemeIds -join '/')。"
}
if ($extraIds.Count -gt 0) {
    Fail "出现未登记的主题 id：$($extraIds -join ', ')。契约第 5 节规定主题 id 固定为 $($FixedThemeIds -join '/')，新增主题需先更新契约、meta.wh.cpp 与本脚本的固定列表。"
}
$duplicateIds = @($themeIds | Group-Object | Where-Object { $_.Count -gt 1 } | ForEach-Object { $_.Name })
if ($duplicateIds.Count -gt 0) {
    Fail "theme id 重复：$($duplicateIds -join ', ')。"
}
Write-Ok "共 $($themes.Count) 个主题：$($FixedThemeIds -join ', ')"

# [2/5] 与 meta.wh.cpp 下拉选项一致性检查
Write-Step '[2/5] 检查主题 id 与 meta.wh.cpp 下拉选项一致性'
$metaPath = [System.IO.Path]::Combine($SrcDir, 'meta.wh.cpp')
$metaOptions = @(Get-MetaThemeOptions $metaPath)
$missingInMeta = @($themeIds | Where-Object { $metaOptions -notcontains $_ })
$extraInMeta = @($metaOptions | Where-Object { $themeIds -notcontains $_ })
if ($missingInMeta.Count -gt 0) {
    Fail ("以下主题在 meta.wh.cpp 的 theme 下拉选项里不存在：{0}。请同步 meta.wh.cpp 的 {1}。" -f ($missingInMeta -join ', '), '$options')
}
if ($extraInMeta.Count -gt 0) {
    Fail "meta.wh.cpp 的 theme 下拉选项里有 themes/ 中不存在的 id：$($extraInMeta -join ', ')。请补齐 themes/*.json 或删掉该选项。"
}
$metaOrder = @($metaOptions)
if (($FixedThemeIds -join ',') -ne ($metaOrder -join ',')) {
    Write-Warning2 "meta.wh.cpp 下拉顺序（$($metaOrder -join ', ')）与固定主题顺序（$($FixedThemeIds -join ', ')）不一致，仅影响体验，不影响构建。"
}
Write-Ok "一致：$($metaOrder -join ', ')"

# [3/5] 生成 src/themes.inc
Write-Step '[3/5] 生成 src/themes.inc'
if (-not (Test-Path -LiteralPath $SrcDir -PathType Container)) {
    Fail "源码目录不存在：$SrcDir"
}
$themesIncPath = [System.IO.Path]::Combine($SrcDir, 'themes.inc')
$themesInc = New-ThemesIncContent $themes.ToArray()
Write-Utf8NoBomText $themesIncPath $themesInc
$themesIncLines = Get-LineCount $themesInc
Write-Ok "已生成 $themesIncPath（$themesIncLines 行，UTF-8 无 BOM）"

if ($GenerateOnly) {
    Write-Host ''
    Write-Host ('已生成：{0}（总行数：{1}）' -f $themesIncPath, $themesIncLines) -ForegroundColor Green
    exit 0
}

# [4/5] 按契约顺序拼接片段
Write-Step '[4/5] 按契约第 3 节顺序拼接源码片段'
$fragmentStates = [System.Collections.Generic.List[object]]::new()
$missingFragments = [System.Collections.Generic.List[string]]::new()
$fragmentIndex = 0
foreach ($relativePath in $FragmentOrder) {
    $fragmentIndex++
    $fileName = [System.IO.Path]::GetFileName($relativePath)
    $fullPath = [System.IO.Path]::Combine($SrcDir, $fileName)
    $exists = Test-Path -LiteralPath $fullPath -PathType Leaf
    if (-not $exists) {
        if ($fragmentIndex -eq 1) {
            Fail "缺少必需片段：$relativePath（$fullPath）。meta.wh.cpp 是 Windhawk 元数据，不能缺失。"
        }
        $missingFragments.Add($relativePath)
    }
    $fragmentStates.Add([pscustomobject]@{
            Index = $fragmentIndex
            RelativePath = $relativePath
            FullPath = $fullPath
            Exists = $exists
            Content = ''
            Lines = 0
        })
}
if (($missingFragments.Count -gt 0) -and (-not $AllowMissingFragments)) {
    Fail ("缺少 {0} 个源码片段：{1}{2}所有片段就绪后再构建；分阶段开发可加 -AllowMissingFragments 生成不完整的占位产物。" -f $missingFragments.Count, ($missingFragments -join ', '), $Nl)
}

$output = [System.Text.StringBuilder]::new()
foreach ($state in $fragmentStates) {
    if ($state.Exists) {
        $content = Read-Utf8Text $state.FullPath
        $content = $content -replace '\r\n', $Lf
        $content = $content -replace '\r', $Lf
        $content = $content.TrimEnd([char]10)
        $state.Content = $content
        $state.Lines = Get-LineCount $content
        if (($state.Index -ne 2) -and [regex]::IsMatch($content, '(?m)^\s*#\s*include\b')) {
            Write-Warning2 "片段 $($state.RelativePath) 含 #include；契约要求 #include 统一放在 src/bootstrap.inc（片段 2）。"
        }
    } else {
        $state.Content = '// [构建警告] 片段缺失，已跳过：' + $state.RelativePath + '（仅用于分阶段验证，产物不完整）'
        $state.Lines = 0
    }

    if ($state.Index -eq 1) {
        [void]$output.Append($state.Content)
    } else {
        [void]$output.Append($Nl)
        [void]$output.Append($Nl)
        [void]$output.AppendLine('// ===========================================================================')
        [void]$output.AppendLine("// 片段 $($state.Index)/$($FragmentOrder.Count)：$($state.RelativePath)")
        [void]$output.AppendLine('// ===========================================================================')
        [void]$output.Append($state.Content)
    }
}
[void]$output.Append($Nl)
$outputText = $output.ToString()

# [5/5] 写出产物
Write-Step '[5/5] 写出构建产物'
if (-not (Test-Path -LiteralPath $DistDir -PathType Container)) {
    New-Item -ItemType Directory -Path $DistDir -Force | Out-Null
}
$distFile = [System.IO.Path]::Combine($DistDir, ($ModId + '.wh.cpp'))
Write-Utf8NoBomText $distFile $outputText
$totalLines = Get-LineCount $outputText

$distBytes = [System.IO.File]::ReadAllBytes($distFile)
if (($distBytes.Length -ge 3) -and ($distBytes[0] -eq 0xEF) -and ($distBytes[1] -eq 0xBB) -and ($distBytes[2] -eq 0xBF)) {
    Fail "产物含有 UTF-8 BOM，Windhawk/编译器可能解析异常：$distFile"
}

Write-Host ''
Write-Host '片段拼接顺序（契约第 3 节）：'
foreach ($state in $fragmentStates) {
    $mark = ''
    if (-not $state.Exists) { $mark = '  [缺失]' }
    Write-Host ('    {0}. {1,-24} {2,6} 行{3}' -f $state.Index, $state.RelativePath, $state.Lines, $mark)
}
if ($missingFragments.Count -gt 0) {
    Write-Host ''
    Write-Host ("[警告] 有 {0} 个片段缺失，产物不完整（仅用于分阶段验证）：{1}" -f $missingFragments.Count, ($missingFragments -join ', ')) -ForegroundColor Yellow
}
if ($script:Warnings.Count -gt 0) {
    Write-Host ''
    Write-Host ("[提示] 本次构建共产生 {0} 条警告，详见上方内容。" -f $script:Warnings.Count) -ForegroundColor Yellow
}
Write-Host ''
Write-Host ('产物：{0}（总行数：{1}）' -f $distFile, $totalLines) -ForegroundColor Green
exit 0