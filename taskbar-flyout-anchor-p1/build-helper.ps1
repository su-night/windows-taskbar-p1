[CmdletBinding()]
param(
    [switch]$Deploy,
    [string]$OutputDirectory = (Join-Path $PSScriptRoot 'bin')
)
$ErrorActionPreference = 'Stop'

# Rebuild the small secondary-clock UIA anchor helper with the .NET Framework
# compiler that ships with Windows. The running helper cannot be overwritten;
# stop it first (Stop-Process -Name SecondaryAnchorProbe) when using -Deploy.
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if (-not (Test-Path -LiteralPath $csc)) { throw "csc.exe not found: $csc" }
$wpf = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\WPF'
$refs = @('UIAutomationClient.dll', 'UIAutomationTypes.dll', 'WindowsBase.dll') | ForEach-Object { '/r:' + (Join-Path $wpf $_) }

$source = Join-Path $PSScriptRoot 'SecondaryAnchorProbe.cs'
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
$out = Join-Path $OutputDirectory 'SecondaryAnchorProbe.exe'
$cscArgs = @('/nologo', '/target:winexe', '/optimize+', "/out:$out") + $refs + @('/r:System.Windows.Forms.dll', $source)
& $csc @cscArgs
if ($LASTEXITCODE -ne 0) { throw "csc failed with exit code $LASTEXITCODE" }
Write-Host "Built: $out"

if ($Deploy) {
    $destDir = Join-Path $env:LOCALAPPDATA 'TaskbarP1'
    New-Item -ItemType Directory -Force -Path $destDir | Out-Null
    Copy-Item -LiteralPath $out -Destination (Join-Path $destDir 'SecondaryAnchorProbe.exe') -Force
    Write-Host "Deployed to: $destDir"
}
