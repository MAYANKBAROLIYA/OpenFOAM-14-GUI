$ErrorActionPreference = 'Stop'

$projectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$cmakeFile = Join-Path $projectRoot 'CMakeLists.txt'
if (-not (Test-Path -LiteralPath $cmakeFile -PathType Leaf)) {
    throw "CMakeLists.txt was not found. Extract this patch into the CFDWorkbench project root, then run INSTALL_FIX.ps1 again."
}

$relativeFiles = @(
    'src\app\main_window.cpp',
    'src\ui\results_viewport_stub.cpp'
)
$payloadRoot = Join-Path $projectRoot 'PATCH_FILES'

# Validate every source and destination before touching the project.
foreach ($relativePath in $relativeFiles) {
    $payload = Join-Path $payloadRoot $relativePath
    $target = Join-Path $projectRoot $relativePath
    if (-not (Test-Path -LiteralPath $payload -PathType Leaf)) {
        throw "Patch payload is missing: $payload"
    }
    if (-not (Test-Path -LiteralPath $target -PathType Leaf)) {
        throw "Project source file is missing: $target. This patch is intended for the M17.3 source tree."
    }
}

$stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
$backupRoot = Join-Path $projectRoot ("backup_before_M17_3_build_fix_" + $stamp)
New-Item -ItemType Directory -Path $backupRoot -Force | Out-Null

foreach ($relativePath in $relativeFiles) {
    $payload = Join-Path $payloadRoot $relativePath
    $target = Join-Path $projectRoot $relativePath
    $backup = Join-Path $backupRoot $relativePath
    $backupParent = Split-Path -Parent $backup
    New-Item -ItemType Directory -Path $backupParent -Force | Out-Null
    Copy-Item -LiteralPath $target -Destination $backup -Force
    Copy-Item -LiteralPath $payload -Destination $target -Force
    Write-Host "Updated $relativePath"
}

Write-Host ''
Write-Host 'M17.3 compile-fix patch applied.' -ForegroundColor Green
Write-Host "Original files backed up to: $backupRoot"
Write-Host 'Next: cmake --build build --config Release --parallel'
