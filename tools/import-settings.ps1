[CmdletBinding()]
param(
    [string]$SettingsFile = (Join-Path $PSScriptRoot '..\taskbar-layout-p1\settings\taskbar-layout-p1.settings.json'),
    [string]$ModId = 'local@taskbar-layout-p1',
    [string]$Cli = 'C:\Program Files\Windhawk\windhawk-cli.exe',
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
$resolved = (Resolve-Path -LiteralPath $SettingsFile).Path
$json = Get-Content -Raw -LiteralPath $resolved | ConvertFrom-Json
$settings = $json
if ($json.PSObject.Properties.Name -contains 'data' -and $json.data -and ($json.data.PSObject.Properties.Name -contains 'settings')) {
    $settings = $json.data.settings
}
$pairs = [System.Collections.Generic.List[string]]::new()
foreach ($p in $settings.PSObject.Properties) {
    if ($null -eq $p.Value) { continue }
    $value = if ($p.Value -is [bool]) { if ($p.Value) { '1' } else { '0' } } else { [string]$p.Value }
    $pairs.Add($p.Name + '=' + $value)
}
if ($pairs.Count -eq 0) { throw 'No settings found.' }
Write-Host "Loaded $($pairs.Count) settings from $resolved for $ModId"
if ($DryRun) { Write-Host 'DryRun: not calling windhawk-cli.'; return }
if (-not (Test-Path -LiteralPath $Cli)) { throw "windhawk-cli not found: $Cli" }
& $Cli mod settings set $ModId @pairs --json
if ($LASTEXITCODE -ne 0) { throw "windhawk-cli failed with exit code $LASTEXITCODE (run from an elevated shell?)" }
Write-Host 'Settings applied. Restart Explorer only if the MOD itself requires it; settings normally reload live.'
