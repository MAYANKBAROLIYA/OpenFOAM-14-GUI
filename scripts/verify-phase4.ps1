[CmdletBinding()]
param(
    [string]$QtRoot = "",
    [switch]$Launch,
    [switch]$ValidateExample,
    [switch]$RunSolver,
    [string]$Distribution = "Ubuntu-24.04"
)

$ErrorActionPreference = "Stop"
if ($RunSolver -and -not $ValidateExample) {
    throw "-RunSolver requires -ValidateExample so the example case is validated and meshed first."
}
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $projectRoot

# The delegated verifier executes both windows-debug and windows-release CMake presets.
Write-Host "=== Phase 4: Windows build, tests, Qt deployment and WSL preflight ===" -ForegroundColor Cyan
$phase3Verifier = Join-Path $PSScriptRoot "verify-phase3.ps1"
$params = @{
    Distribution = $Distribution
    QtRoot = $QtRoot
    Launch = [bool]$Launch
}
& $phase3Verifier @params
if ($LASTEXITCODE -ne 0) {
    throw "Phase 3/4 Windows build, test, deployment or WSL preflight failed."
}

if ($ValidateExample) {
    $caseWindowsPath = Join-Path $projectRoot "examples\PoiseuilleChannel"
    if (-not (Test-Path $caseWindowsPath)) {
        throw "Reference case was not found: $caseWindowsPath"
    }
    $linuxScript = (& wsl.exe -d $Distribution --exec wslpath -a (Join-Path $PSScriptRoot "validate-openfoam-case.sh")).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $linuxScript) { throw "Could not convert the validation script path to WSL." }
    $linuxCase = (& wsl.exe -d $Distribution --exec wslpath -a $caseWindowsPath).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $linuxCase) { throw "Could not convert the example case path to WSL." }
    $bashArguments = @("-lc", ". /opt/openfoam14/etc/bashrc && bash `"$linuxScript`" `"$linuxCase`"")
    if ($RunSolver) {
        $bashArguments[1] += " --run"
    }
    Write-Host "=== Validate generated reference case in $Distribution ===" -ForegroundColor Cyan
    & wsl.exe -d $Distribution --exec bash @bashArguments
    if ($LASTEXITCODE -ne 0) { throw "OpenFOAM case validation failed with exit code $LASTEXITCODE." }
}

Write-Host "Phase 4 Windows build/test verification completed." -ForegroundColor Green
if (-not $ValidateExample) {
    Write-Host "Optional: rerun with -ValidateExample to execute foamDictionary, blockMesh and checkMesh in WSL." -ForegroundColor Yellow
}
