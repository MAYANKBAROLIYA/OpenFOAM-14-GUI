# OpenFOAM / WSL integration (Phase 3)

This document records the original Phase 3 Windows-to-WSL integration and the boundary leading into Phase 4 and later workflows. Current case-aware solver execution and control are documented in [`OPENFOAM_SOLVER_EXECUTION.md`](OPENFOAM_SOLVER_EXECUTION.md).

## Supported initial environment

The configured target is Windows 10/11 x64 with the MSVC 2022 x64 Qt 6 Widgets application. The first backend is OpenFOAM Foundation 14 installed in Ubuntu 24.04 under WSL2. The current user environment handoff records:

- WSL distribution: `Ubuntu-24.04`, WSL version 2.
- Ubuntu 24.04.5 LTS.
- OpenFOAM environment file: `/opt/openfoam14/etc/bashrc`.
- Expected `WM_PROJECT_VERSION`: `14`.
- Expected executable: `foamRun`.

The integration verifies these values at runtime; it does not assume that the previous machine state is still unchanged. It does not install, upgrade or modify WSL, Ubuntu or OpenFOAM.

## Component boundaries

- `src/backends/common/process_backend.h` defines `BackendCommand` and the backend-neutral `IProcessBackend` execution contract.
- `src/backends/openfoam/wsl_utils.*` contains dependency-free parsing, path conversion and command-argument construction. It is compiled into the portable core and covered by C++ tests.
- `src/backends/openfoam/wsl_process_runner.*` is the Windows/Qt adapter. It uses `QStandardPaths` to locate `wsl.exe` and `QProcess` to run commands asynchronously without blocking the GUI thread.
- `src/ui/openfoam_panel.*` presents detection, a harmless `foamRun -help` command, Stop and path conversion. It does not generate an OpenFOAM case.
- `MainWindow` exposes the integration from **Tools → Detect WSL / OpenFOAM** and adds the OpenFOAM Integration dock to the View menu. Output is shown in that dock; status and key events are also written to the Console/status bar.

A future native C++ solver can implement `IProcessBackend` without using WSL-specific types. Case generation, mesh handling and physics configuration remain separate services; Phase 7 solver execution is described in the companion guide.

## Detection sequence

1. Find `wsl.exe` (with `wsl` as a fallback executable name).
2. Run `wsl.exe --list --verbose` and parse the distribution table. The parser handles UTF-8/ASCII and UTF-16LE output, including CRLF line endings and the default-distribution marker.
3. Prefer `Ubuntu-24.04`, then fall back to the first Ubuntu distribution whose WSL version is 2.
4. Run a read-only Bash probe in the selected distribution. It reads `/etc/os-release`, sources `/opt/openfoam14/etc/bashrc` when present, and prints stable marker lines for OS ID/name, `WM_PROJECT_VERSION` and `command -v foamRun`.
5. Ubuntu detection and OpenFOAM readiness are tracked separately: the UI can report Ubuntu successfully even when OpenFOAM is missing or its bashrc cannot be loaded. OpenFOAM is marked ready only when the OS identifies as Ubuntu, the OpenFOAM version is exactly `14`, and `foamRun` resolves to a path. A missing or failing OpenFOAM bashrc is reported through stderr and the environment diagnostic.

The shell probe does not interpolate user-supplied paths or commands into its script. It uses a fixed script and stable output markers.

## Command execution and argument safety

`WslProcessRunner` starts `wsl.exe` with `QProcess::setProgram()` and `setArguments()`. It does not build a single Windows command-line string. The WSL-side wrapper sources the known OpenFOAM environment file, optionally changes to an absolute WSL working directory, then calls `exec "$@"`. Executable and argument values are passed as distinct argv elements; shell metacharacters in an argument are therefore data, not shell syntax.

The Phase 3 UI originally exposed `foamRun -help` as its first read-only smoke test. Phase 7 adds case-aware `foamRun` execution; see [`OPENFOAM_SOLVER_EXECUTION.md`](OPENFOAM_SOLVER_EXECUTION.md).

Standard output and standard error are read asynchronously, emitted independently and retained in bounded memory buffers. Generic short utility commands still use best-effort termination of the Windows `wsl.exe` launcher. Solver runs use the Phase 7 supervised WSL child-PID mechanism: SIGTERM followed by an eight-second SIGKILL escalation attempt. This does not manage MPI process trees or implement pause/resume. Refer to [`OPENFOAM_SOLVER_EXECUTION.md`](OPENFOAM_SOLVER_EXECUTION.md) for the current solver path and limitations.

## Windows / WSL path conversion

- `C:\\CFDWorkbench\\case` converts to `/mnt/c/CFDWorkbench/case`.
- `/mnt/c/CFDWorkbench/case` converts to `C:\\CFDWorkbench\\case`.
- `/home/user/case` converts to `\\\\wsl.localhost\\Ubuntu-24.04\\home\\user\\case`.
- A WSL UNC path is accepted only when its distribution name matches the selected distribution.

Path conversion itself does not create, copy or synchronize files. It is a representation conversion only. File-transfer and shared-project-folder workflows are future integration tasks.

## Build and verify on Windows

From PowerShell at the repository root:

```powershell
.\scripts\verify-phase3.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -Launch
```

Optionally pass `-Distribution "Ubuntu-24.04"` when using a different Ubuntu distribution name. The script:

- checks that `wsl.exe` is available;
- verifies the selected distribution is WSL2;
- probes Ubuntu and OpenFOAM Foundation 14;
- configures the Visual Studio 2022 x64 CMake preset;
- builds and tests Debug and Release;
- deploys the Qt runtime dependencies to `install/phase3-debug` and `install/phase3-release`;
- launches the Debug build when `-Launch` is supplied.

The final GUI acceptance action is:

1. Start the application.
2. Select **Tools → Detect WSL / OpenFOAM**.
3. Confirm Ubuntu 24.04 and OpenFOAM Foundation 14 are shown.
4. In the OpenFOAM Integration dock, select **Run foamRun -help**.
5. Confirm stdout appears in the output panel and the command reports exit code 0.
6. Verify an intentionally incorrect command/path produces a visible error without freezing the main window.

## Scope and limitations

- The integration is implemented for the configured WSL2 Ubuntu / OpenFOAM Foundation 14 environment; other Linux distributions or OpenFOAM distributions are not a supported initial target.
- Detection and command execution have not been executed in this Linux development container because it has no Windows `wsl.exe`, MSVC or Qt MSVC desktop runtime. The portable C++ parsers/path converter and their test fixtures are executable and tested here. Native Windows Qt compilation and actual WSL/OpenFOAM command execution remain pending the Windows verification script.
- The original Phase 3 scope did not generate dictionaries or mesh folders. Later phases add case generation, mesh/physics workflows and case execution. Live residual monitoring and field visualization remain later phases.
- A successful `foamRun -help` is only an executable smoke test. A successful case process exit alone is not benchmark validation or proof of physical correctness.
