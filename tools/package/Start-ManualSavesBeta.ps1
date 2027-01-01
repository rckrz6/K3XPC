#requires -Version 7.4
# Keep the existing isolated profile so earlier slots remain available.
[CmdletBinding()]
param(
    [string] $GameRoot = (Join-Path ([Environment]::GetFolderPath('Desktop')) 'K3XPC 1.2.4 -test-'),
    [switch] $CheckOnly
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$GameRoot = (Resolve-Path -LiteralPath $GameRoot).Path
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
    throw 'Extract the beta into its own folder to protect the game installation.'
}
foreach ($path in @($app, (Join-Path $root 'SDL3.dll'), $eboot, $added, $module, $known, (Join-Path $disc 'PS3_GAME\USRDIR\data_ps3.psarc'))) {
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Required file not found: $path" }
}
if (Test-Path -LiteralPath $userdata) {
    $item = Get-Item -LiteralPath $userdata -Force
    if (!$item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'The beta requires a separate profile directory without links or junctions.'
    }
}
Write-Host 'K3XPC 1.2.4 - Manual Saves (Beta)'
Write-Host "Game data from $GameRoot"
Write-Host "Separate campaign profile at $userdata"
if ($CheckOnly) {
    Write-Host 'Required files found. The game has not been started.'
    return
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
Write-Host 'Use Campaign > Load Manual Save (Beta) or pause a solo campaign to manage slots.'
Write-Host 'Continue uses the normal checkpoint. Changing missions can trigger autosaves.'
Write-Host 'By default F5 replaces the quicksave and F8 loads it without confirmation.'
Start-Process -FilePath $app -ArgumentList $argsQuoted -WorkingDirectory $root -Environment $envOverrides -RedirectStandardOutput (Join-Path $root 'probe-stdout.log') -RedirectStandardError (Join-Path $root 'probe-stderr.log')
