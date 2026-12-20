<#
.SYNOPSIS
    切换 Taskbar Styler Lite 的内置主题。

.DESCRIPTION
    通过 windhawk-cli mod settings set 写入 theme=<id>。
    Windhawk 写入设置后会通知目标进程（explorer.exe），mod 的 Wh_ModSettingsChanged
    回调随即重新读取设置、重建样式规则并重新应用，通常 1 秒内生效，无需重启 explorer。
    若 mod 当前未启用，设置会先保存，在启用后生效。

.PARAMETER Theme
    主题 id，可选：translucent、dock、winxp、clean（与 themes/*.json 的 id 一致）。

.PARAMETER Reset
    清空主题（等价于 theme=，即「无」），只应用自定义样式。

.PARAMETER WindhawkCli
    windhawk-cli.exe 路径，默认 C:\Program Files\Windhawk\windhawk-cli.exe。

.PARAMETER ModId
    mod id，默认 taskbar-styler-lite。

.EXAMPLE
    pwsh scripts/set-theme.ps1 -Theme dock

.EXAMPLE
    pwsh scripts/set-theme.ps1 -Reset
#>
[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [string]$Theme = '',
    [string]$WindhawkCli = 'C:\Program Files\Windhawk\windhawk-cli.exe',
    [string]$ModId = 'taskbar-styler-lite',
    [switch]$Reset
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$Nl = [Environment]::NewLine
$ProjectRoot = Split-Path -Parent $PSScriptRoot
$ThemesDir = [System.IO.Path]::Combine($ProjectRoot, 'themes')

function Write-Step {
    param([string]$Text)
    Write-Host "==> $Text" -ForegroundColor Cyan
}

function Write-Ok {
    param([string]$Text)
    Write-Host "    $Text" -ForegroundColor Green
}

function Fail {
    param([string]$Text)
    Write-Host ''
    Write-Host "[失败] $Text" -ForegroundColor Red
    exit 1
}

function Invoke-WindhawkCli {
    param([string[]]$Arguments)
    $lines = & $WindhawkCli @Arguments 2>&1 | ForEach-Object { $_.ToString() }
    $exitCode = $LASTEXITCODE
    return [pscustomobject]@{
        ExitCode = $exitCode
        Output = ($lines -join $Nl)
    }
}

if (-not (Test-Path -LiteralPath $WindhawkCli -PathType Leaf)) {
    Fail ("找不到 windhawk-cli.exe：{0}{1}请先安装 Windhawk（https://windhawk.net/），或用 -WindhawkCli 指定路径。" -f $WindhawkCli, $Nl)
}

# 从 themes/*.json 读取可用主题 id
$availableThemes = [System.Collections.Generic.List[string]]::new()
if (Test-Path -LiteralPath $ThemesDir -PathType Container) {
    $themeFiles = @(Get-ChildItem -LiteralPath $ThemesDir -Filter '*.json' -File | Sort-Object Name)
    foreach ($themeFile in $themeFiles) {
        try {
            $json = [System.IO.File]::ReadAllText($themeFile.FullName, [System.Text.Encoding]::UTF8) | ConvertFrom-Json -Depth 20
            $themeId = [string]$json.id
            if (-not [string]::IsNullOrWhiteSpace($themeId)) {
                $availableThemes.Add($themeId)
            }
        } catch {
            Fail ("无法解析主题文件：{0}{1}{2}" -f $themeFile.FullName, $Nl, $_.Exception.Message)
        }
    }
}
if ($availableThemes.Count -eq 0) {
    Fail "没有找到可用主题（themes/*.json），请先运行 pwsh scripts/build.ps1 检查主题目录。"
}

if ($Reset) {
    $Theme = ''
} else {
    if ([string]::IsNullOrWhiteSpace($Theme)) {
        Fail ("请用 -Theme 指定主题 id（可选：{0}），或用 -Reset 清空主题。" -f ($availableThemes -join ', '))
    }
    if ($availableThemes -notcontains $Theme) {
        Fail ("未知主题 id：{0}。可选：{1}" -f $Theme, ($availableThemes -join ', '))
    }
}

Write-Step ("写入设置 {0}=theme={1}" -f $ModId, $Theme)
$settingArgument = 'theme=' + $Theme
$result = Invoke-WindhawkCli -Arguments @('mod', 'settings', 'set', $ModId, $settingArgument, '--json')
if ($result.ExitCode -ne 0) {
    Fail ("设置写入失败（退出码 {0}）。{1}CLI 输出：{2}" -f $result.ExitCode, $Nl, $result.Output)
}
$parsed = $null
try {
    $parsed = $result.Output | ConvertFrom-Json -Depth 10
} catch {
    $parsed = $null
}
if (($null -ne $parsed) -and $parsed.PSObject.Properties['success'] -and (-not $parsed.success)) {
    Fail ("设置写入未成功：{0}" -f $result.Output)
}

if ($Theme) {
    Write-Ok "已请求切换主题：$Theme"
} else {
    Write-Ok '已请求清空主题（无内置主题）'
}
Write-Host ''
Write-Host '说明：Windhawk 写入设置后会通知 explorer.exe 中的 mod，Wh_ModSettingsChanged 回调'
Write-Host '      会重新读取设置、重建规则并重新应用样式，通常 1 秒内生效，无需重启 explorer。'
Write-Host '      若 mod 当前为禁用/未安装状态，设置会先保存，启用后生效。'
Write-Host ''
if ($Theme) {
    Write-Host ('完成：theme="{0}"' -f $Theme) -ForegroundColor Green
} else {
    Write-Host '完成：theme=""（无）' -ForegroundColor Green
}
