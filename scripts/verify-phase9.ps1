[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$QtRoot,
    [Parameter(Mandatory = $true)]
    [string]$VtkDir,
    [Parameter(Mandatory = $true)]
    [string]$VtkBin,
    [string]$Distribution = "Ubuntu-24.04",
    [switch]$Launch
)

$ErrorActionPreference = "Stop"
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $projectRoot

if ($env:OS -ne "Windows_NT") {
    throw "Phase 9 native visualization verification must run on Windows with MSVC 2022, Qt 6 and Qt6-enabled VTK."
}
foreach ($tool in @("cmake", "ctest", "wsl.exe")) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        throw "$tool was not found on PATH."
    }
}

$qtConfig = Join-Path $QtRoot "lib\cmake\Qt6\Qt6Config.cmake"
if (-not (Test-Path -LiteralPath $qtConfig -PathType Leaf)) {
    throw "Qt6Config.cmake was not found under '$QtRoot'. Pass the Qt 6 MSVC 2022 x64 kit root."
}
$vtkConfig = @("VTKConfig.cmake", "vtk-config.cmake") |
    ForEach-Object { Join-Path $VtkDir $_ } |
    Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } |
    Select-Object -First 1
if (-not $vtkConfig) { throw "Neither VTKConfig.cmake nor vtk-config.cmake was found under '$VtkDir'." }
Write-Host "Using VTK package configuration: $vtkConfig"
if (-not (Test-Path -LiteralPath $VtkBin -PathType Container)) {
    throw "VTK runtime DLL directory does not exist: $VtkBin"
}

Write-Host "=== Phase 9: required Qt6-enabled VTK configure ===" -ForegroundColor Cyan
$qtRootForCMake = $QtRoot.Replace("\", "/")
$vtkDirForCMake = $VtkDir.Replace("\", "/")
$cmakeArgs = @(
    "--preset", "windows-msvc2022",
    "-DCFDWORKBENCH_QT_ROOT=$qtRootForCMake",
    "-DVTK_DIR=$vtkDirForCMake",
    "-DCFDWORKBENCH_ENABLE_VTK=ON",
    "-DCFDWORKBENCH_REQUIRE_VTK=ON"
)
& cmake @cmakeArgs
$configureExitCode = $LASTEXITCODE
if ($configureExitCode -ne 0) {
    throw "Phase 9 CMake configure failed with exit code $configureExitCode. Ensure VTK is built against Qt 6 and MSVC 2022 x64."
}

# Make VTK's runtime DLLs visible while the existing Phase 0-8 verifier chain
# builds, runs CTest (including the VTK-enabled UI smoke test), and deploys Qt.
$previousPath = $env:PATH
$env:PATH = "$VtkBin;$env:PATH"
try {
    $phase8Verifier = Join-Path $PSScriptRoot "verify-phase8.ps1"
    $phase8Params = @{
        QtRoot = $QtRoot
        Distribution = $Distribution
    }
    & $phase8Verifier @phase8Params
} catch {
    throw "Phase 0-8 regression/build/deploy/WSL preflight failed: $($_.Exception.Message)"
}

$installDirectories = @(
    (Join-Path $projectRoot "install\phase3-debug"),
    (Join-Path $projectRoot "install\phase3-release")
)
$vtkDlls = @(Get-ChildItem -LiteralPath $VtkBin -Filter "*.dll" -File)
if ($vtkDlls.Count -eq 0) {
    throw "No VTK runtime DLLs were found in '$VtkBin'."
}
foreach ($installDirectory in $installDirectories) {
    if (-not (Test-Path -LiteralPath $installDirectory -PathType Container)) {
        throw "Expected deployed application directory missing: $installDirectory"
    }
    foreach ($dll in $vtkDlls) {
        # Qt runtime deployment is handled by Qt's generated install script.
        # Do not overwrite Qt DLLs using copies from the VTK distribution.
        if ($dll.Name -match '^Qt[56].*\.dll$') { continue }
        Copy-Item -LiteralPath $dll.FullName -Destination $installDirectory -Force
    }
}

foreach ($configuration in @("debug", "release")) {
    $application = Join-Path $projectRoot "install\phase3-$configuration\CFDWorkbench.exe"
    if (-not (Test-Path -LiteralPath $application -PathType Leaf)) {
        throw "Deployed $configuration application is missing: $application"
    }
    Write-Host "=== Phase 9 $configuration VTK-enabled startup smoke ===" -ForegroundColor Cyan
    & $application --self-test
    $smokeExitCode = $LASTEXITCODE
    if ($smokeExitCode -ne 0) {
        throw "The deployed $configuration VTK-enabled GUI startup smoke failed with exit code $smokeExitCode."
    }
}

$env:PATH = $previousPath
if ($Launch) {
    $debugApplication = Join-Path $projectRoot "install\phase3-debug\CFDWorkbench.exe"
    Start-Process -FilePath $debugApplication -WorkingDirectory (Split-Path $debugApplication)
}

Write-Host "Phase 9 native VTK configuration, Phase 0-8 regression chain, deployment and startup smoke completed." -ForegroundColor Green
Write-Host "Next acceptance: load a real OpenFOAM result case and inspect pressure, |U|, vectors, streamlines, legend, camera and refresh against known solver fields." -ForegroundColor Yellow
