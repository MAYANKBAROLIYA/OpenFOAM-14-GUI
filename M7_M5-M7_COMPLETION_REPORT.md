# CFD Workbench — M5–M7 Completion Report

**Source checkpoint:** `CFDWorkbench_M7_M1-M4_Completion_Candidate.zip`  
**Checkpoint SHA-256:** `e772fd3bee74cff52e7136363cdebf9dec8bc00ad65b658fbdb0fee59be4a42b`  
**Working source:** separate copy; original candidate and original baseline archive were not modified.  
**Application version inherited from source:** 0.8.0, cumulative M0–M10 source snapshot.  
**Delivery status:** M5/M6 source work and portable validation complete for the implemented scope; M7 portable build/tests complete. Native Windows GUI and real Foundation 14 CFD runtime validation remain open, so this is a completion candidate, not a fully validated production release.

## 1. M1–M4 preserved

The M1–M4 completion candidate remains the base. It includes the central tabbed workspace, Console/Simulation Progress bottom region, separated result views, VTK field/contour work, live result discovery, historical-time pinning, post-run transient playback, Stop escalation and ParaView action. Its prior completion report is retained as `M7_M1-M4_COMPLETION_REPORT.md`.

No solver algorithm was rewritten. The work in this continuation is additive and targeted at configuration, tree routing, runtime deployment and regression coverage.

## 2. M5 — Foundation 14 configuration

### Implemented

- Kept native dictionary/task names visible: `controlDict`, `fvSchemes`, `fvSolution`, `physicalProperties`, `momentumTransport`, `0/U`, `0/p` and model-dependent field names.
- `controlDict` editor exposes Foundation 14 `solver`, `startFrom`, `startTime`, `stopAt`, `endTime`, `deltaT`, `adjustTimeStep`, `maxCo`, `maxDeltaT`, `writeControl`, `writeInterval`, `beginTime`, `purgeWrite`, output format/precision/compression, time format/precision and `runTimeModifiable`. Native dictionary mode remains available for other function-object/library keys and advanced settings. Writes are backed up and use atomic `QSaveFile` replacement.
- `fvSolution` editor identifies the active `SIMPLE`, existing `PISO`, or `PIMPLE` block. It exposes correction counts, `momentumPredictor` for transient blocks, pressure reference entries when present, `residualControl`, dynamic per-field/regex linear-solver entries, common solver and GAMG controls, and `relaxationFactors/fields` and `/equations`. Native mode exposes the complete dictionary for algorithm/model-specific keys not surfaced in the structured table.
- Existing `fvSchemes` editing and native dictionary paths are preserved. The physics editor scopes writes to the selected dictionary; `fvSolution` never edits `fvSchemes`.
- Incompressible Newtonian `physicalProperties` emits `viscosityModel constant`, kinematic `nu` and `rho`. The engineering UI accepts dynamic viscosity `mu` as an input and derives `nu = mu/rho`; it does not write a non-native `mu` key for this workflow.
- Structured `momentumTransport`/case-generation choices now include:
  - Laminar.
  - RAS: `kEpsilon`, `RNGkEpsilon`, `realizableKE`, `kOmega`, `kOmega2006`, `kOmegaSST`, `kOmegaSSTSAS`, `SpalartAllmaras`.
  - LES: `Smagorinsky`, `WALE`, `kEqn`, `dynamicKEqn`.
- Model-specific core fields, `fvSchemes`, `fvSolution` and boundary-field generation were updated for those listed model families. Spalart–Allmaras uses `nuTilda`, `div(phi,nuTilda)`, matching linear-solver/residual entries and a calculated `nut` wall treatment; it does not generate k–epsilon fields.
- Boundary configuration retains separate `U` and `p` patch conditions, and mesh-constraint patches retain their appropriate `empty`, symmetry and wedge constraints.
- Native dictionary tree items include supporting paths such as `constant/g`, `system/fvModels`, `system/fvConstraints`, `system/decomposeParDict`, `system/blockMeshDict`, `system/snappyHexMeshDict`, `system/surfaceFeatureExtractDict`, `system/meshQualityDict`, and additional model field files including `0/nuTilda`, `0/R`, `0/v2`, `0/f`, `0/q`, `0/zeta`, `0/gammaInt`, and `0/ReThetat`.

### Scope limitation — do not overstate model coverage

Foundation 14 provides more RAS/LES models than the structured subset listed above. The remaining model-dependent fields/dictionaries can be edited through the native dictionary editor, but automatic generation/validation of every Foundation 14 turbulence model is **not** implemented. The structured list above is the implemented subset for the current incompressible workflow. Do not select an unsupported model and assume Workbench will synthesize every required field and boundary condition.

The initial supported workflow is the Foundation 14 modular `foamRun` / `incompressibleFluid` single-phase incompressible workflow. This does not claim coverage of compressible, multiphase/VOF, reacting, heat-transfer, multiphysics or multiregion solver modules.

## 3. M6 — Simulation Tree responsibility and OpenFOAM naming

- `Physics` and `Solution` are navigation folders; selecting them does not open a combined engineering dialog or execute a workflow.
- Physics leaves route independently to `momentumTransport`, `physicalProperties`, boundary conditions, initialization, cell zones or reference values.
- Solution leaves route independently to `fvSchemes`, `fvSolution`, `controlDict`, Generate OpenFOAM Case and Run Calculation.
- The combined Engineering Physics tab strip is hidden from normal tree-task routing; the selected leaf page is shown.
- Native dictionary leaves are unique by dictionary path and open the single-dictionary editor.
- Native dictionary editor confines paths to the active case, validates balanced delimiters, detects external modifications, creates timestamped backups and atomically saves only the selected file.
- Generate Case, Run Calculation/Stop, dictionary editing, Report Definitions, Monitors, Results and ParaView are distinct actions. Unsupported/incomplete objects are reported as unavailable rather than represented as completed engineering features.

## 4. M7 — regression and deployment work

- Added Windows post-build runtime deployment for linked VTK runtime dependencies through `TARGET_RUNTIME_DLLS`, explicit VTK imported DLL fallback copies (including `vtkGUISupportQt` when exposed by the selected VTK package), and preserved Qt `windeployqt` and install deployment.
- Added `tests/windows_runtime_deployment_structure_test.py` (7 checks) and `tests/m7_dictionary_scope_action_contract_test.py`.
- Added `scripts/validate-m7-windows.ps1` for the user's MSVC 2022 / Qt 6.12 / VTK 9.4.2 machine. It configures the Windows GUI build, builds all targets, runs Debug and Release CTest suites, launches the GUI self-test, and checks `vtkGUISupportQt-9.4.dll` beside the executable.
- Existing M1–M4 and earlier project regression tests remain registered.

## 5. Evidence

### Portable Debug

- Preset: `linux-core-validation`.
- GUI intentionally disabled because this host does not have Qt 6 / VTK 9.4 development packages.
- Core and all test executables built successfully.
- CTest tests 1–24: 24/24 passed.
- CTest tests 25–48: 24/24 passed.
- **Total: 48/48 Debug tests passed.**

### Portable Release

- Preset: `linux-core-release`.
- GUI intentionally disabled because this host does not have Qt 6 / VTK 9.4 development packages.
- All enabled core/test targets compiled and linked. Compiler emitted non-fatal missing-initializer warnings in an existing test fixture.
- CTest tests 1–24: 24/24 passed.
- CTest tests 25–47: 23/23 passed.
- CTest test 48 (`milestone10_runner_mock_integration`) run separately: 1/1 passed in 14.13 s.
- **Total: 48/48 Release tests passed across three invocations.**

### Focused M5/M6 checks

- Physics configuration executable: 98 checks, 0 failures.
- 3D case generator executable: 118 M5 contract checks passed.
- Engineering model persistence executable: 53 checks, 0 failures.
- Workspace, dynamic `fvSolution`, native dictionary, physics routing and dictionary-scope Python contracts passed.
- Windows runtime deployment structure test: 7/7 passed.

The `milestone10_benchmark_harness` and mock-runner tests are harness/integration tests; they are not a real OpenFOAM CFD benchmark. `phase4_poiseuille_analytic_reference` is an analytical reference regression, not a Foundation 14 solver execution.

## 6. Not validated in this environment

This host does not contain the user's Windows MSVC / Qt / VTK SDK installation, OpenCASCADE, WSL2, OpenFOAM Foundation 14, `foamRun` or `paraFoam`. Therefore the following claims are **not** made:

1. Native Windows MSVC GUI compilation or clean startup.
2. Actual runtime deployment behavior of Qt/VTK DLLs on Windows.
3. Visual/interactive confirmation of all tabs, docks and tree dialogs.
4. Real VTK field array/range checks on the user's `FLOW OVER CYLINDER` case.
5. Real-time snapshot updates during a running Foundation 14 solver.
6. Stop/partial-time playback against a live WSL `foamRun` process.
7. ParaView launch on the user's WSL installation.
8. Foundation 14 dictionary parser acceptance of every generated case/model.
9. Actual non-zero-flow solver runs and numerical benchmark comparisons for each turbulence model.

## 7. Target-machine validation

Run from a Visual Studio 2022 x64 Developer PowerShell in the extracted source tree:

```powershell
.\scripts\validate-m7-windows.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -VtkDir "C:\VTK\install\lib\cmake\vtk-9.4"
```

If the Qt/VTK directories differ, pass the installed locations. If OpenCASCADE is installed outside the auto-discovery paths, pass `-OpenCascadeDir`.

Then use the target-machine runbook `M7_TARGET_MACHINE_VALIDATION.md` to exercise actual Foundation 14 case validation, `checkMesh`, live result updates, stop, post-stop animation, ParaView, velocity/pressure rendering and a non-zero-flow benchmark.

## 8. Release classification

**Classification: M7 M5–M7 source completion candidate — portable Debug and Release core validation passed; native Windows GUI and actual CFD acceptance pending.**

Do not re-label this archive “fully validated” until the target-machine checks in Sections 6–7 have passed and their logs/results are added to the handoff.
