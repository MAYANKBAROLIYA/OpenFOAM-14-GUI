[CmdletBinding()]
param(
    [string]$QtRoot = "",
    [switch]$Launch
)

$ErrorActionPreference = "Stop"
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $projectRoot

if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    throw "CMake was not found on PATH. Install or expose CMake 3.25+ and retry."
}

if ($QtRoot) {
    $qtConfig = Join-Path $QtRoot "lib\cmake\Qt6\Qt6Config.cmake"
    if (-not (Test-Path $qtConfig)) {
        throw "Qt6Config.cmake was not found under '$QtRoot'. Pass the Qt MSVC kit root."
    }
    $qtRootForCMake = $QtRoot.Replace("\", "/")
    & cmake --preset windows-msvc2022 "-DCFDWORKBENCH_QT_ROOT=$qtRootForCMake"
} else {
    & cmake --preset windows-msvc2022
}
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed with exit code $LASTEXITCODE." }

$configurations = @(
    @{ Build = "windows-debug"; Test = "windows-debug"; Config = "Debug" },
    @{ Build = "windows-release"; Test = "windows-release"; Config = "Release" }
)

foreach ($configuration in $configurations) {
    Write-Host "`n=== Build: $($configuration.Config) ===" -ForegroundColor Cyan
    & cmake --build --preset $configuration.Build --parallel
    if ($LASTEXITCODE -ne 0) { throw "Build failed for $($configuration.Config)." }

    Write-Host "`n=== Test: $($configuration.Config) ===" -ForegroundColor Cyan
    & ctest --preset $configuration.Test
    if ($LASTEXITCODE -ne 0) { throw "Tests failed for $($configuration.Config)." }

    $installPath = Join-Path $projectRoot "install\phase1-$($configuration.Config.ToLowerInvariant())"
    Write-Host "`n=== Deploy Qt runtime: $($configuration.Config) ===" -ForegroundColor Cyan
    & cmake --install "build\windows-msvc2022" --config $configuration.Config --prefix $installPath
    if ($LASTEXITCODE -ne 0) { throw "Install/deployment failed for $($configuration.Config)." }
}

Write-Host "`nPhase 1 configure/build/test/deploy sequence completed successfully." -ForegroundColor Green

if ($Launch) {
    $applicationPath = Join-Path $projectRoot "install\phase1-debug\CFDWorkbench.exe"
    if (-not (Test-Path $applicationPath)) {
        throw "Expected deployed application executable was not found: $applicationPath"
    }
    Start-Process -FilePath $applicationPath
}
