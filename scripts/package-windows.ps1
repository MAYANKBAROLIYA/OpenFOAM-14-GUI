[CmdletBinding()]
param(
    [string]$QtRoot = 'C:/Qt/6.12.0/msvc2022_64',
    [string]$VtkDir = 'C:/VTK/install/lib/cmake/vtk-9.4',
    [string]$OpenCASCADEDir = '',
    [ValidateRange(1, 64)]
    [int]$Parallel = 2
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$buildScript = Join-Path $PSScriptRoot 'build-test-windows.ps1'
$buildDir = Join-Path $repo 'build/windows-msvc2022'
$releaseDir = Join-Path $buildDir 'Release'
$sourceExe = Join-Path $releaseDir 'CFDWorkbench.exe'
$qtBin = Join-Path $QtRoot 'bin'
$windeployqt = Join-Path $qtBin 'windeployqt.exe'
$distDir = Join-Path $repo 'dist'
$packageName = 'CFDWorkbench-0.8.0-beta-windows-x64'
$packageDir = Join-Path $distDir $packageName
$packageZip = Join-Path $distDir ($packageName + '.zip')

function Invoke-Checked {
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
        throw 'This packaging script must be run on Windows from a Visual Studio 2022 x64 Developer PowerShell.'
    }
    if (-not (Test-Path -LiteralPath $windeployqt -PathType Leaf)) {
        throw "windeployqt.exe was not found at '$windeployqt'. Supply the Qt 6.12 MSVC x64 kit using -QtRoot."
    }

    $buildArguments = @('-QtRoot', $QtRoot, '-VtkDir', $VtkDir, '-Parallel', "$Parallel")
    if (-not [string]::IsNullOrWhiteSpace($OpenCASCADEDir)) {
        $buildArguments += @('-OpenCASCADEDir', $OpenCASCADEDir)
    }
    Invoke-Checked -Executable 'powershell.exe' -Arguments (@('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $buildScript) + $buildArguments) -Description 'Windows Release build and complete CTest suite'

    if (-not (Test-Path -LiteralPath $sourceExe -PathType Leaf)) {
        throw "The tested Release executable was not found: $sourceExe"
    }

    if (Test-Path -LiteralPath $packageDir) {
        Remove-Item -LiteralPath $packageDir -Recurse -Force
    }
    if (Test-Path -LiteralPath $packageZip) {
        Remove-Item -LiteralPath $packageZip -Force
    }
    New-Item -ItemType Directory -Path $packageDir -Force | Out-Null

    Copy-Item -LiteralPath $sourceExe -Destination $packageDir

    # The CMake post-build steps deploy VTK/OCCT and their runtime dependencies
    # beside CFDWorkbench.exe. Copy every DLL from that verified build output.
    $runtimeDlls = @(Get-ChildItem -LiteralPath $releaseDir -Filter '*.dll' -File)
    if ($runtimeDlls.Count -eq 0) {
        throw "No runtime DLLs were found beside the built executable in '$releaseDir'. Refusing to create an incomplete package."
    }
    foreach ($dll in $runtimeDlls) {
        Copy-Item -LiteralPath $dll.FullName -Destination $packageDir
    }

    # Preserve plugin trees deployed by Qt/CMake (platforms includes qwindows.dll).
    $pluginDirectories = @('platforms', 'imageformats', 'iconengines', 'styles', 'networkinformation', 'tls', 'generic', 'multimedia', 'sqldrivers')
    foreach ($name in $pluginDirectories) {
        $sourcePluginDir = Join-Path $releaseDir $name
        if (Test-Path -LiteralPath $sourcePluginDir -PathType Container) {
            Copy-Item -LiteralPath $sourcePluginDir -Destination $packageDir -Recurse
        }
    }

    # Run windeployqt against the package copy as a final Qt dependency pass.
    Invoke-Checked -Executable $windeployqt -Arguments @(
        '--no-translations', '--compiler-runtime', '--dir', $packageDir, (Join-Path $packageDir 'CFDWorkbench.exe')
    ) -Description 'Qt runtime/plugin deployment'

    $shipMesherSource = Join-Path $repo 'tools/ShipMesher'
    if (-not (Test-Path -LiteralPath (Join-Path $shipMesherSource 'main.py') -PathType Leaf)) {
        throw 'The bundled ShipMesher source is incomplete (tools/ShipMesher/main.py is missing).'
    }
    $toolsDir = Join-Path $packageDir 'tools'
    New-Item -ItemType Directory -Path $toolsDir -Force | Out-Null
    Copy-Item -LiteralPath $shipMesherSource -Destination $toolsDir -Recurse
    Get-ChildItem -LiteralPath (Join-Path $toolsDir 'ShipMesher') -Directory -Recurse |
        Where-Object { $_.Name -in @('__pycache__', '.pytest_cache') } |
        Sort-Object FullName -Descending |
        ForEach-Object { Remove-Item -LiteralPath $_.FullName -Recurse -Force }
    Get-ChildItem -LiteralPath (Join-Path $toolsDir 'ShipMesher') -File -Recurse -Filter '*.pyc' |
        Remove-Item -Force

    $docsDir = Join-Path $packageDir 'docs'
    New-Item -ItemType Directory -Path $docsDir -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $repo 'README.md') -Destination $packageDir
    Copy-Item -LiteralPath (Join-Path $repo 'docs/USER_MANUAL.md') -Destination $docsDir
    Copy-Item -LiteralPath (Join-Path $repo 'tools/ShipMesher/README.md') -Destination (Join-Path $docsDir 'SHIPMESHER_BETA.md')

    $pluginPath = Join-Path $packageDir 'platforms/qwindows.dll'
    if (-not (Test-Path -LiteralPath $pluginPath -PathType Leaf)) {
        throw "Qt Windows platform plugin is missing from the package: $pluginPath"
    }
    $packagedExe = Join-Path $packageDir 'CFDWorkbench.exe'
    if (-not (Test-Path -LiteralPath $packagedExe -PathType Leaf)) {
        throw 'CFDWorkbench.exe is missing from the package output.'
    }
    if (-not (Test-Path -LiteralPath (Join-Path $packageDir 'tools/ShipMesher/setup_python.ps1') -PathType Leaf)) {
        throw 'ShipMesher setup script is missing from the package.'
    }

    @'
CFD Workbench 0.8.0 — Windows x64 development package

1. Extract the complete package folder to a writable local directory.
2. Do not move CFDWorkbench.exe away from its DLLs or the platforms folder.
3. CFD Workbench requires WSL2, Ubuntu 24.04 and OpenFOAM Foundation 14 for solver workflows.
4. Use Tools > Detect WSL / OpenFOAM after launch.
5. ShipMesher is Beta and requires 64-bit CPython 3.10–3.13. Run:
   powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\ShipMesher\setup_python.ps1
6. Read docs\USER_MANUAL.md before generating/running cases.
7. Use a separate case directory for every independent simulation configuration.

The application package does not bundle WSL, Ubuntu, OpenFOAM or Gmsh.
'@ | Set-Content -LiteralPath (Join-Path $packageDir 'FIRST_RUN.txt') -Encoding UTF8

    New-Item -ItemType Directory -Path $distDir -Force | Out-Null
    Compress-Archive -Path (Join-Path $packageDir '*') -DestinationPath $packageZip -CompressionLevel Optimal
    $hash = (Get-FileHash -LiteralPath $packageZip -Algorithm SHA256).Hash.ToLowerInvariant()
    Set-Content -LiteralPath ($packageZip + '.sha256') -Value "$hash  $([IO.Path]::GetFileName($packageZip))" -Encoding ASCII

    Write-Host "`nPackage created:" -ForegroundColor Green
    Write-Host "  Folder: $packageDir"
    Write-Host "  ZIP:    $packageZip"
    Write-Host "  SHA256: $hash"
    Write-Host 'The package still requires a clean-machine launch and WSL/OpenFOAM acceptance check before public release.' -ForegroundColor Yellow
}
catch {
    Write-Error $_
    exit 1
}
