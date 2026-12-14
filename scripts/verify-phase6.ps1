[CmdletBinding()]
param(
    [string]$QtRoot = "",
    [switch]$Launch,
    [string]$Distribution = "Ubuntu-24.04",
    [switch]$ValidateCase,
    [string]$CaseDirectory = "",
    [switch]$CheckMesh
)

$ErrorActionPreference = "Stop"
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $projectRoot

if ($ValidateCase -and -not $CaseDirectory) {
    throw "-ValidateCase requires -CaseDirectory <OpenFOAM case path>."
}
if ($CheckMesh -and -not $ValidateCase) {
    throw "-CheckMesh requires -ValidateCase."
}

Write-Host "=== Phase 6: Windows Qt/MSVC build, tests, deploy and WSL preflight ===" -ForegroundColor Cyan
$phase5Verifier = Join-Path $PSScriptRoot "verify-phase5.ps1"
$params = @{
    Distribution = $Distribution
    QtRoot = $QtRoot
    Launch = [bool]$Launch
}
& $phase5Verifier @params
if ($LASTEXITCODE -ne 0) { throw "Phase 3-5 Windows build, test, deployment or WSL preflight failed." }

if ($ValidateCase) {
    if (-not (Test-Path -LiteralPath $CaseDirectory -PathType Container)) {
        throw "OpenFOAM case directory not found: $CaseDirectory"
    }
    $linuxScript = (& wsl.exe -d $Distribution --exec wslpath -a (Join-Path $PSScriptRoot "validate-phase6-physics.sh")).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $linuxScript) { throw "Could not convert Phase 6 validation script path to WSL." }
    $linuxCase = (& wsl.exe -d $Distribution --exec wslpath -a $CaseDirectory).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $linuxCase) { throw "Could not convert case path to WSL." }
    Write-Host "=== Foundation 14 physics dictionary validation ===" -ForegroundColor Cyan
    if ($CheckMesh) {
        $bashCommand = '. /opt/openfoam14/etc/bashrc && bash "$1" "$2" --check-mesh'
        & wsl.exe -d $Distribution --exec bash -c $bashCommand cfdworkbench $linuxScript $linuxCase
    } else {
        $bashCommand = '. /opt/openfoam14/etc/bashrc && bash "$1" "$2"'
        & wsl.exe -d $Distribution --exec bash -c $bashCommand cfdworkbench $linuxScript $linuxCase
    }
    if ($LASTEXITCODE -ne 0) { throw "Foundation 14 Phase 6 validation failed with exit code $LASTEXITCODE." }
}

Write-Host "Phase 6 verification script completed." -ForegroundColor Green
if (-not $ValidateCase) {
    Write-Host "Optional target-machine check: rerun with ValidateCase and CaseDirectory; add CheckMesh if required." -ForegroundColor Yellow
}
