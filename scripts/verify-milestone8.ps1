[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$QtRoot,
    [Parameter(Mandatory = $true)]
    [string]$VtkDir,
    [Parameter(Mandatory = $true)]
    [string]$VtkBin,
    [switch]$Launch
)

$ErrorActionPreference = "Stop"
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $projectRoot

if ($env:OS -ne "Windows_NT") {
    throw "M8 native verification must run on Windows with MSVC 2022, Qt 6 and Qt6-enabled VTK."
}
foreach ($tool in @("cmake", "ctest")) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        throw "$tool was not found on PATH. Open a Visual Studio 2022 x64 Developer PowerShell."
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
$vtkDlls = @(Get-ChildItem -LiteralPath $VtkBin -Filter "*.dll" -File)
if ($vtkDlls.Count -eq 0) {
    throw "No VTK runtime DLLs were found in '$VtkBin'. This verifier expects a shared VTK runtime."
}

$qtRootForCMake = $QtRoot.Replace("\", "/")
$vtkDirForCMake = $VtkDir.Replace("\", "/")
Write-Host "=== M8: configure mandatory Qt6-enabled VTK ===" -ForegroundColor Cyan
& cmake --preset windows-msvc2022 `
    "-DCFDWORKBENCH_QT_ROOT=$qtRootForCMake" `
    "-DVTK_DIR=$vtkDirForCMake" `
    "-DCFDWORKBENCH_ENABLE_VTK=ON" `
    "-DCFDWORKBENCH_REQUIRE_VTK=ON"
if ($LASTEXITCODE -ne 0) { throw "M8 CMake configuration failed. Check the VTK Qt6/MSVC components and VTK_DIR." }

$previousPath = $env:PATH
$env:PATH = "$VtkBin;$QtRoot\bin;$env:PATH"
try {
    foreach ($configuration in @("debug", "release")) {
        Write-Host "=== M8 $configuration: build ===" -ForegroundColor Cyan
        & cmake --build --preset "windows-$configuration" --parallel 4
        if ($LASTEXITCODE -ne 0) { throw "M8 $configuration build failed." }

        Write-Host "=== M8 $configuration: full regression tests ===" -ForegroundColor Cyan
        & ctest --preset "windows-$configuration"
        if ($LASTEXITCODE -ne 0) { throw "M8 $configuration CTest suite failed." }

        $installDirectory = Join-Path $projectRoot "install\m8-$configuration"
        & cmake --install (Join-Path $projectRoot "build\windows-msvc2022") --config (Get-Culture).TextInfo.ToTitleCase($configuration) --prefix $installDirectory
        if ($LASTEXITCODE -ne 0) { throw "M8 $configuration install/deployment failed." }
        if (-not (Test-Path -LiteralPath $installDirectory -PathType Container)) {
            throw "M8 install directory was not created: $installDirectory"
        }
        foreach ($dll in $vtkDlls) {
            if ($dll.Name -match '^Qt[56].*\.dll$') { continue }
            Copy-Item -LiteralPath $dll.FullName -Destination $installDirectory -Force
        }

        $application = Join-Path $installDirectory "CFDWorkbench.exe"
        if (-not (Test-Path -LiteralPath $application -PathType Leaf)) {
            throw "M8 deployed $configuration application is missing: $application"
        }
        Write-Host "=== M8 $configuration: Qt/VTK startup smoke ===" -ForegroundColor Cyan
        & $application --self-test
        if ($LASTEXITCODE -ne 0) { throw "M8 $configuration GUI startup/UI-contract smoke failed." }
    }
} finally {
    $env:PATH = $previousPath
}

if ($Launch) {
    $debugApplication = Join-Path $projectRoot "install\m8-debug\CFDWorkbench.exe"
    Start-Process -FilePath $debugApplication -WorkingDirectory (Split-Path $debugApplication)
}

Write-Host "M8 native build, CTest, deployment and GUI startup smoke passed." -ForegroundColor Green
Write-Host "Manual acceptance remains: load real 2D Poiseuille and 3D OpenFOAM cases and verify fields, time, vectors, streamlines, patches and value ranges." -ForegroundColor Yellow
