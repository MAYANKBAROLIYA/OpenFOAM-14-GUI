# New Chat Handoff — CFD Workbench Milestone 6

## What to upload to the next chat

1. **`CFDWorkbench_M6_DropIn_Source.zip`** — complete cumulative source snapshot; archive entries begin at the project root, so extract directly into the existing project folder. Do not extract into a new nested project directory.
2. This handoff file: `docs/handoffs/MILESTONE_06_HANDOFF_NEW_CHAT.md`.
3. `docs/MILESTONE_06_SOLVER_EXECUTION_REPORT.md` and `docs/MILESTONE_06_VERIFICATION.md`.
4. When available, the user's Windows Debug/Release build logs and a short real WSL/OpenFOAM solver log for the M6 target acceptance.

The complete source archive preserves the M5 history and working-tree changes from the ZIP supplied at the start of M6. The generated `build/` directory is intentionally excluded; reconfigure and rebuild from source. No user case directory or OneDrive CFD project data is bundled.

## Project objective

Continue building the native Windows CFD Workbench (C++17, Qt 6 Widgets, MSVC 2022, OpenCASCADE, Gmsh, OpenFOAM Foundation 14 through WSL2). The long-term objective is a dependable engineering application; OpenFOAM remains the first numerical backend. Do not rewrite OpenFOAM or the existing in-house numerical solvers.

## Milestone sequence

- M0 consolidation
- M1 Qt workbench and project persistence
- M2 CAD integration
- M3 Gmsh meshing
- M4 engineering-model setup
- M5 3D Foundation 14 case generation, MSH conversion and Check Mesh
- **M6 solver execution (current) — preflight, run, stop, restart and real 3D acceptance**
- M7 solver monitoring
- M8 field visualization
- M9 post-processing
- M10 end-to-end integration and validation

The codebase includes the earlier Phase 7 solver-execution backend. M6 reuses and hardens that implementation; do not duplicate it or replace its QProcess/PID lifecycle architecture.

## M5 acceptance and preservation context

The user reported that the M5 generated case saves/reopens correctly, creates the required Foundation 14 values, and the second repeatability case works. The M5 GUI conversion/checkMesh workflow was previously exercised with a real Foundation 14 installation from a Windows/OneDrive path containing a space. The conversion and checkMesh paths use Linux `/tmp` staging and deploy the validated polyMesh back into the original case. The user's known environment is Windows 10/11 x64, MSVC 2022, Qt 6.12.0 MSVC 2022, OpenCASCADE 7.9.3, Gmsh 4.15.2, WSL2 Ubuntu 24.04 and OpenFOAM Foundation 14 at `/opt/openfoam14`.

Preserve the following without regressions:

- M0–M5 source, UI and persistence behavior;
- STEP/IGES/BREP/STL CAD import and CAD/mesh viewport;
- Gmsh meshing and original MSH 4.1 input;
- M4 engineering-model setup and `.cfdw` persistence;
- M5 3D dictionaries, MSH2.2 conversion staging, patch/zone mapping, Check Mesh and warning classification;
- legacy 2D case-generation and physics workflows;
- FEM Workbench and all existing numerical solver code;
- current OpenFOAM process-runner, monitoring and visualization foundations.

Do not run `git reset`, clean untracked user work, or replace the project with a newly created template. Preserve the source archive's `.git` repository and working tree. Avoid broad refactors.

## M6 implementation delivered in this snapshot

1. M5-generated cases receive an extended solver preflight. It validates generated dictionaries and fields, requires converted `polyMesh` topology files, parses the mesh, compares physical patch names/types against `system/cfdw-patch-types.tsv`, and checks required physical cell-zone names from `system/cfdw-cell-zones.tsv`.
2. Legacy cases without `.cfdworkbench-generated` retain the old lightweight solver preflight.
3. The existing WSL solver wrapper stages only whitespace-containing case paths under `/tmp/cfdw-m6-run.*`. It excludes `.cfdworkbench` and `constant/geometry`, runs the solver from Linux-native storage, then copies numeric non-zero time directories plus `postProcessing` and `VTK` back into the original case. No-space cases remain in-place. The original MSH 4.1 and Workbench log/PID directory are retained.
4. Existing GUI run/stop, output capture, persistent log, `-latestTime`, SIGTERM and 8-second SIGKILL escalation remain in place.
5. `scripts/test-solver-process-control.sh` performs a fake process test for whitespace-path staging, result copy-back, source/log preservation, SIGTERM and SIGKILL.

## Validation boundary

Portable Linux GCC 14.2 Debug/Release builds and tests are recorded in `docs/MILESTONE_06_VERIFICATION.md`. This environment does not have MSVC/Qt, WSL2 or OpenFOAM Foundation 14. Therefore the package must not be described as having completed a fresh Windows native GUI build or a real post-M6 CFD run until the user executes those tests and supplies results.

The previously observed M5 `checkMesh` small-determinant warning (72 cells) remains a visible warning. M6 does not suppress or repair it.

## Next work

First complete target-machine acceptance using the exact source ZIP. Build Debug and Release with the user's existing toolchain, run all CTests, launch the GUI, run a short M5-generated 3D case from the original space-containing OneDrive path, test Stop, test `-latestTime` restart and inspect copied-back time/postProcessing output. Then validate a steady laminar duct benchmark against analytical pressure drop, velocity profile and mass balance. After these are proven, move to M7 residual/continuity/force monitoring. Do not start M7 before M6 target acceptance is documented.
