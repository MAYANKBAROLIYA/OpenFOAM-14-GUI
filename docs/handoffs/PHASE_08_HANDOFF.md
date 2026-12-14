# CFD Workbench — Phase 8 handoff

**Application version:** `0.9.0`
**Git tag:** `v0.9.0-phase8`
**Parent:** `v0.8.0-phase7` (`586ed96`)
**Current phase:** Phase 8 — Live Solver Monitoring
**Windows source root in the user's handoff:** `C:\CFDWorkbench\CFDWorkbench`

## Read first

Read `docs/HANDOFF_CURRENT.md`, this handoff, `docs/PHASE_08_REPORT.md`, and `docs/PHASE_08_VERIFICATION.md`. The Phase 7 source archive uploaded to the previous chat was the original clean tag, not the user's later extracted Windows tree; verifier repairs from the Windows handoff were reapplied to this branch. Do not overwrite an independently edited Windows working tree with the Phase 7 archive.

## Immediate history and preserved architecture

Phase 0–7 code and contracts remain in place. The Windows C++ error was a member-name shadowing issue: local `QAction* openProject` hid `MainWindow::openProject()`. The action lambda now explicitly invokes `this->openProject()` under `[this]`; no `[&]` default capture is used.

The C4702 warning at `src/backends/openfoam/case_generator.cpp:419` is left unchanged. The loop intentionally rejects any non-empty unmanaged output directory by throwing; no rewrite was made.

Keep Qt UI, project storage, mesh I/O, physics configuration, case generation and process execution separated. Preserve the backend-neutral `IProcessBackend` boundary and safe argv WSL launch. OpenFOAM remains Foundation 14 inside the existing WSL2 Ubuntu; no native solver was introduced.

## Phase 8 implementation

- `src/backends/openfoam/solver_monitoring.*`: incremental bounded stdout parser; residuals, iterations, continuity errors; bounded scan of standard ASCII postProcessing tables; force coefficients and synchronous boundary flow balance.
- `src/ui/solver_monitoring_widgets.*`: residual, force, mass balance and time-progress panels.
- `src/app/main_window.*`: output stream integration, two-second asynchronous postProcessing polling and final scan on process exit.
- `src/ui/openfoam_panel.*`: public time/state signals from the existing Phase 7 runner.
- Phase 8 does not add/modify function objects, alter cases, calculate synthetic coefficients, or infer kg/s from volumetric `phi`. VTK field rendering/animation remain later phases.

Read `docs/OPENFOAM_SOLVER_MONITORING.md` for parser assumptions, formulas and resource caps.

## Verified in portable Linux environment

| Matrix | CTest |
|---|---:|
| GCC 14.2 Debug | 16/16 |
| GCC 14.2 Release | 16/16 |
| GCC 14.2 ASan+UBSan Debug | 16/16 |
| Clang 17 Debug | 16/16 |

Direct checks: core 104/104, mesh 32/32, physics 51/51, solver execution 35/35, monitoring 27/27; fake-child solver process smoke test passed. Qt GUI was disabled in all four matrices.

## Current uncompleted acceptance (must not be described as passed)

- Native Windows MSVC Debug and Release GUI build.
- Qt deployment and GUI launch/visual inspection.
- Actual WSL2/Foundation14 integration run, stop and latest-time restart through the UI.
- Actual Foundation 14 function-object output verification.
- Any real CFD benchmark or physical validation.

This Linux environment did not have Qt/MSVC/Windows/WSL/OpenFOAM. Use the user's host for those steps.

## Windows continuation command

From PowerShell in the Windows project root:

```powershell
.\scripts\verify-phase8.ps1 -QtRoot "C:\Qt\6.12.0\msvc2022_64" -Launch
```

The wrapper delegates through Phase 7 to Phase 0; it builds and tests Debug/Release, deploys both configurations and launches the installed Debug application, after WSL/OpenFOAM preflight. The application itself needs an actual case selected through **Solution → Run Simulation…** to exercise panels. Force and boundary-flow panels require existing compatible function-object output.

Case preflight without execution:

```powershell
.\scripts\verify-phase8.ps1 -QtRoot "C:\Qt\6.12.0\msvc2022_64" -ValidateCase -CaseDirectory "C:\path\to\OpenFOAMCase"
```

To explicitly run the selected case to its configured stop condition, add `-RunSolver`; the script requires typing `RUN`.

## Safe next steps

1. Run the Windows build/deploy/launch command above on the user's working copy, preserving local verifier repairs and any later modifications.
2. Capture Debug/Release/CTest logs. Fix any real MSVC/Qt issues in the affected module only.
3. Open and inspect all four monitoring docks. Run a short case with solver residual output, configured force coefficients and named inlet/outlet function-object tables.
4. Save the case, mesh, settings, `foamRun.log`, tables and GUI observations. Check balance values and force coefficients against expected definitions and independent results before any benchmark claim.
5. Proceed to Phase 9 embedded field visualization only after Phase 8 host acceptance; use VTK in Qt and keep the current QPainter wireframe as fallback until the field viewer is validated.
