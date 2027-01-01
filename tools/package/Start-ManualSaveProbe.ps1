# PowerShell 7.4+; launch from an extracted experimental artifact in the Codex workspace.
# Read the existing game data and already-built module, but write only to the probe folder.
[CmdletBinding()]
param(
    [string] $GameRoot = (Join-Path ([Environment]::GetFolderPath('Desktop')) 'K3XPC 1.2.4 -test-')
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$userdata = Join-Path $root 'manual-save-probe-userdata'
$app = Join-Path $root 'K3XPC.exe'
$data = Join-Path $GameRoot 'UPDATE AND GAME DATA HERE'
$disc = Join-Path $data 'Killzone 3 BCUS98234'
$update = Join-Path $data 'BCUS98234\USRDIR'
$eboot = Join-Path $update 'EBOOT.elf'
$added = Join-Path $update 'added_data_ps3.psarc'
$module = Join-Path $GameRoot 'game\k3xpc_game.dll'
$known = Join-Path $GameRoot 'game\shaders\pipelines_known.bin'
if ((Resolve-Path -LiteralPath $GameRoot).Path -eq (Resolve-Path -LiteralPath $root).Path) {
    throw 'Extract the artifact into its own folder; do not overwrite the game installation.'
}
foreach ($path in @($app, (Join-Path $root 'SDL3.dll'), $eboot, $added, $module, $known, (Join-Path $disc 'PS3_GAME\USRDIR\data_ps3.psarc'))) {
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Required file not found: $path" }
}
if (Test-Path -LiteralPath $userdata) {
    $item = Get-Item -LiteralPath $userdata -Force
    if (!$item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'The probe userdata must be a regular, separate directory; no links or junctions.'
    }
}
New-Item -ItemType Directory -Path $userdata -Force | Out-Null
$envOverrides = @{
    KZ_MANUAL_SAVE_PROBE = '1'
    KZ_SDK_ROOT = $root
    KZ_DISC = $disc
    KZ_ADDED_DATA = $added
    KZ_GAME_MODULE = $module
    KZ_KNOWN_PIPELINES = $known
    KZ_GPU_CACHE = (Join-Path $userdata 'gpu')
    KZ_BUGS = (Join-Path $userdata 'bug_reports')
    KZ_DLC_1 = '-'
    KZ_DLC_2 = '-'
    KZ_DLC_3 = '-'
    KZ_LUA_LIVE = $null
}
$argsQuoted = @(('"' + $eboot + '"'), ('"' + $userdata + '"'))
Write-Host "Game assets (read only): $GameRoot"
Write-Host "Disposable test profile: $userdata"
Write-Host 'Start a new single-player campaign; use MANUAL SAVES (TEST) in the pause menu only during ordinary on-foot gameplay.'
Write-Host 'Normal checkpoint behavior on this disposable profile MAY be changed by a native test command.'
Start-Process -FilePath $app -ArgumentList $argsQuoted -WorkingDirectory $root -Environment $envOverrides -RedirectStandardOutput (Join-Path $root 'probe-stdout.log') -RedirectStandardError (Join-Path $root 'probe-stderr.log')
