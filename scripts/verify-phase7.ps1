[CmdletBinding()]
param(
    [string]$QtRoot = "",
    [string]$Distribution = "Ubuntu-24.04",
    [switch]$Launch,
    [switch]$ValidateCase,
    [switch]$RunSolver,
    [string]$CaseDirectory = ""
)

$ErrorActionPreference = "Stop"
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $projectRoot

if (($ValidateCase -or $RunSolver) -and -not $CaseDirectory) {
    throw "-ValidateCase/-RunSolver requires -CaseDirectory <OpenFOAM case path>."
}
if ($RunSolver) { $ValidateCase = $true }

Write-Host "=== Phase 7: Windows MSVC/Qt verification + solver execution checks ===" -ForegroundColor Cyan
$phase6Verifier = Join-Path $PSScriptRoot "verify-phase6.ps1"
$params = @{
    Distribution = $Distribution
    QtRoot = $QtRoot
    Launch = [bool]$Launch
}
& $phase6Verifier @params
if ($LASTEXITCODE -ne 0) { throw "Phase 0-6 Windows build, tests, deployment or WSL preflight failed." }

if ($ValidateCase) {
    if (-not (Test-Path -LiteralPath $CaseDirectory -PathType Container)) {
        throw "OpenFOAM case directory not found: $CaseDirectory"
    }
    $linuxScript = (& wsl.exe -d $Distribution --exec wslpath -a (Join-Path $PSScriptRoot "validate-phase7-solver.sh")).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $linuxScript) { throw "Could not convert Phase 7 validation script path to WSL." }
    $linuxCase = (& wsl.exe -d $Distribution --exec wslpath -a $CaseDirectory).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $linuxCase) { throw "Could not convert OpenFOAM case path to WSL." }

    Write-Host "=== Foundation 14 solver preflight ===" -ForegroundColor Cyan
    if ($RunSolver) {
        Write-Warning "This will execute the selected case to its own controlDict stopAt/endTime. It may run for a long time and write result time directories."
        $confirmation = Read-Host "Type RUN to execute foamRun"
        if ($confirmation -ne "RUN") { throw "Solver run cancelled by user." }
        & wsl.exe -d $Distribution --exec bash $linuxScript $linuxCase --run
    } else {
        & wsl.exe -d $Distribution --exec bash $linuxScript $linuxCase
    }
    if ($LASTEXITCODE -ne 0) { throw "Foundation 14 Phase 7 validation failed with exit code $LASTEXITCODE." }
}

Write-Host "Phase 7 verification completed." -ForegroundColor Green
if (-not $ValidateCase) {
    Write-Host "Optional target-machine checks: use ValidateCase with a case directory; add RunSolver only when you explicitly want to execute the case." -ForegroundColor Yellow
}
