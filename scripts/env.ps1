# Sets up the build environment for Qt (MinGW) + vcpkg on Windows. Dot-source it: . .\scripts\env.ps1
# Override any path with an environment variable before running if your install differs.

$QtRoot = if ($env:PSM_QT_ROOT) { $env:PSM_QT_ROOT } else { "C:\Qt" }
$QtVersion = if ($env:PSM_QT_VERSION) { $env:PSM_QT_VERSION } else { "6.11.0" }
$JavaHome = if ($env:PSM_JAVA_HOME) { $env:PSM_JAVA_HOME } else { "C:\Program Files\Java\jdk-17" }

$script:RepoRoot = Split-Path -Parent $PSScriptRoot
$script:QtPrefix = "$QtRoot\$QtVersion\mingw_64"

$paths = @(
    "$QtRoot\Tools\mingw1310_64\bin",
    "$QtRoot\Tools\CMake_64\bin",
    "$QtRoot\Tools\Ninja",
    "$QtPrefix\bin",
    "$JavaHome\bin",
    # cmd.exe AutoRun hooks (e.g. fnm) must stay resolvable or ninja's "cmd /C" link steps fail
    "$env:LOCALAPPDATA\Microsoft\WinGet\Links"
)
foreach ($p in $paths) {
    if (-not (Test-Path $p)) { Write-Warning "Not found: $p" }
}
$env:PATH = ($paths -join ";") + ";" + $env:PATH
$env:JAVA_HOME = $JavaHome
if (-not $env:VCPKG_ROOT) { $env:VCPKG_ROOT = "$RepoRoot\cmake\vcpkg" }
$env:VCPKG_DISABLE_METRICS = "1"
