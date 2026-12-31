# Builds Prism Server Manager into build-dev.
#   .\scripts\build.ps1              incremental build (configures automatically the first time)
#   .\scripts\build.ps1 -Configure   re-run CMake configuration
#   .\scripts\build.ps1 -Clean       delete build-dev and build from scratch
#   .\scripts\build.ps1 -Release     optimized build (separate folder: build-release)
#   .\scripts\build.ps1 -Test        run the unit tests after building
# Compiles 4 files at a time; set $env:CMAKE_BUILD_PARALLEL_LEVEL to change that.
param(
    [switch]$Configure,
    [switch]$Clean,
    [switch]$Release,
    [switch]$Test
)
$ErrorActionPreference = "Stop"
. "$PSScriptRoot\env.ps1"
Set-Location $RepoRoot

# Without a limit, ninja and vcpkg start more compilers than there are CPU threads, which can freeze the computer.
$jobs = if ($env:CMAKE_BUILD_PARALLEL_LEVEL) { $env:CMAKE_BUILD_PARALLEL_LEVEL } else { 4 }
if (-not $env:VCPKG_MAX_CONCURRENCY) { $env:VCPKG_MAX_CONCURRENCY = $jobs }

$buildDir = if ($Release) { "build-release" } else { "build-dev" }
$buildType = if ($Release) { "Release" } else { "Debug" }

if ($Clean -and (Test-Path $buildDir)) {
    Write-Host "Removing $buildDir..."
    Remove-Item -Recurse -Force $buildDir
}

# git submodules (libnbtplusplus)
if (-not (Test-Path "libraries\libnbtplusplus\CMakeLists.txt")) {
    Write-Host "Fetching submodules..."
    git submodule update --init --depth 1
    if ($LASTEXITCODE -ne 0) { throw "git submodule update failed" }
}
# vcpkg (C++ dependencies), checked out next to the build in $env:VCPKG_ROOT (cmake\vcpkg by default)
if (-not (Test-Path "$env:VCPKG_ROOT\bootstrap-vcpkg.bat")) {
    Write-Host "Cloning vcpkg into $env:VCPKG_ROOT..."
    git clone https://github.com/microsoft/vcpkg.git "$env:VCPKG_ROOT"
    if ($LASTEXITCODE -ne 0) { throw "git clone vcpkg failed" }
}
if (-not (Test-Path "$env:VCPKG_ROOT\vcpkg.exe")) {
    Write-Host "Bootstrapping vcpkg..."
    & "$env:VCPKG_ROOT\bootstrap-vcpkg.bat" -disableMetrics
    if ($LASTEXITCODE -ne 0) { throw "vcpkg bootstrap failed" }
}

if ($Configure -or -not (Test-Path "$buildDir\build.ninja")) {
    Write-Host "Configuring ($buildType)... the first run builds the C++ dependencies with vcpkg and takes a while."
    cmake -S . -B $buildDir -G Ninja `
        "-DCMAKE_BUILD_TYPE=$buildType" `
        "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake" `
        "-DVCPKG_TARGET_TRIPLET=x64-mingw-static-release" `
        "-DVCPKG_HOST_TRIPLET=x64-mingw-static-release" `
        "-DCMAKE_PREFIX_PATH=$QtPrefix" `
        "-DENABLE_LTO=OFF" `
        "-DLauncher_ENABLE_JAVA_DOWNLOADER=ON"
    if ($LASTEXITCODE -ne 0) { throw "CMake configuration failed" }
}

Write-Host "Building..."
cmake --build $buildDir -j $jobs
if ($LASTEXITCODE -ne 0) { throw "Build failed" }

if ($Test) {
    # The FileSystem test creates symlinks, which on Windows triggers UAC prompts - skip it.
    ctest --test-dir $buildDir -E FileSystem --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw "Tests failed" }
}

Write-Host "Done: $RepoRoot\$buildDir\prismservermanager.exe" -ForegroundColor Green
