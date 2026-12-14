# CFD Workbench 0.8.0 — WSL Bash Integration Fix

## Environment established
The target machine's `bash.exe` is the WindowsApps WSL launcher and reports GNU Bash 5.2.21. The tests must therefore run their Linux scripts inside WSL, not by mixing a Windows Python process, Windows PATH separators, and a WSL Bash process.

## Changes
1. M9 mock integration now explicitly invokes `wsl.exe --cd ... -e env PATH=... bash ...` when the discovered Bash is the WindowsApps WSL launcher. It converts the temporary case, script and fake-tool directory to WSL paths and supplies a Linux-colon-separated PATH.
2. M10 mock integration likewise runs the benchmark runner inside WSL, converts repository/output/fake-tool paths, and passes environment variables in Linux path form.
3. The M10 Foundation 14 runner temporarily disables Bash `nounset` only while sourcing `/opt/openfoam14/etc/bashrc`, then restores it if it was enabled. This handles optional variables such as `ZSH_NAME` without weakening the runner's normal strict mode.
4. The M9 mock uses an explicit `/bin/bash` shebang.

## Files replaced
- tests/milestone9_post_processing_structure_test.py
- tests/milestone10_runner_mock_integration_test.py
- scripts/run-milestone10-foundation14.sh

## Scope and safety
No solver equations, numerical schemes, GUI code, VTK implementation, mesh generation or case definitions are changed. The M10 integration remains a deterministic mock-runner test, not a physical CFD benchmark.

## Installation
Back up the three files, then extract this ZIP into `C:\CFDWorkbenchNEW`, preserving paths and overwriting.

Run from PowerShell:
```powershell
cd C:\CFDWorkbenchNEW
ctest --preset windows-release --parallel 2
```

## Validation limitations
The source changes are packaged, but this environment cannot reproduce the user's WindowsApps WSL launcher and installed Foundation 14 distribution. The final acceptance run must be performed on the target Windows machine.
