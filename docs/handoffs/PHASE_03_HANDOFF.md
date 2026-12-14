# CFD Workbench — Phase 3 handoff

**Current checkpoint: Phase 3**
**Application version:** `0.4.0`
**Git tag:** `v0.4.0-phase3`
**Branch:** `main`
**Target Windows source directory:** `C:\CFDWorkbench`

## Objective

Native Windows Qt desktop CFD workbench with OpenFOAM Foundation 14 as the first solver backend, running in Ubuntu 24.04 under WSL2. The app is a graphical frontend; it does not reimplement OpenFOAM. The architecture must allow a future native C++ solver backend.

## User's verified development environment (recorded in supplied earlier handoff)

- Windows 11; target Windows 10/11 x64.
- Visual Studio 2022 Build Tools 17.14.45; MSVC 19.44.35230 x64 / v143.
- Qt 6.12.0 MSVC 2022 64-bit, installed under `C:\Qt` (kit previously detected by Qt Creator as Desktop Qt 6.12.0 MSVC2022 64bit).
- Qt Creator 20.0.2.
- CMake 3.30.5 detected by Qt Creator; system CMake previously recorded as 4.5.0-rc3. Prefer a stable CMake version.
- Ninja 1.12.1; Git 2.56.0.
- Existing WSL2 distribution `Ubuntu-24.04`, Ubuntu 24.04.5 LTS.
- OpenFOAM Foundation 14 at `/opt/openfoam14`; `~/.bashrc` previously sources `/opt/openfoam14/etc/bashrc`; expected `WM_PROJECT_VERSION=14`; expected `foamRun` at `/opt/openfoam14/platforms/linux64GccDPInt32Opt/bin/foamRun`.
- Gmsh and ParaView already installed. Do not reinstall WSL, Ubuntu, OpenFOAM, Gmsh or ParaView. Do not use MinGW.

## Architecture / implemented modules

- Qt 6 Widgets, C++17, MSVC 2022 x64, CMake, Git.
- `src/core/project_store.*`: Phase 2 Qt-independent `.cfdw` project persistence and metadata recovery.
- `src/backends/common/process_backend.h`: backend-neutral `BackendCommand` and `IProcessBackend` interface (`backendName`, `isRunning`, `launch`, `terminate`). A future native C++ solver can implement this interface.
- `src/backends/openfoam/wsl_utils.*`: pure C++ WSL output decoding, distro parsing, OpenFOAM probe parsing, Windows↔WSL path conversions, and argument-vector builder. It belongs to the portable core and has executable tests.
- `src/backends/openfoam/wsl_process_runner.*`: Qt `QProcess` WSL/OpenFOAM adapter; detects `wsl.exe`, lists distributions, probes Ubuntu/OpenFOAM 14, runs commands asynchronously, captures stdout/stderr, emits state/error/completion events, and requests stop.
- `src/ui/openfoam_panel.*`: OpenFOAM Integration dock, detect control, `foamRun -help` smoke test, stop and path conversion; does not expose WSL types from its header.
- `src/app/main_window.*`: Tools → Detect WSL / OpenFOAM, View dock toggle, Console and status-bar wiring.

Detection reads `wsl.exe --list --verbose`, prefers Ubuntu-24.04 (or first Ubuntu WSL2), verifies distro WSL version 2, reads `/etc/os-release`, sources `/opt/openfoam14/etc/bashrc`, and requires `WM_PROJECT_VERSION=14` plus a resolvable `foamRun` path.

Command execution uses `QProcess::setProgram/setArguments`; shell arguments are distinct argv elements. WSL-side wrapper sources the fixed OpenFOAM bashrc, optionally `cd`s to an absolute Linux working directory, and calls `exec "$@"`. Shell metacharacters within a command argument are not inserted into a shell script.

## Build and tests in current development environment

Portable C++ tests on Linux:

**Final results in the development container:** 72/72 C++ contract checks passed. CTest passed 4/4 targets in GCC 14.2 Debug, GCC 14.2 Release, GCC 14.2 Debug with AddressSanitizer + UndefinedBehaviorSanitizer, and Clang 17 Debug. The 4 targets are `core_contract`, `phase1_source_structure`, `phase2_project_structure`, and `phase3_openfoam_structure`. `git diff --check` passed. The final ZIP was freshly extracted; its Git tree was clean with all phase tags, and the extracted copy independently passed Debug and Release builds plus 4/4 CTest targets in each. This does not count as a native Windows GUI or WSL integration test.

```bash
cmake --preset linux-core-validation
cmake --build --preset linux-core-validation --parallel
ctest --preset linux-core-validation --output-on-failure

cmake --preset linux-core-release
cmake --build --preset linux-core-release --parallel
ctest --preset linux-core-release --output-on-failure
```

Native Windows verification:

```powershell
.\scripts\verify-phase3.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -Launch
```

The PowerShell script verifies `wsl.exe`, the specified Ubuntu distribution is WSL2, and the OpenFOAM 14 bashrc/version/foamRun path. It then configures the `windows-msvc2022` preset, builds/tests Debug and Release, deploys Qt and optionally launches the app.

Manual GUI acceptance after script success:

1. Open **Tools → Detect WSL / OpenFOAM**.
2. Confirm the dock reports WSL executable, Ubuntu 24.04 and OpenFOAM Foundation 14.
3. Click **Run foamRun -help**.
4. Confirm standard output appears, process finishes, exit code is 0, and the UI remains responsive.
5. Use path converter to map `C:\CFDWorkbench\projects` to `/mnt/c/CFDWorkbench/projects`.
6. Test a non-existent/invalid WSL distro or unavailable executable in the detection path and verify useful error output.

## Verification status and limitations

Portable C++ parsing, path-conversion, argv-construction and backend-interface tests can be run on Linux. The current runtime does not have Windows `wsl.exe`, MSVC 2022 or Qt 6.12 MSVC, so native Qt compilation/startup and real WSL/OpenFOAM command execution are not validated here. The PowerShell script/manual steps must pass on the user's Windows computer before calling the complete Phase 3 acceptance criteria verified.

Stop currently requests termination of `wsl.exe` and kills the Windows launcher after 2.5 seconds if needed; process-tree termination inside WSL is best-effort and must be hardened in Phase 7. Path conversion does not transfer files. No case generation, meshing, solver run, monitoring, visualization or CFD benchmark is included. `foamRun -help` is only an integration smoke test, not CFD or benchmark validation.

## Next phase — Phase 4: OpenFOAM case generator

Design a typed, versioned OpenFOAM 14 case configuration model, separated from UI and process runner. Generate `0/`, `constant/`, `system/`, `controlDict`, `fvSchemes`, `fvSolution`, and transport/material properties for a first simple incompressible test case. Add dictionary syntax validation / utility verification where supported. The phase must not add geometry/mesh import or engineering physics UI breadth beyond what is needed for a deterministic first generated case; those are Phase 5/6.

Preserve all earlier tags and features. Inspect Git status before modifications, add a report and updated handoff after Phase 4, and do not claim any Windows/OpenFOAM validation until executed.
