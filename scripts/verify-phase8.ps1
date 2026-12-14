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
if ($ValidateCase) {
    if (-not (Test-Path -LiteralPath $CaseDirectory -PathType Container)) {
        throw "OpenFOAM case directory not found: $CaseDirectory"
    }
    if (-not (Test-Path -LiteralPath (Join-Path $CaseDirectory "system\controlDict") -PathType Leaf)) {
        throw "Selected directory is not a case: system/controlDict is missing."
    }
}

Write-Host "=== Phase 8: Windows MSVC/Qt build, tests, deployment and monitoring acceptance ===" -ForegroundColor Cyan
$phase7Verifier = Join-Path $PSScriptRoot "verify-phase7.ps1"
$params = @{ Distribution = $Distribution }
if ($QtRoot) { $params.QtRoot = $QtRoot }
if ($Launch) { $params.Launch = $true }
if ($ValidateCase) { $params.ValidateCase = $true; $params.CaseDirectory = $CaseDirectory }
if ($RunSolver) { $params.RunSolver = $true }
& $phase7Verifier @params
if ($LASTEXITCODE -ne 0) {
    throw "Phase 0-7 Windows build, tests, Qt deployment, WSL preflight or requested case validation failed."
}

if ($ValidateCase) {
    $postProcessingDirectory = Join-Path $CaseDirectory "postProcessing"
    if (-not (Test-Path -LiteralPath $postProcessingDirectory -PathType Container)) {
        Write-Warning "No postProcessing directory exists yet. Residual/continuity monitoring can still use solver output; force and boundary-flow panels will remain unavailable until the corresponding function-object data exists."
    } else {
        $tables = @(Get-ChildItem -LiteralPath $postProcessingDirectory -Filter "*.dat" -File -Recurse -ErrorAction SilentlyContinue)
        $forceTables = @($tables | Where-Object { $_.Name -match "coefficient" })
        $flowTables = @($tables | Where-Object { $_.Name -match "surfaceFieldValue|massFlow|volumeFlow" })
        Write-Host ("Post-processing tables discovered: {0}" -f $tables.Count)
        Write-Host ("Force coefficient tables: {0}" -f $forceTables.Count)
        Write-Host ("Potential boundary-flow tables: {0}" -f $flowTables.Count)
        if ($forceTables.Count -eq 0) {
            Write-Warning "No coefficient.dat table was found. Configure a forceCoeffs function object if Cd/Cl/Cm monitoring is required. This verifier does not modify the case."
        }
        if ($flowTables.Count -eq 0) {
            Write-Warning "No surfaceFieldValue/mass-flow table was found. Configure named inlet/outlet flow function objects if boundary-flow balance is required. This verifier does not infer kg/s from volumetric phi."
        }
    }
}

Write-Host "Phase 8 portable source and contract tests are included in the CMake CTest suite." -ForegroundColor Green
Write-Host "Windows GUI acceptance remains interactive: open the Residuals, Force Monitoring, Mass Balance and Simulation Progress docks during a short case run; verify unavailable data is shown as unavailable rather than zero." -ForegroundColor Yellow
Write-Host "Phase 8 verification completed." -ForegroundColor Green
