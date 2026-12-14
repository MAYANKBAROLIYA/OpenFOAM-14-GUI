[CmdletBinding()]
param(
    [switch]$ForceReinstall
)

$ErrorActionPreference = 'Stop'
$toolRoot = (Resolve-Path $PSScriptRoot).Path
$requirements = Join-Path $toolRoot 'requirements.txt'
$localAppData = $env:LOCALAPPDATA
if ([string]::IsNullOrWhiteSpace($localAppData)) {
    throw 'LOCALAPPDATA is not defined. Run this script from a normal Windows user session.'
}
if (-not (Test-Path $requirements -PathType Leaf)) {
    throw "ShipMesher requirements file is missing: $requirements"
}

$pyLauncher = Get-Command 'py.exe' -ErrorAction SilentlyContinue
if (-not $pyLauncher) {
    $pyLauncher = Get-Command 'py' -ErrorAction SilentlyContinue
}

$basePython = $null
$baseVersion = $null
$baseBits = $null
$probeCode = "import struct,sys; print(sys.executable); print(f'{sys.version_info.major}.{sys.version_info.minor}'); print(struct.calcsize('P'))"
$supportedVersions = @('3.13', '3.12', '3.11', '3.10')

# Use an already-installed interpreter. Prefer 3.13 because this project pins
# CadQuery 2.8.0/OCP 7.9.3.1 for its Windows CPython 3.13 wheel. The requirements
# file automatically chooses CadQuery 2.6.1 when falling back to Python 3.10.
if ($pyLauncher) {
    foreach ($version in $supportedVersions) {
        $baseInfo = @(& $pyLauncher.Source "-$version" -c $probeCode 2>$null)
        if ($LASTEXITCODE -eq 0 -and $baseInfo.Count -ge 3) {
            $candidatePython = [string]$baseInfo[0]
            $candidateVersion = [string]$baseInfo[1]
            $candidateBits = [string]$baseInfo[2]
            if ($candidateVersion -eq $version -and $candidateBits -eq '8' -and
                (Test-Path $candidatePython -PathType Leaf)) {
                $basePython = $candidatePython
                $baseVersion = $candidateVersion
                $baseBits = $candidateBits
                break
            }
        }
    }
}

# Also support installations without the Python Launcher, as long as a
# compatible interpreter can be found directly on PATH.
if (-not $basePython) {
    foreach ($commandName in @('python3.13', 'python3.12', 'python3.11', 'python3.10', 'python')) {
        $candidateCommand = Get-Command $commandName -ErrorAction SilentlyContinue
        if (-not $candidateCommand) { continue }
        $baseInfo = @(& $candidateCommand.Source -c $probeCode 2>$null)
        if ($LASTEXITCODE -eq 0 -and $baseInfo.Count -ge 3) {
            $candidatePython = [string]$baseInfo[0]
            $candidateVersion = [string]$baseInfo[1]
            $candidateBits = [string]$baseInfo[2]
            if ($supportedVersions -contains $candidateVersion -and $candidateBits -eq '8' -and
                (Test-Path $candidatePython -PathType Leaf)) {
                $basePython = $candidatePython
                $baseVersion = $candidateVersion
                $baseBits = $candidateBits
                break
            }
        }
    }
}

if (-not $basePython) {
    throw 'No compatible 64-bit CPython was found. ShipMesher supports existing Python 3.10, 3.11, 3.12 or 3.13 installations. Python 3.13 is preferred when available; Python 3.10 uses the compatibility CadQuery pin in requirements.txt. Install nothing else until checking `py -0p` and PATH.'
}
Write-Host "Using existing CPython $baseVersion x64: $basePython" -ForegroundColor Cyan

$venvDirectory = Join-Path $localAppData 'CFDWorkbench\ShipMesher\venv'
$venvPython = Join-Path $venvDirectory 'Scripts\python.exe'
New-Item -ItemType Directory -Force -Path (Split-Path $venvDirectory -Parent) | Out-Null

$recreateVenv = -not (Test-Path $venvPython -PathType Leaf)
if (-not $recreateVenv) {
    $existingVenvInfo = @(& $venvPython -c $probeCode 2>$null)
    if ($LASTEXITCODE -ne 0 -or $existingVenvInfo.Count -lt 3 -or
        -not ($supportedVersions -contains [string]$existingVenvInfo[1]) -or
        [string]$existingVenvInfo[2] -ne '8') {
        $recreateVenv = $true
    }
}
if ($recreateVenv) {
    if (Test-Path $venvDirectory) {
        Write-Host 'Replacing the incompatible managed ShipMesher environment...' -ForegroundColor Yellow
        Remove-Item -LiteralPath $venvDirectory -Recurse -Force
    }
    Write-Host "Creating isolated ShipMesher environment with CPython ${baseVersion}: $venvDirectory" -ForegroundColor Cyan
    & $basePython -m venv $venvDirectory
    if ($LASTEXITCODE -ne 0) { throw 'Python venv creation failed.' }
}

if ($ForceReinstall) {
    Write-Host 'Force-reinstalling ShipMesher dependencies...' -ForegroundColor Cyan
    & $venvPython -m pip install --upgrade --force-reinstall -r $requirements
}
else {
    Write-Host 'Installing/updating ShipMesher dependencies...' -ForegroundColor Cyan
    & $venvPython -m pip install --upgrade pip
    if ($LASTEXITCODE -ne 0) { throw 'pip upgrade failed.' }
    & $venvPython -m pip install --upgrade -r $requirements
}
if ($LASTEXITCODE -ne 0) {
    throw 'ShipMesher dependency installation failed. Check the pip output and network/wheel availability.'
}

$validation = "import struct,sys; assert sys.version_info[:2] in ((3,10),(3,11),(3,12),(3,13)); assert struct.calcsize('P') == 8; import cadquery,numpy,trimesh; from pyparsing import DelimitedList; print('ShipMesher environment OK:', sys.executable)"
& $venvPython -c $validation
if ($LASTEXITCODE -ne 0) {
    throw 'ShipMesher dependency validation failed after installation. Use -ForceReinstall to repair the managed environment.'
}

Write-Host "`nShipMesher is ready (CPython $baseVersion x64). Select this interpreter in CFDWorkbench:" -ForegroundColor Green
Write-Host $venvPython -ForegroundColor Green
