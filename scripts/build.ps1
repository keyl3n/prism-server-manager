# Builds Prism Server Manager into build-dev.
#   .\scripts\build.ps1              incremental build (configures automatically the first time)
#   .\scripts\build.ps1 -Configure   re-run CMake configuration
#   .\scripts\build.ps1 -Clean       delete build-dev and build from scratch
#   .\scripts\build.ps1 -Release     optimized build (separate folder: build-release)
#   .\scripts\build.ps1 -Test        run the unit tests after building
param(
    [switch]$Configure,
    [switch]$Clean,
    [switch]$Release,
    [switch]$Test
)
$ErrorActionPreference = "Stop"
. "$PSScriptRoot\env.ps1"
Set-Location $RepoRoot

$buildDir = if ($Release) { "build-release" } else { "build-dev" }
$buildType = if ($Release) { "Release" } else { "Debug" }

if ($Clean -and (Test-Path $buildDir)) {
    Write-Host "Removing $buildDir..."
    Remove-Item -Recurse -Force $buildDir
}

# git submodules (libnbtplusplus, vcpkg)
if (-not (Test-Path "libraries\libnbtplusplus\CMakeLists.txt") -or -not (Test-Path "cmake\vcpkg\bootstrap-vcpkg.bat")) {
    Write-Host "Fetching submodules..."
    git submodule update --init --depth 1
    if ($LASTEXITCODE -ne 0) { throw "git submodule update failed" }
}
if (-not (Test-Path "cmake\vcpkg\vcpkg.exe")) {
    Write-Host "Bootstrapping vcpkg..."
    & "cmake\vcpkg\bootstrap-vcpkg.bat" -disableMetrics
    if ($LASTEXITCODE -ne 0) { throw "vcpkg bootstrap failed" }
}

if ($Configure -or -not (Test-Path "$buildDir\build.ninja")) {
    Write-Host "Configuring ($buildType)... the first run builds the C++ dependencies with vcpkg and takes a while."
    cmake -S . -B $buildDir -G Ninja `
        "-DCMAKE_BUILD_TYPE=$buildType" `
        "-DCMAKE_TOOLCHAIN_FILE=cmake/vcpkg/scripts/buildsystems/vcpkg.cmake" `
        "-DVCPKG_TARGET_TRIPLET=x64-mingw-static-release" `
        "-DVCPKG_HOST_TRIPLET=x64-mingw-static-release" `
        "-DCMAKE_PREFIX_PATH=$QtPrefix" `
        "-DENABLE_LTO=OFF" `
        "-DLauncher_ENABLE_JAVA_DOWNLOADER=ON"
    if ($LASTEXITCODE -ne 0) { throw "CMake configuration failed" }
}

Write-Host "Building..."
cmake --build $buildDir
if ($LASTEXITCODE -ne 0) { throw "Build failed" }

if ($Test) {
    # The FileSystem test creates symlinks, which on Windows triggers UAC prompts - skip it.
    ctest --test-dir $buildDir -E FileSystem --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw "Tests failed" }
}

Write-Host "Done: $RepoRoot\$buildDir\prismservermanager.exe" -ForegroundColor Green
