<#
.SYNOPSIS
    用 .NET System.Drawing 截取全屏（含所有显示器）并保存到 screenshots/。

.DESCRIPTION
    不依赖任何第三方截图工具。默认截取虚拟屏幕（所有显示器组成的区域），
    保存为 PNG。文件名参数可省略（自动使用 taskbar-时间戳.png）。

    Windows 的 DPI 缩放可能导致图片尺寸与「显示设置」中的分辨率不同，
    这是正常现象（进程未声明 DPI 感知时会按缩放后的坐标截取）。

.PARAMETER FileName
    输出文件名（可含子目录会被拒绝；不带扩展名时自动补 .png）。

.PARAMETER OutDir
    输出目录，默认 <项目根>/screenshots。

.EXAMPLE
    pwsh scripts/screenshot.ps1

.EXAMPLE
    pwsh scripts/screenshot.ps1 -FileName before-translucent.png

.EXAMPLE
    pwsh scripts/screenshot.ps1 -FileName dock -OutDir .\screenshots
#>
[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [string]$FileName = '',
    [string]$OutDir = ''
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$ProjectRoot = Split-Path -Parent $PSScriptRoot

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

try {
    Add-Type -AssemblyName System.Drawing
    Add-Type -AssemblyName System.Windows.Forms
} catch {
    Fail ("无法加载 System.Drawing / System.Windows.Forms：{0}" -f $_.Exception.Message)
}

if (-not $OutDir) {
    $OutDir = [System.IO.Path]::Combine($ProjectRoot, 'screenshots')
}
$OutDir = [System.IO.Path]::GetFullPath($OutDir)
if (-not (Test-Path -LiteralPath $OutDir -PathType Container)) {
    New-Item -ItemType Directory -Path $OutDir -Force | Out-Null
}

if (-not $FileName) {
    $FileName = 'taskbar-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '.png'
}
$invalidChars = [System.IO.Path]::GetInvalidFileNameChars()
$cleanName = -join ($FileName.ToCharArray() | Where-Object { $invalidChars -notcontains $_ })
if ([string]::IsNullOrWhiteSpace($cleanName) -or $cleanName.Contains('..')) {
    Fail "文件名不合法：$FileName"
}
if ([string]::IsNullOrEmpty([System.IO.Path]::GetExtension($cleanName))) {
    $cleanName = $cleanName + '.png'
}
$outputPath = [System.IO.Path]::Combine($OutDir, $cleanName)
if (Test-Path -LiteralPath $outputPath -PathType Leaf) {
    $baseName = [System.IO.Path]::GetFileNameWithoutExtension($cleanName)
    $extension = [System.IO.Path]::GetExtension($cleanName)
    $counter = 1
    while (Test-Path -LiteralPath ([System.IO.Path]::Combine($OutDir, ($baseName + '-' + $counter + $extension))) -PathType Leaf) {
        $counter++
    }
    $outputPath = [System.IO.Path]::Combine($OutDir, ($baseName + '-' + $counter + $extension))
}

$bounds = [System.Windows.Forms.SystemInformation]::VirtualScreen
$bitmap = New-Object System.Drawing.Bitmap $bounds.Width, $bounds.Height
try {
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $graphics.CopyFromScreen($bounds.Left, $bounds.Top, 0, 0, $bitmap.Size, [System.Drawing.CopyPixelOperation]::SourceCopy)
    } finally {
        $graphics.Dispose()
    }
    $bitmap.Save($outputPath, [System.Drawing.Imaging.ImageFormat]::Png)
} finally {
    $bitmap.Dispose()
}

$fileInfo = Get-Item -LiteralPath $outputPath
Write-Ok ("已保存 PNG：{0} 字节" -f $fileInfo.Length)
Write-Host ''
Write-Host ('截图文件：{0}（{1}x{2}，虚拟屏幕 {3},{4}）' -f $outputPath, $bounds.Width, $bounds.Height, $bounds.Left, $bounds.Top) -ForegroundColor Green
