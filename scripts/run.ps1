# Runs Prism Server Manager from the build folder.
#   .\scripts\run.ps1                      run (uses %APPDATA%\PrismServerManager for data)
#   .\scripts\run.ps1 -Build               build first, then run
#   .\scripts\run.ps1 -DataDir .\testdata  use a separate data folder
#   .\scripts\run.ps1 -Release             run the build-release build
# Any other arguments are passed to the app, e.g. .\scripts\run.ps1 --launch my-server
param(
    [switch]$Build,
    [switch]$Release,
    [string]$DataDir = "",
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$AppArgs
)
$ErrorActionPreference = "Stop"
. "$PSScriptRoot\env.ps1"

if ($Build) {
    if ($Release) { & "$PSScriptRoot\build.ps1" -Release } else { & "$PSScriptRoot\build.ps1" }
}

$buildDir = if ($Release) { "build-release" } else { "build-dev" }
$exe = "$RepoRoot\$buildDir\prismservermanager.exe"
if (-not (Test-Path $exe)) {
    throw "$exe not found. Build it first: .\scripts\build.ps1"
}

$arguments = @()
if ($DataDir) {
    New-Item -ItemType Directory -Force $DataDir | Out-Null
    $arguments += @("-d", (Resolve-Path $DataDir).Path)
}
if ($AppArgs) { $arguments += $AppArgs }

& $exe @arguments
