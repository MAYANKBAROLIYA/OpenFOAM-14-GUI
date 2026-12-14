# Phase 8 Report — Live Solver Monitoring

**Application version:** `0.9.0`
**Release tag:** `v0.9.0-phase8`
**Parent checkpoint:** `v0.8.0-phase7` (`586ed96`)
**Scope:** observe a running OpenFOAM Foundation 14 case and present solver convergence-related output and available post-processing history without changing the solver or case setup.

## 1. Objective

Phase 8 turns the Phase 1 monitoring dock placeholders into functional, non-invasive panels while retaining the Phase 0–7 architecture. OpenFOAM remains the numerical solver and is launched by the existing Phase 7 backend. No in-Workbench CFD equations or solver algorithms were introduced.

## 2. Implemented

### 2.1 Qt-independent monitoring service

New files: `src/backends/openfoam/solver_monitoring.h/.cpp`.

- Incremental stdout/stderr text parsing for `Time =`, field initial/final residuals and linear solver iteration counts.
- Continuity parsing for local, global and cumulative continuity errors.
- Parsing of standard OpenFOAM ASCII `postProcessing/**/*.dat` tables.
- Discovery of force coefficients (`Cd`, `Cl`, and `CmPitch`/`Cm`) and provenance by function-object name.
- Discovery of declared mass-flow, volumetric-flow and named inlet/outlet data.
- Synchronous signed inlet/outlet flux-balance summary, with strict type/time consistency checks.
- Finite-number filtering, bounded histories, bounded file scanning and explicit unavailable-data behavior.

### 2.2 Qt monitoring UI

New files: `src/ui/solver_monitoring_widgets.h/.cpp`.

- Residual history plot with logarithmic y-axis, latest residuals and iteration counts.
- Continuity history plot and optional relative boundary-flow imbalance.
- Force coefficient history for available `Cd`, `Cl` and pitching moment.
- Simulation process state, current time and controlDict-based time-progress estimate.
- Empty/unavailable states explicitly state when the case has not emitted the required data.

### 2.3 Application integration

- Replaced the Phase 1–7 monitoring placeholders with real Phase 8 widgets while retaining dock object names and layout persistence. The GUI startup contract now also checks all four monitor widgets and the post-processing refresh timer.
- Existing `OpenFoamPanel` exposes time/state signals already produced by the Phase 7 runner.
- Solver stdout/stderr chunks feed the bounded monitoring parser.
- `postProcessing` is scanned asynchronously on `QThreadPool`; refresh interval is two seconds while running and a final scan is requested on exit.
- The application does not modify `controlDict`, inject function objects or change solver parameters.

### 2.4 Phase 7 Windows build blocker

Fixed `src/app/main_window.cpp` by changing the Open Project action lambda from an ambiguous `openProject()` call to `this->openProject()`. The local `QAction* openProject` shadows the member function name. Explicit member qualification with `[this]` is the smallest correct correction; it does not require a default capture or alter the QAction lifetime.

The reported `case_generator.cpp:419` C4702 warning was reviewed and left unchanged: the loop throws on the first entry to reject a non-empty unmanaged target directory. No evidence justified changing that safety behavior.

### 2.5 Carried-over verifier repairs

The repairs described in the November 22 Windows handoff were reapplied to the clean tagged ZIP baseline:

- Phase 3 WSL output NUL stripping and immediate capture/checking of native exit codes; temporary PowerShell error-preference handling around the WSL probe.
- Named hashtable splatting for Phase 4–7 delegated verifier parameters.
- UTF-8 without BOM and ASCII-safe text for repaired Phase 6/7 scripts.

The uploaded archive was the original tagged `v0.8.0-phase7` checkpoint, not the user's newer local extracted tree. These repairs are reproduced from the handoff and included here; the user's original unuploaded Windows working-copy files were not available for byte-for-byte merge.

## 3. Preserved architecture

- C++17 / Qt 6 Widgets native Windows application target.
- `BackendCommand` / `IProcessBackend` backend-neutral process boundary.
- OpenFOAM/WSL implementation remains under `src/backends/openfoam`.
- Project storage, mesh reading, physics configuration and case generation retain their prior modules and Qt-independent service boundaries.
- Safe argv process launching remains unchanged.
- Gmsh, WSL2, Ubuntu, Foundation 14 and ParaView remain external tools; no reinstall or MinGW migration is required.
- VTK field rendering and transient animation are deferred to Phases 9 and 10.

## 4. Verification status

Portable C++ verification on this development container (GUI deliberately disabled):

| Matrix | Result |
|---|---:|
| GCC 14.2 Debug | 16/16 CTest passed |
| GCC 14.2 Release | 16/16 CTest passed |
| GCC 14.2 Debug with AddressSanitizer + UndefinedBehaviorSanitizer | 16/16 CTest passed |
| Clang 17 Debug | 16/16 CTest passed |

Direct contract results:

| Contract | Checks |
|---|---:|
| Core / project / WSL / case generator | 104/104 |
| Mesh I/O | 32/32 |
| Physics configuration | 51/51 |
| Phase 7 solver execution | 35/35 |
| Phase 8 solver monitoring | 27/27 |
| Phase 7 fake-child process-control smoke | passed |

The Phase 8 CTest adds source/UI structure checks and synthetic monitoring fixtures. Tests cover chunk-split records, malformed and non-finite values, overlong-line handling, `Cd`/`Cl`/`CmPitch` extraction, `phi` dimensionality, synchronous inlet/outlet balance, scan limits and missing post-processing data.

## 5. Validation boundary — do not overclaim

This container is Linux with GCC/Clang; it does not have the user's Windows/MSVC/Qt kit, WSL2 Ubuntu, or OpenFOAM Foundation 14. The following have therefore **not** been completed here:

- Windows MSVC Debug/Release GUI compilation after the fix.
- Qt deployment and actual GUI startup/interactive inspection.
- WSL `foamRun` launch/stop/restart through the Windows GUI.
- OpenFOAM Foundation 14 runtime parsing of the user's case function-object output.
- A real CFD run, convergence assessment or comparison with an independent benchmark.

The successful GCC/Clang tests prove portable core behavior only. Synthetic coefficient and flux tables are not CFD results. No drag/lift benchmark, physical mass-conservation validation or solver-performance claim is made.

## 6. Next acceptance on the user's Windows host

1. Extract this Phase 8 archive to a separate directory or merge into the existing current working tree without overwriting user data; keep the local PowerShell working-copy backup.
2. Open PowerShell in the project root (`C:\CFDWorkbench\CFDWorkbench`) and run:

   ```powershell
   .\scripts\verify-phase8.ps1 -QtRoot "C:\Qt\6.12.0\msvc2022_64" -Launch
   ```

   This delegates through Phase 7 → Phase 0, configures the Windows preset, builds/tests Debug and Release, deploys both configurations and launches the deployed Debug GUI. The script includes Phase 8 CTest tests.
3. In the GUI, use a configured case and run a short Foundation 14 simulation. Open **Residuals**, **Mass Balance**, **Force Monitoring** and **Simulation Progress**. Confirm logs update while running, then stop and check final samples.
4. To validate a case with the verifier (without executing it):

   ```powershell
   .\scripts\verify-phase8.ps1 -QtRoot "C:\Qt\6.12.0\msvc2022_64" -ValidateCase -CaseDirectory "C:\path\to\OpenFOAMCase"
   ```

5. For actual post-processing samples, the case must already write a standard coefficient table and named inlet/outlet flow tables. The app and verifier do not modify function-object setup. If deliberately running the case through the verifier, add `-RunSolver`; it prompts for the explicit word `RUN` and may run to `controlDict` stop conditions.
6. Preserve `foamRun.log`, case dictionaries, mesh, function-object settings, output tables and GUI screenshots. Only then assess whether the run is suitable for a numerical benchmark.

## 7. Files

- `docs/OPENFOAM_SOLVER_MONITORING.md` — supported data formats, assumptions and limits.
- `docs/PHASE_08_VERIFICATION.md` — exact test matrix and remaining native acceptance.
- `docs/handoffs/PHASE_08_HANDOFF.md` — cross-chat continuation checkpoint.
- `scripts/verify-phase8.ps1` — Windows build/deployment/case validation wrapper.
