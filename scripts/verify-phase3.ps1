[CmdletBinding()]
param(
    [string]$QtRoot = "",
    [switch]$Launch,
    [string]$Distribution = "Ubuntu-24.04"
)

$ErrorActionPreference = "Stop"
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $projectRoot

if ($env:OS -ne "Windows_NT") {
    throw "Phase 3 desktop verification must run on Windows with MSVC 2022 and Qt 6.12."
}
foreach ($tool in @("cmake", "ctest", "wsl.exe")) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        throw "$tool was not found on PATH. Check the Windows development environment."
    }
}

Write-Host "=== WSL2 distribution preflight ===" -ForegroundColor Cyan
$distributionOutput = & wsl.exe --list --verbose 2>&1
$distributionExitCode = $LASTEXITCODE
if ($distributionExitCode -ne 0) {
    throw "wsl.exe --list --verbose failed: $($distributionOutput -join [Environment]::NewLine)"
}
$distributionText = (($distributionOutput -join "`n") -replace "`0", "")
$escapedDistribution = [regex]::Escape($Distribution)
$distributionLine = $distributionText -split "`r?`n" | Where-Object {
    $_ -match "^\s*\*?\s*$escapedDistribution\s+\S+\s+2\s*$"
} | Select-Object -First 1
if (-not $distributionLine) {
    throw "Distribution '$Distribution' was not found as WSL2. Detected list:`n$distributionText"
}
Write-Host $distributionLine -ForegroundColor Green

Write-Host "`n=== OpenFOAM Foundation 14 preflight ===" -ForegroundColor Cyan
$osRelease = & wsl.exe -d $Distribution --exec cat /etc/os-release 2>&1
$osReleaseExitCode = $LASTEXITCODE
$osReleaseText = $osRelease -join "`n"
if ($osReleaseExitCode -ne 0 -or $osReleaseText -notmatch '(?m)^ID=ubuntu\s*$') {
    throw "The selected WSL distribution is not Ubuntu: $($osRelease -join [Environment]::NewLine)"
}
$previousErrorActionPreference = $ErrorActionPreference
$ErrorActionPreference = "Continue"
$ofProbe = & wsl.exe -d $Distribution --exec bash -lc '. /opt/openfoam14/etc/bashrc >/dev/null 2>&1 && foamVersion && command -v foamRun' 2>&1
$ofProbeExitCode = $LASTEXITCODE
$ErrorActionPreference = $previousErrorActionPreference
if ($ofProbeExitCode -ne 0) {
    throw "OpenFOAM Foundation 14 preflight failed: $($ofProbe -join [Environment]::NewLine)"
}
$ofText = $ofProbe -join [Environment]::NewLine
if ($ofText -notmatch 'OpenFOAM-14') {
    throw "Expected OpenFOAM-14, received: $ofText"
}
if ($ofText -notmatch '/foamRun\s*$') {
    throw "foamRun executable was not found: $ofText"
}
Write-Host "Ubuntu and OpenFOAM Foundation 14 verified in $Distribution." -ForegroundColor Green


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
    & ctest --preset $configuration.Test --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw "Tests failed for $($configuration.Config)." }

    $installPath = Join-Path $projectRoot "install\phase3-$($configuration.Config.ToLowerInvariant())"
    Write-Host "`n=== Deploy Qt runtime: $($configuration.Config) ===" -ForegroundColor Cyan
    & cmake --install "build\windows-msvc2022" --config $configuration.Config --prefix $installPath
    if ($LASTEXITCODE -ne 0) { throw "Install/deployment failed for $($configuration.Config)." }
}

Write-Host "`nPhase 3 Windows build/test/deploy and WSL/OpenFOAM preflight completed successfully." -ForegroundColor Green
Write-Host "The final GUI acceptance check is to open Tools > Detect WSL / OpenFOAM, then run 'foamRun -help' in the OpenFOAM Integration dock."

if ($Launch) {
    $applicationPath = Join-Path $projectRoot "install\phase3-debug\CFDWorkbench.exe"
    if (-not (Test-Path $applicationPath)) {
        throw "Expected deployed application executable was not found: $applicationPath"
    }
    Start-Process -FilePath $applicationPath
}
