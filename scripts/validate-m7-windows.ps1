[CmdletBinding()]
param(
    [string]$QtRoot = "C:\Qt\6.12.0\msvc2022_64",
    [string]$VtkDir = "C:\VTK\install\lib\cmake\vtk-9.4",
    [string]$OpenCascadeDir = "",
    [int]$Parallel = 4
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$logDir = Join-Path $repo 'validation\windows-m7'
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$transcript = Join-Path $logDir ('validation-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '.log')
Start-Transcript -Path $transcript -Force | Out-Null
Push-Location $repo

function Invoke-Checked([string]$Exe, [string[]]$Arguments, [string]$Label) {
    Write-Host "`n=== $Label ===" -ForegroundColor Cyan
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Label failed with exit code $LASTEXITCODE"
    }
}

try {
    if (-not (Test-Path (Join-Path $QtRoot 'lib\cmake\Qt6\Qt6Config.cmake'))) {
        throw "Qt6Config.cmake not found under QtRoot: $QtRoot"
    }
    $vtkConfig = @('VTKConfig.cmake', 'vtk-config.cmake') |
        ForEach-Object { Join-Path $VtkDir $_ } |
        Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } |
        Select-Object -First 1
    if (-not $vtkConfig) {
        throw "Neither VTKConfig.cmake nor vtk-config.cmake was found: $VtkDir"
    }
    Write-Host "Using VTK package configuration: $vtkConfig"

    $configureArgs = @(
        '--preset', 'windows-msvc2022',
        '-DCFDWORKBENCH_BUILD_GUI=ON',
        '-DBUILD_TESTING=ON',
        '-DCFDWORKBENCH_ENABLE_VTK=ON',
        '-DCFDWORKBENCH_REQUIRE_VTK=ON',
        "-DCFDWORKBENCH_QT_ROOT=$QtRoot",
        "-DQt6_DIR=$(Join-Path $QtRoot 'lib\cmake\Qt6')",
        "-DVTK_DIR=$VtkDir"
    )
    if (-not [string]::IsNullOrWhiteSpace($OpenCascadeDir)) {
        $configureArgs += "-DOpenCASCADE_DIR=$OpenCascadeDir"
    }
    Invoke-Checked 'cmake' $configureArgs 'Configure Windows MSVC 2022 / Qt / VTK'

    foreach ($configuration in @('Debug', 'Release')) {
        $buildDir = Join-Path $repo 'build\windows-msvc2022'
        Invoke-Checked 'cmake' @('--build', $buildDir, '--config', $configuration, '--parallel', "$Parallel") "Build all $configuration targets"
        Invoke-Checked 'ctest' @('--test-dir', $buildDir, '-C', $configuration, '--output-on-failure', '--timeout', '180') "Run all $configuration tests"
        $exe = Join-Path $buildDir "$configuration\CFDWorkbench.exe"
        if (-not (Test-Path $exe)) { throw "$configuration executable was not produced: $exe" }
        Invoke-Checked $exe @('--self-test') "$configuration GUI runtime smoke test"
        $vtkQt = Join-Path (Split-Path $exe) 'vtkGUISupportQt-9.4.dll'
        if (-not (Test-Path $vtkQt)) {
            throw "VTK Qt support runtime DLL was not deployed beside the application: $vtkQt"
        }
    }

    Write-Host "`nWindows M7 build, test and GUI smoke checks completed. Log: $transcript" -ForegroundColor Green
    Write-Host 'This script does not replace real WSL/OpenFOAM transient-case and benchmark validation.'
} finally {
    Pop-Location
    Stop-Transcript | Out-Null
}
