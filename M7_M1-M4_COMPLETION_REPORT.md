# CFD Workbench — M1 to M4 Completion Candidate Report

**Status:** M1 source-preservation audit completed; M2/M3/M4 implementation changes are present in source and the portable Debug/Release core regression suites pass. The native Windows GUI and real Foundation 14 VTK/solver runtime gates remain open because the current build environment has no Qt, VTK, WSL or OpenFOAM SDK/runtime.

This is a **completion candidate**, not an honestly claimable fully validated Windows/CFD release.

## 1. Source preservation and provenance (M1)

- Source archive: `README_INSTALL_M13_SOLUTION_WORKFLOW(3).zip`
- Source archive SHA-256: `546902b3a4826a410f0406e1a21c99512e7e21f9537c98405dce2e235c980b71`
- Internal release metadata identifies application version `0.8.0` and a cumulative M0–M10 snapshot; the archive README filename contains M13 wording. Internal metadata and actual source contents were treated as authoritative.
- No Git metadata was present in the archive.
- The original archive remains unmodified. Work was carried out in a separate extracted source tree.
- Baseline audit: `M7_M1_BASELINE_AUDIT.md`.
- Baseline portable core suite: 46/46 passed, as recorded in the M1 audit.

## 2. M2 — Workspace implementation

- The central Qt tab workspace contains Geometry / Mesh, Pressure, Velocity, Velocity Components, Vectors, Streamlines, Residuals, Drag, Lift, Force Components, Continuity, Flow Rates, Courant Number, Data Reports and Animation.
- Monitoring plots are central workspace tabs, not simultaneous bottom docks.
- The bottom dock contains Console and Simulation Progress together. The progress strip reports solver state, physical time, observed `deltaT`, elapsed wall-clock time and progress estimate where the configured end time permits one.
- The Simulation Tree remains on the left. Properties and OpenFOAM Integration remain optional docks and are not forced open in the default layout.
- Dock state version was bumped and Reset Workspace/default layout is retained to avoid obsolete layouts overriding the new workspace.
- The normal tree actions open task-specific pages. The legacy all-in-one “Engineering Physics” route is not used by the normal setup action.
- Dictionary naming in the Simulation Tree uses native terms: `momentumTransport`, `physicalProperties`, `fvSchemes`, `fvSolution`, `controlDict`, and native field paths.

## 3. M3 — Result views and scalar rendering

- Pressure, velocity magnitude, velocity components, vectors and streamlines are independent central views using the shared ResultsViewport and VTK result source.
- Pressure explicitly distinguishes `p` and `p_rgh`; it does not silently relabel modified pressure.
- Velocity magnitude and components are derived from actual `U`; the renderer resolves the actual point/cell array association and finite range.
- Mapper, contour filters, lookup table and legend use the selected data array and its corresponding scalar range.
- The previous “Filled contours” representation used continuously coloured surface rendering with contour lines. It has been replaced in source with `vtkBandedPolyDataContourFilter`, set to value scalar mode, with contour edges disabled, so the representation is an actual banded filled contour pipeline.
- CMake now requests and links VTK `FiltersModeling` for the banded filter.
- Vector glyphs and streamlines continue to use the actual `U` field.

**Runtime limitation:** VTK 9.4 headers/libraries are not installed in this environment, so the modified VTK/Qt source has not been compiled or run here. The field pipeline must still be verified against the user's actual cylinder case on Windows.

## 4. M4 — Live results, stop, and transient playback

- A 500 ms first-result discovery timer detects when the first actual field/time directory becomes available while `foamRun` is active.
- Once the shared results reader is attached, the ResultsViewport follow timer polls the case and requests a snapshot only when a newer actual numeric time is written. It does not re-read an unchanged selected timestep every poll.
- VTK reads run on a worker task rather than blocking the GUI thread.
- Manually selecting a historical time disables Follow Latest.
- Animation playback is disabled while the solver is running; the Animation tab contains the shared 3D ResultsViewport and its playback controls.
- On completion, user stop or failure, the live timer stops, partial written time directories are retained, the reader is refreshed, and playback is re-enabled.
- The existing WSL runner stop action sends SIGTERM to the verified `foamRun` PID and escalates to SIGKILL after 8 seconds if the process has not exited.
- A boundary-only view with no selected patches now reports the prerequisite before setting its asynchronous loading flag, avoiding a stuck “loading” state.

**Runtime limitation:** The process-control contracts and mock integration tests pass, but live snapshots, stopping a real Foundation 14 solver and playback against actual result directories have not been exercised in this environment.

## 5. ParaView post-processing

- Added an `Open in ParaView` Results action and Simulation Tree route.
- Launch uses Foundation 14 `paraFoam` through the configured WSL integration.
- The action prefers the remembered active simulation/configuration case; it asks for a folder only when no valid active case is remembered.
- It blocks launch while the solver is running and directs the user to use the embedded live snapshot view until the run is stopped/completed.

**Runtime limitation:** `paraFoam` is not installed in this environment, so external GUI launch remains target-machine verification.

## 6. Foundation 14 configuration additions in this candidate

- Dedicated `controlDict` editor and tree task; native `solver`, start/stop, `deltaT`, adaptive timestep, `maxCo`, `maxDeltaT`, write controls and output-format controls are exposed, with a Native Dictionary editing path for other entries.
- `fvSolution` has algorithm-specific SIMPLE/PISO/PIMPLE handling, correction controls, residual controls, per-field linear solver entries, common solver/GAMG settings, relaxation-factor entries and complete native text editing.
- Foundation 14 `physicalProperties` generation writes `viscosityModel constant`, kinematic `nu` and density `rho`; the Workbench accepts dynamic viscosity `mu` as an engineering input and derives `nu = mu/rho`, rather than writing a non-native `mu` key in this workflow.
- Structured momentum-transport selections include laminar, RAS standard `kEpsilon`, `kOmega`, `kOmegaSST`, and LES Smagorinsky/WALE. LES output uses `simulationType LES`, the model, `turbulence`, `delta cubeRootVol`, and `nut` field handling appropriate to these supported models.
- Native dictionary tree exposes further model-dependent fields and dictionaries including `0/nuTilda`, `0/R`, `0/v2`, `0/f`, `0/q`, `0/zeta`, transition fields, `constant/g`, `system/fvModels`, `system/fvConstraints`, and `system/decomposeParDict`.
- The Native OpenFOAM Dictionary editor preserves user-managed dictionaries/fields. Automatic model-specific field creation is not implemented for every registered Foundation 14 turbulence model; unsupported structured models are not advertised as automatically generated/validated. The full Foundation 14 guide lists additional RAS/LES models, so this remains a real future configuration-coverage gap.

## 7. Validation evidence

### Debug core build and tests

- Linux portable core build completed.
- 45 tests excluding the separately run mock-runner integration: 45/45 passed.
- `milestone10_runner_mock_integration` run separately: 1/1 passed.
- Total: **46/46 Debug core tests passed**.

### Release core build and tests

- Linux Release portable core build completed and all enabled core/test targets linked.
- 44 tests excluding the two long integration tests: 44/44 passed.
- `milestone10_benchmark_harness` run separately: 1/1 passed.
- `milestone10_runner_mock_integration` run separately: 1/1 passed.
- Total: **46/46 Release core tests passed**.

### Specific evidence

- `milestone7_workspace_redesign_structure_test.py`: passed after adding checks for central tabs, Console/Progress bottom panel, real banded contours, live-follow latest time, stop escalation, ParaView and model selections.
- `milestone7_physics_scope_routing_test.py`: passed.
- `physics_configuration_contract`: passed.
- `three_d_case_generator_contract`: passed, including RAS/LES model output checks.
- `engineering_model_setup_contract`: passed.
- `phase7_solver_process_control`: passed.
- `phase4_poiseuille_analytic_reference`: passed.
- Benchmark harness and mock-runner integration tests passed. These are harness/contract tests, not actual OpenFOAM CFD benchmark runs.

## 8. Environment and open release gates

The current execution environment does not contain Qt 6 development files, VTK 9.4 development files, OpenCASCADE, WSL, `foamRun` or `paraFoam`. CMake portable presets set `CFDWORKBENCH_BUILD_GUI=OFF`.

Therefore the following have **not** been validated here:

1. MSVC 2022 + Qt 6.12 + VTK 9.4.2 GUI compilation/linking.
2. Windows runtime DLL deployment and GUI startup.
3. Interactive tab layout, dock resizing, splitter behavior and per-tree-task dialogs.
4. Actual VTK pressure/velocity contours, vectors and streamlines on the cylinder case.
5. True live rendering while a Foundation 14 case is running.
6. Stop behavior against a real WSL `foamRun` process and post-stop transient playback.
7. `paraFoam` launch on the target WSL distribution.
8. Validation of all generated dictionaries by the Foundation 14 executable and a real CFD calculation/benchmark.

A complete Foundation 14 model catalogue contains more models than the structured subset implemented above. The GUI exposes native dictionary editing for advanced entries, but automatic field generation and validation for every available RAS/LES model remains open. It would be inaccurate to claim every Foundation 14 model is implemented.

## 9. Recommended target-machine validation sequence

Use the user's existing Windows installation (do not reinstall working tools without evidence of a missing dependency):

```powershell
cmake --preset windows-msvc2022 `
  -DCFDWORKBENCH_BUILD_GUI=ON `
  -DCFDWORKBENCH_ENABLE_VTK=ON `
  -DCFDWORKBENCH_REQUIRE_VTK=ON `
  -DCFDWORKBENCH_QT_ROOT="C:/Qt/6.12.0/msvc2022_64" `
  -DQt6_DIR="C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6" `
  -DVTK_DIR="C:/VTK/install/lib/cmake/vtk-9.4"

cmake --build --preset windows-debug --parallel
ctest --preset windows-debug
```

Then run an actual Foundation 14 transient case using the selected `writeControl`/`writeInterval` and verify: first live result arrival, updates at actual writes, manual old-time pinning, Stop, partial-time retention, Animation playback, and Open in ParaView. Verify Pressure and Velocity at several time directories and compare the rendered arrays/ranges to reader output. Finally run an agreed benchmark case and record mesh, BCs, residual thresholds, timestep, reference solution and drag/lift error.

## 10. Final status

M1 is complete. M2/M3/M4 source changes and portable regression contracts are implemented. Portable Debug and Release core tests pass 46/46 each. M5 has useful Foundation 14 configuration additions but complete runtime-model coverage is not yet done. M6 and M7 target-machine GUI/CFD validation remain open. This package is the next implementation checkpoint, **not a fully validated final M7 release**.
