[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)] [string]$QtRoot,
    [Parameter(Mandatory = $true)] [string]$VtkDir,
    [Parameter(Mandatory = $true)] [string]$VtkBin,
    [string]$OpenCASCADEDir = "",
    [string]$OpenCASCADEBinDir = "",
    [string]$WslDistribution = "Ubuntu-24.04",
    [switch]$RunBenchmarks,
    [switch]$RunDfgCylinder,
    [switch]$Launch
)

$ErrorActionPreference = "Stop"
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $projectRoot
if ($env:OS -ne "Windows_NT") { throw "M10 native verification must run on Windows with MSVC 2022, Qt 6 and Qt6-enabled VTK." }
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
Write-Host "=== M10: configure mandatory native Qt6 + VTK application ===" -ForegroundColor Cyan
$configArgs = @("--preset", "windows-msvc2022", "-DCFDWORKBENCH_QT_ROOT=$qtRootForCMake", "-DVTK_DIR=$vtkDirForCMake", "-DCFDWORKBENCH_ENABLE_VTK=ON", "-DCFDWORKBENCH_REQUIRE_VTK=ON")
if ($OpenCASCADEDir) { $configArgs += "-DOpenCASCADE_DIR=$($OpenCASCADEDir.Replace('\','/'))" }
if ($OpenCASCADEBinDir) { $configArgs += "-DCFDWORKBENCH_OCCT_BIN_DIR=$($OpenCASCADEBinDir.Replace('\','/'))" }
& cmake @configArgs
if ($LASTEXITCODE -ne 0) { throw "M10 native CMake configuration failed." }

$previousPath = $env:PATH
$runtimeParts = @($VtkBin, (Join-Path $QtRoot "bin"))
if ($OpenCASCADEBinDir) { $runtimeParts += $OpenCASCADEBinDir }
$env:PATH = (($runtimeParts -join ";") + ";" + $previousPath)
try {
    foreach ($configuration in @("debug", "release")) {
        $title = (Get-Culture).TextInfo.ToTitleCase($configuration)
        Write-Host "=== M10 $title: complete M0-M10 native build ===" -ForegroundColor Cyan
        & cmake --build --preset "windows-$configuration" --parallel 4
        if ($LASTEXITCODE -ne 0) { throw "M10 $title build failed." }
        $testDirectory = Join-Path $projectRoot "build\windows-msvc2022"
        Write-Host "=== M10 $title: inherited + M10 regression batch 1 ===" -ForegroundColor Cyan
        & ctest --test-dir $testDirectory -C $title --output-on-failure --parallel 2 -E "^milestone10_runner_mock_integration$"
        if ($LASTEXITCODE -ne 0) { throw "M10 $title regression batch 1 failed." }
        Write-Host "=== M10 $title: staged runner integration test (direct invocation) ===" -ForegroundColor Cyan
        $cacheFile = Join-Path $testDirectory "CMakeCache.txt"
        $pythonLine = Select-String -LiteralPath $cacheFile -Pattern '^Python3_EXECUTABLE:FILEPATH=(.+)$' | Select-Object -First 1
        if ($pythonLine) { $pythonExe = $pythonLine.Matches[0].Groups[1].Value }
        else {
            $pythonCommand = Get-Command python -ErrorAction SilentlyContinue
            if (-not $pythonCommand) { throw "Python 3 was not found; CTest's M10 integration tests require it." }
            $pythonExe = $pythonCommand.Source
        }
        & $pythonExe tests/milestone10_runner_mock_integration_test.py
        if ($LASTEXITCODE -ne 0) { throw "M10 $title staged runner integration test failed." }
        $installDirectory = Join-Path $projectRoot "install\m10-$configuration"
        & cmake --install (Join-Path $projectRoot "build\windows-msvc2022") --config $title --prefix $installDirectory
        if ($LASTEXITCODE -ne 0) { throw "M10 $title install/deployment failed." }
        $application = Join-Path $installDirectory "CFDWorkbench.exe"
        if (-not (Test-Path -LiteralPath $application -PathType Leaf)) { throw "Deployed M10 $title application is missing." }
        $windeployqt = Join-Path $QtRoot "bin\windeployqt.exe"
        if (-not (Test-Path -LiteralPath $windeployqt -PathType Leaf)) { throw "Qt deployment tool not found: $windeployqt" }
        $deployArgs = @("--compiler-runtime", "--no-translations", $application)
        if ($configuration -eq "debug") { $deployArgs = @("--debug", "--compiler-runtime", "--no-translations", $application) }
        else { $deployArgs = @("--release", "--compiler-runtime", "--no-translations", $application) }
        Write-Host "=== M10 $title: deploy Qt runtime ===" -ForegroundColor Cyan
        & $windeployqt @deployArgs
        if ($LASTEXITCODE -ne 0) { throw "M10 $title windeployqt deployment failed." }
        foreach ($dll in $vtkDlls) {
            if ($dll.Name -match '^Qt[56].*\.dll$') { continue }
            Copy-Item -LiteralPath $dll.FullName -Destination $installDirectory -Force
        }
        if ($OpenCASCADEBinDir) {
            Get-ChildItem -LiteralPath $OpenCASCADEBinDir -Filter "*.dll" -File | ForEach-Object {
                Copy-Item -LiteralPath $_.FullName -Destination $installDirectory -Force
            }
        }
        Write-Host "=== M10 $title: GUI startup and widget contract smoke ===" -ForegroundColor Cyan
        & $application --self-test
        if ($LASTEXITCODE -ne 0) { throw "M10 $title GUI startup smoke failed." }
    }
} finally { $env:PATH = $previousPath }

if ($RunBenchmarks) {
    $wslExe = Get-Command wsl.exe -ErrorAction SilentlyContinue
    if (-not $wslExe) { throw "wsl.exe was not found; cannot run Foundation 14 benchmarks." }
    $wslRoot = (& wsl.exe -d $WslDistribution -- wslpath -a $projectRoot).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $wslRoot) { throw "Could not resolve the project path inside WSL distribution '$WslDistribution'." }
    # Single-quoted PowerShell text preserves the double quotes for Bash and
    # prevents PowerShell from expanding the remote Linux variable.
    $preflight = 'source /opt/openfoam14/etc/bashrc && test "$WM_PROJECT_VERSION" = 14 && command -v foamRun && command -v foamPostProcess && command -v blockMesh && command -v checkMesh'
    & wsl.exe -d $WslDistribution -- bash -lc $preflight
    if ($LASTEXITCODE -ne 0) { throw "OpenFOAM Foundation 14 is not ready in WSL '$WslDistribution'." }
    $runCommand = "cd '$wslRoot' && bash scripts/run-milestone10-foundation14.sh --only all"
    Write-Host "=== M10: real OpenFOAM Foundation 14 benchmark suite ===" -ForegroundColor Cyan
    & wsl.exe -d $WslDistribution -- bash -lc $runCommand
    if ($LASTEXITCODE -ne 0) { throw "One or more real M10 OpenFOAM benchmarks failed. Review validation-results/M10 logs." }
}

if ($RunDfgCylinder) {
    $wslExe = Get-Command wsl.exe -ErrorAction SilentlyContinue
    if (-not $wslExe) { throw "wsl.exe was not found; cannot run the optional DFG Re=20 cylinder benchmark." }
    $wslRoot = (& wsl.exe -d $WslDistribution -- wslpath -a $projectRoot).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $wslRoot) { throw "Could not resolve the project path inside WSL distribution '$WslDistribution'." }
    $dfgCommand = "cd '$wslRoot' && bash scripts/run-milestone10-dfg-cylinder.sh"
    Write-Host "=== M10: optional DFG 2D-1 Re=20 cylinder benchmark (requires Gmsh) ===" -ForegroundColor Cyan
    & wsl.exe -d $WslDistribution -- bash -lc $dfgCommand
    if ($LASTEXITCODE -ne 0) { throw "Optional DFG cylinder benchmark failed. Review validation-results/M10/dfg-cylinder-* logs." }
}

if ($Launch) {
    $debugApplication = Join-Path $projectRoot "install\m10-debug\CFDWorkbench.exe"
    Start-Process -FilePath $debugApplication -WorkingDirectory (Split-Path $debugApplication)
}
Write-Host "M10 native build, split regression batches, Qt deployment and GUI smoke passed." -ForegroundColor Green
if (-not $RunBenchmarks) {
    Write-Host "Real Foundation 14 benchmark runs were not requested. Re-run with -RunBenchmarks after verifying Ubuntu-24.04 has OpenFOAM Foundation 14." -ForegroundColor Yellow
}
if (-not $RunDfgCylinder) {
    Write-Host "Optional DFG Re=20 cylinder was not run. Use -RunDfgCylinder after installing Gmsh in WSL." -ForegroundColor Yellow
}
