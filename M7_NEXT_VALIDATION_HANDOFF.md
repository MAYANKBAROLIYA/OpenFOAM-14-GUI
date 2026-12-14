# CFD Workbench — M7 Final Validation Handoff

## Starting source

Use this M7 completion candidate as the current checkpoint. It is based on the M1–M4 completion candidate SHA-256 `e772fd3bee74cff52e7136363cdebf9dec8bc00ad65b658fbdb0fee59be4a42b`. The original archive and project source were not overwritten. There is no Git history in the supplied candidate; source provenance is tracked by the archive checksum and this handoff.

## User's non-negotiable design

- ANSYS Fluent-inspired single-window workspace and OpenFOAM-native terminology.
- Central tabs switch one visualization/monitor at a time. No cluttered collection of visible plots.
- Bottom region contains only Console and Simulation Progress together.
- Pressure and Velocity are independent results; components/vectors/streamlines are independent views.
- During a solver run, load actual written snapshots asynchronously; do not animate while solving. Manual time selection pins the selected time. After completion/stop, animate actual saved times in the same central viewport.
- Stop must terminate the run without destroying partial time directories; after stop, playback is available.
- `paraFoam`/ParaView opens the active case for final post-processing.
- Tree parents are navigation-only; each leaf changes only its own dictionary/task/service.
- Exact names: `physicalProperties`, `momentumTransport`, `fvSchemes`, `fvSolution`, `controlDict`, `0/U`, `0/p`, etc.
- Preserve existing numerical solvers and execution backend; do not rewrite solver algorithms.

## M5 source implementation

`controlDict` common Foundation 14 controls, adaptive timestep settings and native editor; `fvSolution` active algorithm controls, dynamic per-field solver table, tolerance/relTol/maxIter/preconditioner/smoother/GAMG settings, residual controls and relaxation factors; native dictionary mode; `physicalProperties` rho/nu with mu-to-nu derivation; supported model set Laminar, selected RAS (kEpsilon/RNGkEpsilon/realizableKE/kOmega/kOmega2006/kOmegaSST/kOmegaSSTSAS/SpalartAllmaras), selected LES (Smagorinsky/WALE/kEqn/dynamicKEqn); matching principal field/scheme/solver/BC generation; expanded native dictionary access.

Important: automatic field and case generation for every Foundation 14 RAS/LES model is not implemented. The selected incompressibleFluid path and listed subset are the structured scope. Other modules (compressible, VOF, reacting, thermal, multiregion) remain future work.

## M6 source implementation

Physics/Solution folders no longer dispatch combined workflows. Leaf tasks route to specific editors/actions. Native dictionary editing validates safe case-relative paths, balanced syntax, external modification conflicts, timestamped backup and atomic save. ParaView and Report Definitions, monitors, Results, Generate Case and Run Calculation are separate operations.

## M7 source implementation

Windows CMake deployment is extended for imported VTK runtime DLLs and `vtkGUISupportQt` with Qt deployment retained. Added Windows validation script and structural tests.

## Portable evidence

- Debug core build: completed; CTest 48/48 passed (two batches 24 + 24).
- Release core build: completed; CTest 48/48 passed (24 + 23 and the last mock-runner integration separately 1/1).
- Focused physics config tests: 98/0.
- 3D case generator tests: 118 passed.
- Engineering model persistence tests: 53/0.
- Windows deployment structural test: 7/7.
- M7 workspace/dictionary/tree routing structure tests passed.

## Open target-machine gates

This Linux host lacks Qt 6 / VTK 9.4 / OpenCASCADE / WSL / Foundation 14 / paraFoam. The native GUI was not compiled/launched here, and the actual cylinder case was not rendered/run. Real-time live update, Stop on a live foamRun process, post-stop playback, ParaView, `checkMesh`, real solver run and physical benchmark are not claimed as runtime-validated.

## Next action

Run `scripts/validate-m7-windows.ps1` from Visual Studio 2022 x64 Developer PowerShell using the paths in `M7_TARGET_MACHINE_VALIDATION.md`. Then perform the WSL/Foundation14 and actual cylinder/benchmark steps in that runbook. Only after those logs and screenshots are reviewed may this become “M7 Final Validated”.
