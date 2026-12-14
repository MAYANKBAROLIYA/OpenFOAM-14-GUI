# Phase 7 Handoff — CFD Workbench

**Current release:** `0.8.0`
**Git tag:** `v0.8.0-phase7`
**Parent release:** `v0.7.0-phase6`
**Parent commit:** `86a0f60`
**Windows project root from user handoff:** `C:\CFDWorkbench`

## Resume instructions

1. Extract/restore the supplied Phase 7 release ZIP and inspect `git status --short`, `git log -5 --oneline --decorate`, and `git tag --list` before editing.
2. Read `docs/HANDOFF_CURRENT.md`, this handoff, `docs/PHASE_07_REPORT.md`, `docs/PHASE_07_VERIFICATION.md` and `docs/OPENFOAM_SOLVER_EXECUTION.md`.
3. Preserve the Phase 0–7 implementation and all tags. Do not replace the Qt application architecture or rewrite the OpenFOAM solver.
4. The user chose to defer GUI launch until planned phases are complete. Do not ask the user to run the GUI immediately; continue implementing planned development phases, retaining target-machine acceptance as an explicit pending item.
5. Before numerical benchmark claims, execute a real OpenFOAM Foundation 14 case on the target WSL2 environment and preserve its input, logs and comparison evidence.

## Phase 7 implementation map

- `src/backends/openfoam/solver_execution.h/.cpp`: Qt-independent `controlDict` preflight, `foamRun` start argument selection and `Time =` parsing.
- `src/backends/openfoam/wsl_utils.h/.cpp`: safe-argv WSL launch/stop helper construction, child PID marker management and PID command validation.
- `src/backends/openfoam/wsl_process_runner.h/.cpp`: QProcess lifecycle, solver log, stdout/stderr signals, simulation time updates and SIGTERM/SIGKILL escalation.
- `src/ui/openfoam_panel.h/.cpp`: file preflight, Run/Stop state, time/progress indicators.
- `src/app/main_window.h/.cpp`: Solution → Run Simulation / Stop Simulation, Solver Output dock and close guard.
- `scripts/verify-phase7.ps1`: Windows wrapper over the prior phase checks and optional case/solver validation.
- `scripts/validate-phase7-solver.sh`: Foundation 14 `foamDictionary`/`foamRun -help` preflight and optional real run.
- `scripts/test-solver-process-control.sh`: fake-process signal/reaping smoke test.

## Current verified state

- GCC 14.2 Debug: 14/14 CTest.
- GCC 14.2 Release: 14/14 CTest.
- GCC ASan+UBSan Debug: 14/14 CTest.
- Clang 17 Debug: 14/14 CTest.
- Direct tests: core 104/104, mesh 32/32, physics configuration 51/51, solver execution 35/35.
- Process-control shell smoke test passes SIGTERM, SIGKILL escalation, child reaping, exit-code and PID-marker cleanup tests.
- `bash -n` and `git diff --check` pass.

These are portable core/contract/process-pattern checks. The Linux presets disable the Qt GUI target. This environment does not have native Windows MSVC/Qt, WSL2 `wsl.exe` or OpenFOAM Foundation 14, so native GUI build/startup, actual WSL QProcess launch/stop, real Foundation14 dictionary parsing, `foamRun`, latest-time restart and CFD benchmark remain unverified.

## Required target-machine acceptance (carry forward)

The user environment in earlier handoffs was Windows 11, MSVC 2022 v143, Qt 6.12 MSVC x64, WSL2 Ubuntu 24.04 and OpenFOAM Foundation 14 under `/opt/openfoam14`. Gmsh and ParaView are already installed. Do not reinstall them.

Run from PowerShell at `C:\CFDWorkbench` when the user decides to open/verify the completed application:

```powershell
.\scripts\verify-phase7.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -Launch
```

Validate a complete OpenFOAM case without executing it:

```powershell
.\scripts\verify-phase7.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -ValidateCase `
  -CaseDirectory "C:\path\to\OpenFOAMCase"
```

Only add `-RunSolver` to execute the real case; the script requires the user to type `RUN`. Use a short, bounded case. Preserve actual `foamRun` logs and verify `foamRun.log`, process exit code, time directories, stop behaviour and latest-time restart. Complete the carried-forward Phase 5/6 real mesh/physics parser acceptance as well.

## Known limitations

- `inspectSolverCase()` is a bounded lexical preflight, not a full OpenFOAM parser. It does not resolve `#include` directives or arbitrary dictionary substitution.
- GUI preflight requires `0/U`, `0/p`, `system/fvSchemes`, `system/fvSolution` and `constant/polyMesh/boundary`. It does not automatically run `blockMesh` or `checkMesh`.
- The stop helper supervises the single `foamRun` PID, not MPI ranks or arbitrary descendants.
- The eight-second escalation is a best-effort SIGKILL attempt; actual WSL behaviour remains to be tested on Windows.
- Time progress is an estimate based on simulation time, not wall-clock ETA. Latest-time starts show indeterminate progress until time output arrives.
- stdout time lines update progress; stderr is captured and displayed but not parsed for time.
- A process exit code of zero is not proof of numerical convergence or physical validity.
- No real solver or benchmark result is included in this checkpoint.

## Next phase — Phase 8: Live Solver Monitoring

First perform Phase 0–7 target-machine acceptance. Then consume real solver log/function-object data to show residual histories, continuity error, inlet/outlet mass imbalance and available forces/Cd/Cl. Every metric must state the source and units. Do not infer/claim values that are not emitted or computed from complete, defined case data. Keep field visualization and animation for their later phases.
