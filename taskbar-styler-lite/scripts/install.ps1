<#
.SYNOPSIS
    构建并通过 windhawk-cli 安装 Taskbar Styler Lite（默认安装为禁用状态）。

.DESCRIPTION
    流程：调用 scripts/build.ps1 -> windhawk-cli mod install --file dist\taskbar-styler-lite.wh.cpp --disabled --json。
    可选 -Enable：安装后执行 windhawk-cli mod enable taskbar-styler-lite。
    脚本不会启用/禁用其它 mod，也不修改系统设置；安装操作本身会写入 Windhawk 的数据目录。

.PARAMETER WindhawkCli
    windhawk-cli.exe 路径，默认 C:\Program Files\Windhawk\windhawk-cli.exe。

.PARAMETER ModId
    mod id，默认 taskbar-styler-lite（必须与 src/meta.wh.cpp 的 @id 一致）。

.PARAMETER Enable
    安装完成后立即启用本 mod。

.PARAMETER SkipBuild
    跳过构建，直接安装现有的 dist\taskbar-styler-lite.wh.cpp。

.EXAMPLE
    pwsh scripts/install.ps1

.EXAMPLE
    pwsh scripts/install.ps1 -Enable
#>
[CmdletBinding()]
param(
    [string]$WindhawkCli = 'C:\Program Files\Windhawk\windhawk-cli.exe',
    [string]$ModId = 'taskbar-styler-lite',
    [switch]$Enable,
    [switch]$SkipBuild
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$Nl = [Environment]::NewLine
$ProjectRoot = Split-Path -Parent $PSScriptRoot
$BuildScript = [System.IO.Path]::Combine($PSScriptRoot, 'build.ps1')
$DistFile = [System.IO.Path]::Combine($ProjectRoot, 'dist', ($ModId + '.wh.cpp'))

# windhawk-cli 的 mod install/enable 会写入 C:\ProgramData\Windhawk，需要管理员权限。
# 非管理员运行时自动以管理员身份重新启动本脚本。
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = New-Object Security.Principal.WindowsPrincipal($identity)
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host '检测到当前未以管理员身份运行，正在请求提权...' -ForegroundColor Yellow
    $argList = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $PSCommandPath,
                 '-WindhawkCli', $WindhawkCli, '-ModId', $ModId)
    if ($Enable) { $argList += '-Enable' }
    if ($SkipBuild) { $argList += '-SkipBuild' }
    $elevated = Start-Process -FilePath 'pwsh.exe' -Verb RunAs -PassThru -Wait -ArgumentList $argList
    exit $elevated.ExitCode
}

function Write-Step {
    param([string]$Text)
    Write-Host "==> $Text" -ForegroundColor Cyan
}

function Write-Ok {
    param([string]$Text)
    Write-Host "    $Text" -ForegroundColor Green
}

function Write-Note {
    param([string]$Text)
    Write-Host "    [注意] $Text" -ForegroundColor Yellow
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

Write-Host ''
Write-Host 'Taskbar Styler Lite - 安装' -ForegroundColor White
Write-Host "mod id：       $ModId"
Write-Host "windhawk-cli： $WindhawkCli"
Write-Host ''

if (-not (Test-Path -LiteralPath $WindhawkCli -PathType Leaf)) {
    Fail ("找不到 windhawk-cli.exe：{0}{1}请先安装 Windhawk（https://windhawk.net/），或用 -WindhawkCli 指定路径。" -f $WindhawkCli, $Nl)
}

if ($SkipBuild) {
    Write-Step '跳过构建，使用现有 dist 产物'
    if (-not (Test-Path -LiteralPath $DistFile -PathType Leaf)) {
        Fail "找不到产物：$DistFile。请先运行 pwsh scripts/build.ps1。"
    }
    Write-Ok $DistFile
} else {
    Write-Step '构建 dist 产物'
    & $BuildScript
    if ($LASTEXITCODE -ne 0) {
        Fail "构建失败（build.ps1 退出码 $LASTEXITCODE），已终止安装。"
    }
    if (-not (Test-Path -LiteralPath $DistFile -PathType Leaf)) {
        Fail "构建后仍未找到产物：$DistFile"
    }
}

# 只读检查：原版 Taskbar Styler 与本 mod 会争抢 XAML 诊断消费者。
Write-Step '检查 XAML 诊断冲突（只读操作）'
$listResult = Invoke-WindhawkCli -Arguments @('mod', 'list', '--json')
$originalEnabled = $false
$listParsed = $false
if ($listResult.ExitCode -eq 0) {
    try {
        $listData = $listResult.Output | ConvertFrom-Json -Depth 10
        $listParsed = $true
        foreach ($entry in @($listData.data.mods)) {
            if ($entry.id -eq 'windows-11-taskbar-styler' -and $entry.enabled) {
                $originalEnabled = $true
            }
        }
    } catch {
        Write-Note '无法解析 mod list 的 JSON 输出，跳过冲突检查。'
    }
}
if (-not $listParsed -and $listResult.ExitCode -ne 0) {
    Write-Note ("mod list 执行失败（退出码 {0}），跳过冲突检查。" -f $listResult.ExitCode)
}
if ($originalEnabled) {
    Write-Note '检测到 windows-11-taskbar-styler 处于启用状态：两者会争抢 XAML 诊断，测试本 mod 前请先在 Windhawk 中手动禁用原 mod（本脚本不会自动操作其它 mod）。'
} elseif ($listParsed) {
    Write-Ok '未检测到原 Taskbar Styler 的启用冲突。'
}

Write-Step "安装 mod（默认禁用状态）"
$installResult = Invoke-WindhawkCli -Arguments @('mod', 'install', '--file', $DistFile, '--disabled', '--json')
if ($installResult.ExitCode -ne 0) {
    if ($installResult.Output -match 'DEV_TOOLS_MISSING') {
        Fail ("本机缺少 Windhawk 本地编译工具链（DEV_TOOLS_MISSING）。{0}请先在 Windhawk 主界面安装开发工具（详见 docs/03-开发与测试指南.md 第 2 节），然后重试。{0}CLI 输出：{1}" -f $Nl, $installResult.Output)
    }
    Fail ("安装失败（退出码 {0}）。{1}CLI 输出：{2}" -f $installResult.ExitCode, $Nl, $installResult.Output)
}
$installParsed = $null
try {
    $installParsed = $installResult.Output | ConvertFrom-Json -Depth 10
} catch {
    $installParsed = $null
}
if (($null -ne $installParsed) -and $installParsed.PSObject.Properties['success'] -and (-not $installParsed.success)) {
    Fail ("安装未成功：{0}" -f $installResult.Output)
}
Write-Ok "安装完成：$ModId（已安装为禁用状态）"

if ($Enable) {
    Write-Step "启用 mod：$ModId"
    $enableResult = Invoke-WindhawkCli -Arguments @('mod', 'enable', $ModId, '--json')
    if ($enableResult.ExitCode -ne 0) {
        Fail ("启用失败（退出码 {0}）：{1}" -f $enableResult.ExitCode, $enableResult.Output)
    }
    Write-Ok "已启用 $ModId"
    Write-Note '启用后 Windhawk 会向 explorer.exe 注入 DLL；若任务栏没有立即变化，可等待几秒、注销重登或重启 explorer，或切换一次主题。'
}

Write-Host ''
if ($Enable) {
    Write-Host ('安装完成：{0}（状态：已启用）' -f $ModId) -ForegroundColor Green
} else {
    Write-Host ('安装完成：{0}（状态：禁用）' -f $ModId) -ForegroundColor Green
}
Write-Host '下一步：pwsh scripts/set-theme.ps1 -Theme translucent'
