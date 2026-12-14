[CmdletBinding()]
param(
    [string]$QtRoot = 'C:/Qt/6.12.0/msvc2022_64',
    [string]$VtkDir = 'C:/VTK/install/lib/cmake/vtk-9.4',
    [string]$OpenCASCADEDir = '',
    [ValidateRange(1, 64)]
    [int]$Parallel = 2,
    [switch]$Launch
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$buildDir = Join-Path $repo 'build/windows-msvc2022'
$exe = Join-Path $buildDir 'Release/CFDWorkbench.exe'
$qt6Dir = Join-Path $QtRoot 'lib/cmake/Qt6'
$qt6Config = Join-Path $qt6Dir 'Qt6Config.cmake'

function Invoke-CheckedCommand {
    param(
        [Parameter(Mandatory = $true)][string]$Executable,
        [Parameter(Mandatory = $true)][string[]]$Arguments,
        [Parameter(Mandatory = $true)][string]$Description
    )

    Write-Host "`n=== $Description ===" -ForegroundColor Cyan
    & $Executable @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Description failed with exit code $LASTEXITCODE."
    }
}

try {
    if (-not $IsWindows -and $env:OS -ne 'Windows_NT') {
        throw 'This validation script must be run on Windows from a Visual Studio 2022 Developer PowerShell.'
    }
    if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
        throw 'CMake was not found on PATH. Open Visual Studio 2022 Developer PowerShell and retry.'
    }
    if (-not (Get-Command ctest -ErrorAction SilentlyContinue)) {
        throw 'CTest was not found on PATH. Verify the CMake installation.'
    }
    if (-not (Test-Path $qt6Config -PathType Leaf)) {
        throw "Qt6Config.cmake was not found: $qt6Config. Supply the Qt 6.12 MSVC x64 kit using -QtRoot."
    }
    if ([string]::IsNullOrWhiteSpace($VtkDir)) {
        throw 'The Qt 6/MSVC 2022 VTK C++ SDK directory was not specified. Set -VtkDir to the directory containing VTKConfig.cmake or vtk-config.cmake. A pip-installed Python vtk package is not the C++ SDK.'
    }
    # CMake CONFIG packages may use either <Package>Config.cmake or
    # <lowercase-package>-config.cmake. The user's VTK 9.4 install uses the
    # latter (vtk-config.cmake), which find_package(VTK) supports directly.
    $vtkConfigCandidates = @('VTKConfig.cmake', 'vtk-config.cmake')
    $vtkConfigFile = $null
    foreach ($candidate in $vtkConfigCandidates) {
        $candidatePath = Join-Path $VtkDir $candidate
        if (Test-Path -LiteralPath $candidatePath -PathType Leaf) {
            $vtkConfigFile = $candidatePath
            break
        }
    }
    if ($null -eq $vtkConfigFile) {
        throw "Neither VTKConfig.cmake nor vtk-config.cmake was found under -VtkDir: $VtkDir. Supply the VTK 9.4 C++ SDK package directory (the folder containing vtk-config.cmake). A pip-installed Python vtk wheel does not contain the required CMake SDK targets."
    }
    Write-Host "Using VTK package configuration: $vtkConfigFile" -ForegroundColor DarkGray
    if (-not [string]::IsNullOrWhiteSpace($OpenCASCADEDir) -and
        -not (Test-Path (Join-Path $OpenCASCADEDir 'OpenCASCADEConfig.cmake') -PathType Leaf)) {
        throw "OpenCASCADEConfig.cmake was not found under -OpenCASCADEDir: $OpenCASCADEDir"
    }

    Push-Location $repo
    try {
        $configureArguments = @(
            '--preset', 'windows-msvc2022',
            "-DCFDWORKBENCH_QT_ROOT=$QtRoot",
            "-DQt6_DIR=$qt6Dir",
            "-DVTK_DIR=$VtkDir",
            '-DCFDWORKBENCH_BUILD_GUI=ON',
            '-DBUILD_TESTING=ON',
            '-DCFDWORKBENCH_ENABLE_VTK=ON',
            '-DCFDWORKBENCH_REQUIRE_VTK=ON'
        )
        if (-not [string]::IsNullOrWhiteSpace($OpenCASCADEDir)) {
            $configureArguments += "-DOpenCASCADE_DIR=$OpenCASCADEDir"
        }

        Invoke-CheckedCommand 'cmake' $configureArguments 'Configure Windows MSVC 2022 / Qt 6 / VTK'

        # Build every application and test target. Do not limit this to
        # CFDWorkbench: CTest requires all registered test executables.
        # Equivalent command: cmake --build --preset windows-release --parallel N
        Invoke-CheckedCommand 'cmake' @('--build', '--preset', 'windows-release', '--parallel', "$Parallel") 'Build all Release targets'

        # Equivalent command: ctest --test-dir build/windows-msvc2022 -C Release --output-on-failure
        Invoke-CheckedCommand 'ctest' @('--test-dir', $buildDir, '-C', 'Release', '--output-on-failure', '--timeout', '180') 'Run the complete Release CTest suite'

        if (-not (Test-Path $exe -PathType Leaf)) {
            throw "The Release executable was not produced: $exe"
        }

        Write-Host "`nWindows Release build and CTest validation passed. Executable: $exe" -ForegroundColor Green
        if ($Launch) {
            Write-Host 'Launching CFDWorkbench...' -ForegroundColor Cyan
            Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe)
        }
    }
    finally {
        Pop-Location
    }
}
catch {
    Write-Error $_
    exit 1
}
