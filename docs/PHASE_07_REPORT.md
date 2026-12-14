# Phase 7 Report — Solver Execution and Control

**Release:** CFD Workbench 0.8.0
**Git tag:** `v0.8.0-phase7`
**Previous checkpoint:** `v0.7.0-phase6`
**Scope:** execute OpenFOAM Foundation 14 `foamRun` from a selected case through the existing WSL2 backend; expose safe start/stop controls and live output.

## 1. Objective and scope

Phase 7 connects the Phase 4–6 case-generation, mesh and physics workflows to the Foundation 14 solver process. It does not implement or replace OpenFOAM's numerical algorithms. The implementation keeps the Qt-independent case preflight and WSL argv construction in the backend layer, with Qt `QProcess` and GUI control at the application edge.

Included: case preflight, controlDict/latest-time start selection, supervised WSL launch, stdout/stderr streaming, persistent solver log, `Time =` parsing, process status/exit reporting, safe stop and close-window guard.

Not included: MPI process-tree supervision, solver pause, residual/continuity/mass-flow/force monitoring, post-processing fields, VTK rendering or animation. These remain later phases.

## 2. Implementation

### 2.1 Qt-independent case preflight

New files: `src/backends/openfoam/solver_execution.h/.cpp`.

`inspectSolverCase()` verifies the selected folder and `system/controlDict`, bounds the file size at 4 MiB, strips line and block comments, and reads `solver`, `startFrom`, `stopAt`, `startTime` and `endTime`. It checks the solver module identifier, validates the `startFrom` keyword, parses finite time values and rejects `endTime <= startTime` when the case uses `stopAt endTime` and both values are present.

This is deliberately a preflight reader, not a full OpenFOAM dictionary parser. `foamDictionary` from the installed Foundation 14 distribution remains authoritative.

`buildFoamRunArguments()` returns no override for the configured mode or `-latestTime` for latest-time mode. `parseOpenFoamTime()` parses complete `Time = <finite number>` log lines, including scientific notation.

### 2.2 Qt case checks and start modes

`OpenFoamPanel::runCase()` additionally requires `0/U`, `0/p`, `system/fvSchemes`, `system/fvSolution` and `constant/polyMesh/boundary`. It converts the selected Windows case path through the existing WSL path utility and sends a request to the runner.

The MainWindow exposes **Solution → Run Simulation…**. The user selects a case and chooses either:

- **Use controlDict** — no time option is appended; the case's configured time settings remain authoritative.
- **Resume from latest time** — `-latestTime` is appended to the `foamRun` argv.

The application does not rewrite `controlDict` as a side effect of either selection. The time selector is consistent with Foundation 14's `startFrom` time controls documented in the [OpenFOAM v14 User Guide](https://doc.cfd.direct/openfoam/user-guide/controldict).

### 2.3 WSL process supervision

`WslProcessRunner::runFoamCase()` uses the already-detected WSL executable and distribution, `QProcess::setProgram()` and `QProcess::setArguments()`. User-controlled values remain distinct argv values; they are not interpolated into the fixed Bash wrapper source.

The WSL wrapper sources `/opt/openfoam14/etc/bashrc`, changes to the selected Linux case directory, creates `.cfdworkbench`, starts `foamRun` as a child, records the child PID in `foamRun.pid`, waits/reaps the child and propagates its status. It removes the marker on exit. Unexpected wrapper termination signals are forwarded to the child. If PID-marker creation fails, it sends SIGTERM and reaps the child before exiting.

The stop helper waits briefly for the marker, validates the PID format, and checks that the process command line starts with `foamRun` or its executable path before signalling it. Stop sends SIGTERM. If the WSL wrapper remains active after eight seconds, the runner attempts SIGKILL against the same verified child PID. This is a single-process control mechanism; it is not MPI rank/process-tree orchestration.

### 2.4 Output, log and GUI state

Solver stdout and stderr are streamed independently to the Solver Output dock and appended to:

```text
<case>/.cfdworkbench/foamRun.log
```

The captured in-memory buffers are bounded; the log file retains the complete stream unless the filesystem runs out of space. `Time =` lines on stdout update the solver time display. A progress percentage is shown only when the app can infer a valid bounded start/end interval; otherwise the progress display remains indeterminate.

The GUI reports starting, running, stopping, completed, failed and stopped states. The Stop action is available only while a solver run is active. Closing the application while a solver is running prompts for a stop; the app waits up to 12 seconds and remains open if the process has not exited, allowing inspection of the process and log.

## 3. Main source changes

- `src/backends/openfoam/solver_execution.h/.cpp` — bounded case preflight, time-mode args and `Time =` parser.
- `src/backends/openfoam/wsl_utils.h/.cpp` — safe supervised WSL launch and PID-verified stop command builders.
- `src/backends/openfoam/wsl_process_runner.h/.cpp` — solver lifecycle, QProcess supervision, output/log streaming, time notifications and stop escalation.
- `src/ui/openfoam_panel.h/.cpp` — case preflight, Run/Stop state, time and progress display.
- `src/app/main_window.h/.cpp` — Run/Stop actions, Solver Output dock and close guard.
- `scripts/validate-phase7-solver.sh` — Foundation 14 case and `foamRun` preflight; optional explicit run mode.
- `scripts/verify-phase7.ps1` — Windows build/launch and optional WSL case validation/solver-run orchestration.
- `scripts/test-solver-process-control.sh` — portable fake-child signal/reaping smoke test.

## 4. Usage

First build and launch the Windows application with the Phase 7 verification script. Detect WSL / OpenFOAM Foundation 14 from the OpenFOAM Integration dock. Create or import a complete case using the earlier phases, select **Solution → Run Simulation…**, choose the case and start mode, then observe the Solver Output dock and state/time panels. Use **Solution → Stop Simulation** to stop.

The Windows acceptance commands and explicit run confirmation are in `docs/PHASE_07_VERIFICATION.md` and `docs/OPENFOAM_SOLVER_EXECUTION.md`.

## 5. Verification boundary

Portable verification is successful: GCC 14.2 Debug, GCC 14.2 Release, GCC ASan+UBSan Debug and Clang 17 Debug each pass 14/14 CTest checks. Direct contracts report 104 core checks, 32 mesh checks, 51 physics checks and 35 solver-execution checks with zero failures. The Linux process-control smoke test uses a fake native child process to test SIGTERM, SIGKILL escalation, wrapper reaping, exit status propagation and marker cleanup. It is not a CFD run.

The portable CMake presets deliberately set `CFDWORKBENCH_BUILD_GUI=OFF`. This environment has no native Windows MSVC/Qt build, WSL2 `wsl.exe` or OpenFOAM Foundation 14 installation. Therefore the Qt GUI compile/startup, real WSL launch/stop, Foundation 14 `foamDictionary`, `foamRun` completion, latest-time restart and CFD benchmark have not been run here.

**No physical CFD benchmark is claimed for Phase 7.** A benchmark requires a real solver run with recorded mesh, physical model, boundary conditions, schemes, convergence/output history and comparison against a defensible reference. The Phase 4 Poiseuille CSV remains analytical reference data, not computed solver output.

## 6. Next phase

Phase 8 is Live Solver Monitoring. First complete target-machine Phase 0–7 acceptance with a small bounded real Foundation 14 case, including launch, live output/time, stop and latest-time restart. Then add residual, continuity, mass-imbalance and available force/coefficient monitoring using real OpenFOAM output/function objects rather than synthetic estimates.
