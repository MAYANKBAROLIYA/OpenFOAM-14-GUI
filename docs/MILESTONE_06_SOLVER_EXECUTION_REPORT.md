# Milestone 6 — Solver Execution and M5 3D Run Hardening

**Snapshot:** CFD Workbench 0.8.0, cumulative M0–M5 source baseline plus M6 additive changes  
**Backend:** OpenFOAM Foundation 14 through WSL2  
**Status:** Portable implementation and regression validation complete; native Windows/WSL solver acceptance remains pending

## 1. Objective

Make the existing solver-run pathway safe for M5-generated imported-mesh 3D cases without replacing the established process backend or disturbing the existing 2D workflows. The application must preflight a generated 3D case, launch `foamRun` through the existing WSL2 `QProcess` adapter, stream output, persist a case-local log, support restart from the latest time, and stop the supervised solver process.

This milestone does **not** implement a new numerical solver and does not change OpenFOAM's discretisation or physics. The existing Phase 7 run/stop/restart infrastructure is retained and hardened for the M5 case format.

## 2. Changes delivered

### 2.1 M5-specific 3D case preflight

`inspectSolverCase()` continues to accept legacy OpenFOAM cases through the existing preflight path. When the `.cfdworkbench-generated` M5 marker is present, the additional validation now:

- validates the generated M5 dictionaries, initial fields and model metadata through `ThreeDCaseGenerator::validateGeneratedCase()`;
- requires non-empty regular converted polyMesh files: `points`, `faces`, `owner`, `neighbour`, `boundary` and `cellZones`;
- parses the converted polyMesh through the existing OpenFOAM mesh reader and requires non-zero points, faces and cells;
- compares every converted boundary patch name and polyPatch type against `system/cfdw-patch-types.tsv`;
- requires the physical cell-zone names recorded in `system/cfdw-cell-zones.tsv` to be present in the converted `cellZones` file.

The GUI reports that this M5-specific preflight has passed, including the parsed cell count. Invalid or unconverted M5 cases are rejected before `foamRun` is started. This is an additional gate; it does not rewrite dictionaries or mesh files.

### 2.2 Space-containing WSL case paths

Foundation 14 can reject an OpenFOAM process working directory whose physical path contains whitespace. This was already addressed for M5 conversion and `checkMesh`; the previous solver launcher still changed directly into the original case directory.

The supervised solver wrapper now stages a case under a space-free Linux `/tmp/cfdw-m6-run.*` directory **only when the Linux case path contains whitespace**. Cases without whitespace continue to run in place. The staging copy excludes:

- `.cfdworkbench` (the application log and PID marker remain in the original case);
- `constant/geometry` (the preserved source MSH is not needed by the solver).

After the child solver exits, numeric non-zero time directories and `postProcessing`/`VTK` results are copied back to the original case. Copy-back is also attempted after a user stop or solver failure, so intermediate time data is retained when available. The wrapper then removes its PID marker and temporary stage. If a successful solver run cannot copy its output back completely, the wrapper returns a failure status rather than silently reporting success.

The original case directory, source MSH 4.1 file and Workbench log remain in place. A subsequent `-latestTime` run sees the returned time directories in the original case.

### 2.3 Existing execution features retained

The existing WSL process runner remains the execution owner. It still provides:

- safe argv-based `wsl.exe` launch;
- `foamRun` execution from the Foundation 14 environment;
- live stdout/stderr output and persistent `.cfdworkbench/foamRun.log`;
- simulation-time extraction from `Time = ...` output;
- `controlDict` start mode or `-latestTime` restart;
- a supervised child PID marker, PID-command verification before signalling, SIGTERM Stop and the existing timed SIGKILL escalation;
- child reaping, marker cleanup and GUI close protection while a solver is active.

The original 2D case generator, existing mesh conversion/checkMesh functionality, FEM code, CAD path, M4 persistence and other solver pathways were not intentionally redesigned.

## 3. Files changed for M6

- `src/backends/openfoam/solver_execution.h/.cpp` — M5-specific generated-case preflight and cell-count result.
- `src/backends/openfoam/wsl_utils.cpp` — conditional `/tmp` solver staging and result synchronisation.
- `src/ui/openfoam_panel.cpp` — visible M5 preflight result in the solver output panel.
- `tests/solver_execution_tests.cpp` — legacy compatibility and wrapper contract checks.
- `tests/three_d_case_generator_tests.cpp` — converted M5 mesh, patch-type and cell-zone preflight cases.
- `tests/phase7_solver_execution_structure_test.py` — source/UI/verification integration checks.
- `scripts/test-solver-process-control.sh` — functional staged-run, output-return and signal-supervision test.
- `scripts/validate-phase7-solver.sh` — manual Foundation 14 validator updated to stage whitespace-path cases too.

All incoming M5 working-tree changes and Git history from the supplied ZIP were retained. No generated build folder is included in the drop-in source package.

## 4. Out of scope

- No change to Foundation 14 source or solver numerics.
- No new turbulence, multiphase, compressible or thermal model.
- No parallel/MPI solver-launch workflow.
- No live residual/force/continuity-monitoring upgrade; retain the existing monitoring roadmap.
- No ParaView or in-app field-visualisation integration.
- No automatic repair or suppression of mesh-quality warnings.

## 5. Acceptance boundary

Portable Debug/Release tests and Linux mock process tests validate source contracts, M5 preflight logic, process supervision, path-with-spaces staging and copy-back behavior. The available build host does not contain the Windows MSVC/Qt environment, WSL2, or OpenFOAM Foundation 14. Therefore this package does **not** claim that a native Windows GUI build or a real OpenFOAM 14 simulation has been run on the user's machine after the M6 changes. Those remain target-machine acceptance tests; see `docs/MILESTONE_06_VERIFICATION.md`.
