[CmdletBinding()]
param(
    [string]$QtRoot = "",
    [switch]$Launch,
    [string]$Distribution = "Ubuntu-24.04",
    [switch]$ValidateGmshConversion,
    [string]$GmshMeshPath = "",
    [string]$CaseDirectory = ""
)

$ErrorActionPreference = "Stop"
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $projectRoot

if ($ValidateGmshConversion -and (-not $GmshMeshPath -or -not $CaseDirectory)) {
    throw "-ValidateGmshConversion requires both -GmshMeshPath and -CaseDirectory."
}

Write-Host "=== Phase 5: Windows Debug/Release build, tests, deployment and WSL preflight ===" -ForegroundColor Cyan
$phase4Verifier = Join-Path $PSScriptRoot "verify-phase4.ps1"
$params = @{
    Distribution = $Distribution
    QtRoot = $QtRoot
    Launch = [bool]$Launch
}
& $phase4Verifier @params
if ($LASTEXITCODE -ne 0) { throw "Phase 4/5 Windows build, test, deployment or WSL preflight failed." }

if ($ValidateGmshConversion) {
    if (-not (Test-Path -LiteralPath $GmshMeshPath -PathType Leaf)) { throw "Gmsh mesh file not found: $GmshMeshPath" }
    if (-not (Test-Path -LiteralPath (Join-Path $CaseDirectory "system") -PathType Container)) {
        throw "CaseDirectory must contain system/: $CaseDirectory"
    }
    $linuxMesh = (& wsl.exe -d $Distribution --exec wslpath -a $GmshMeshPath).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $linuxMesh) { throw "Could not convert Gmsh mesh path to WSL." }
    $linuxCase = (& wsl.exe -d $Distribution --exec wslpath -a $CaseDirectory).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $linuxCase) { throw "Could not convert OpenFOAM case path to WSL." }

    $script = '. /opt/openfoam14/etc/bashrc && test "${WM_PROJECT_VERSION:-}" = 14 && cd "$1" && gmshToFoam "$2" && checkMesh'
    Write-Host "=== Foundation 14 Gmsh-to-OpenFOAM conversion + checkMesh ===" -ForegroundColor Cyan
    & wsl.exe -d $Distribution --exec bash -c $script cfdworkbench $linuxCase $linuxMesh
    if ($LASTEXITCODE -ne 0) { throw "gmshToFoam/checkMesh failed with exit code $LASTEXITCODE." }
    Write-Host "Gmsh conversion and OpenFOAM checkMesh completed. Inspect the utility output for quality warnings." -ForegroundColor Green
}

Write-Host "Phase 5 verification script completed." -ForegroundColor Green
if (-not $ValidateGmshConversion) {
    Write-Host "Optional integration check: rerun with -ValidateGmshConversion -GmshMeshPath <file.msh> -CaseDirectory <case> after selecting a real Gmsh mesh and case." -ForegroundColor Yellow
}
