[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)] [string]$QtRoot,
    [Parameter(Mandatory = $true)] [string]$VtkDir,
    [Parameter(Mandatory = $true)] [string]$VtkBin,
    [string]$OpenCASCADEDir = "",
    [string]$OpenCASCADEBinDir = "",
    [switch]$Launch
)

$ErrorActionPreference = "Stop"
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $projectRoot
if ($env:OS -ne "Windows_NT") { throw "M9 native verification must run on Windows with MSVC 2022, Qt 6 and Qt6-enabled VTK." }
foreach ($tool in @("cmake", "ctest")) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { throw "$tool was not found. Open a Visual Studio 2022 x64 Developer PowerShell." }
}
$qtConfig = Join-Path $QtRoot "lib\cmake\Qt6\Qt6Config.cmake"
if (-not (Test-Path -LiteralPath $qtConfig -PathType Leaf)) { throw "Qt6Config.cmake not found under '$QtRoot'." }
$vtkConfig = @("VTKConfig.cmake", "vtk-config.cmake") |
    ForEach-Object { Join-Path $VtkDir $_ } |
    Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } |
    Select-Object -First 1
if (-not $vtkConfig) { throw "Neither VTKConfig.cmake nor vtk-config.cmake was found under '$VtkDir'." }
Write-Host "Using VTK package configuration: $vtkConfig"
if (-not (Test-Path -LiteralPath $VtkBin -PathType Container)) { throw "VTK runtime DLL directory not found: $VtkBin" }
$vtkDlls = @(Get-ChildItem -LiteralPath $VtkBin -Filter "*.dll" -File)
if ($vtkDlls.Count -eq 0) { throw "No VTK runtime DLLs found in '$VtkBin'." }
if ($OpenCASCADEDir -and -not (Test-Path -LiteralPath $OpenCASCADEDir -PathType Container)) { throw "OpenCASCADE CMake directory not found: $OpenCASCADEDir" }
if ($OpenCASCADEBinDir -and -not (Test-Path -LiteralPath $OpenCASCADEBinDir -PathType Container)) { throw "OpenCASCADE runtime directory not found: $OpenCASCADEBinDir" }

$qtRootForCMake = $QtRoot.Replace("\", "/")
$vtkDirForCMake = $VtkDir.Replace("\", "/")
Write-Host "=== M9: configure native Windows Qt6 + VTK application ===" -ForegroundColor Cyan
$configArgs = @("--preset", "windows-msvc2022", "-DCFDWORKBENCH_QT_ROOT=$qtRootForCMake", "-DVTK_DIR=$vtkDirForCMake", "-DCFDWORKBENCH_ENABLE_VTK=ON", "-DCFDWORKBENCH_REQUIRE_VTK=ON")
if ($OpenCASCADEDir) { $configArgs += "-DOpenCASCADE_DIR=$($OpenCASCADEDir.Replace('\','/'))" }
if ($OpenCASCADEBinDir) { $configArgs += "-DCFDWORKBENCH_OCCT_BIN_DIR=$($OpenCASCADEBinDir.Replace('\','/'))" }
& cmake @configArgs
if ($LASTEXITCODE -ne 0) { throw "M9 CMake configuration failed. Check Qt, VTK and OpenCASCADE paths/toolchain." }

$previousPath = $env:PATH
$runtimeParts = @($VtkBin, (Join-Path $QtRoot "bin"))
if ($OpenCASCADEBinDir) { $runtimeParts += $OpenCASCADEBinDir }
$env:PATH = (($runtimeParts -join ";") + ";" + $previousPath)
try {
    foreach ($configuration in @("debug", "release")) {
        $title = (Get-Culture).TextInfo.ToTitleCase($configuration)
        Write-Host "=== M9 $title: full native build ===" -ForegroundColor Cyan
        & cmake --build --preset "windows-$configuration" --parallel 4
        if ($LASTEXITCODE -ne 0) { throw "M9 $title build failed." }
        Write-Host "=== M9 $title: full M0-M9 regression suite ===" -ForegroundColor Cyan
        & ctest --preset "windows-$configuration"
        if ($LASTEXITCODE -ne 0) { throw "M9 $title CTest suite failed." }
        $installDirectory = Join-Path $projectRoot "install\m9-$configuration"
        & cmake --install (Join-Path $projectRoot "build\windows-msvc2022") --config $title --prefix $installDirectory
        if ($LASTEXITCODE -ne 0) { throw "M9 $title Qt deployment/install failed." }
        foreach ($dll in $vtkDlls) {
            if ($dll.Name -match '^Qt[56].*\.dll$') { continue }
            Copy-Item -LiteralPath $dll.FullName -Destination $installDirectory -Force
        }
        $application = Join-Path $installDirectory "CFDWorkbench.exe"
        if (-not (Test-Path -LiteralPath $application -PathType Leaf)) { throw "Deployed M9 $title application missing: $application" }
        Write-Host "=== M9 $title: GUI startup smoke ===" -ForegroundColor Cyan
        & $application --self-test
        if ($LASTEXITCODE -ne 0) { throw "M9 $title GUI startup/UI-contract smoke failed." }
    }
} finally { $env:PATH = $previousPath }
if ($Launch) {
    $debugApplication = Join-Path $projectRoot "install\m9-debug\CFDWorkbench.exe"
    Start-Process -FilePath $debugApplication -WorkingDirectory (Split-Path $debugApplication)
}
Write-Host "M9 native build, tests, deployment and GUI startup smoke passed." -ForegroundColor Green
Write-Host "Manual OpenFOAM acceptance still required: run M9 function objects on actual 2D and 3D cases, load tables, compare times, export CSV/plot/report, and verify flow/pressure/force values against independent calculations." -ForegroundColor Yellow
