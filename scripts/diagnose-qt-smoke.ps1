
[CmdletBinding()]
param(
    [string]$Configuration = "Debug",
    [string]$BuildDirectory = "build/windows-msvc2022",
    [string]$OutputFile = "qt_widgets_startup_smoke_$Configuration.log"
)

$ErrorActionPreference = "Continue"

$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$buildPath = Join-Path $projectRoot $BuildDirectory
$logPath = Join-Path $projectRoot $OutputFile
$executablePath = Join-Path (Join-Path $buildPath $Configuration) "CFDWorkbench.exe"
$startedAt = Get-Date

if (-not (Test-Path (Join-Path $buildPath "CTestTestfile.cmake"))) {
    throw "CTest build directory not found: $buildPath. Build/configure the project first."
}

if (-not (Test-Path $executablePath)) {
    throw "CFDWorkbench executable not found: $executablePath. Build the application first."
}

Push-Location $projectRoot

try {
    "=== CFDWorkbench Qt startup smoke diagnostic ===" | Set-Content -Path $logPath
    "Started: $($startedAt.ToString('o'))" | Add-Content -Path $logPath
    "Configuration: $Configuration" | Add-Content -Path $logPath
    "Build directory: $buildPath" | Add-Content -Path $logPath
    "Executable: $executablePath" | Add-Content -Path $logPath
    "" | Add-Content -Path $logPath

    Write-Host "Running only qt_widgets_startup_smoke; full output -> $logPath"

    & ctest --test-dir $buildPath `
        -C $Configuration `
        -R "^qt_widgets_startup_smoke$" `
        --output-on-failure -VV 2>&1 |
        Tee-Object -FilePath $logPath -Append

    $testExitCode = $LASTEXITCODE

    "" | Add-Content -Path $logPath
    "CTest exit code: $testExitCode" | Add-Content -Path $logPath
    "" | Add-Content -Path $logPath

    "=== Recent Windows Application Error / WER events ===" |
        Add-Content -Path $logPath

    try {
        $events = Get-WinEvent -FilterHashtable @{
            LogName = "Application"
            StartTime = $startedAt.AddSeconds(-5)
        } -ErrorAction Stop |
        Where-Object {
            $_.ProviderName -in @(
                "Application Error",
                "Windows Error Reporting"
            ) -or $_.Id -in @(1000, 1001)
        } |
        Select-Object -First 12

        if ($events) {
            foreach ($event in $events) {
                (
                    "--- {0} | {1} | Event {2} ---`r`n{3}" -f
                    $event.TimeCreated,
                    $event.ProviderName,
                    $event.Id,
                    $event.Message
                ) | Add-Content -Path $logPath
            }
        }
        else {
            "No matching Application Error / WER events were found in the diagnostic interval." |
                Add-Content -Path $logPath
        }
    }
    catch {
        "Unable to read the Application event log: $($_.Exception.Message)" |
            Add-Content -Path $logPath
    }

    Write-Host "Diagnostic log saved to: $logPath"
    exit $testExitCode
}
finally {
    Pop-Location
}
