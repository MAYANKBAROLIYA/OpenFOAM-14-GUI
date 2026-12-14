# CFD Workbench M17.3 — Phase 0–3 VOF handoff

## 1. Baseline and scope

The uploaded archive is the CFD Workbench 0.8.0 / M17.3 source package. The owner explicitly confirmed that the single-phase solver was updated after the README's older checkpoint and is currently working. The old README checkpoint was therefore not treated as the current solver state. This document and the opening section of the updated README are the authoritative status for this delivery.

The Workbench remains an OpenFOAM frontend. OpenFOAM Foundation 14 performs the CFD calculation; Workbench owns project setup, mesh/case workflows, solver process integration, monitoring and results presentation.

The intended selectable physics configurations are:

- `singlePhase`: existing workflow and generator retained.
- `vof`: new, separate two-incompressible-phase VOF path using the Foundation 14 `incompressibleVoF` solver module.
- `eulerian`: model-selection and phase-material persistence foundation only. The Foundation 14 `multiphaseEuler` case generator is Phase 4 work and must not silently fall back to single-phase.

## 2. Phase status

| Phase | Delivered in source | Validation status |
|---|---|---|
| 0 — source audit and baseline lock | Source/package inventory, build/test baseline, Foundation 14 solver/module research, extension-point map | Complete for the available environment. Windows/WSL source environment itself could not be queried from this container. |
| 1 — multiphase model foundation | Backward-compatible project metadata, Single-phase/VOF/Eulerian selection, phase definitions/material storage, VOF input validation | Portable contract tests passed. Qt GUI compilation remains unverified here because Qt 6 is not installed in this environment. |
| 2 — VOF case generation | Separate VOF generator, Foundation 14 native dictionaries, alpha initialisation and patch fields, safe staging/backup, native case-tree files, solver preflight integration | Portable generation and structural tests passed. Actual Foundation 14 dictionary parsing and `gmshToFoam` conversion must still be run on the target Ubuntu/WSL installation. |
| 3 — VOF validation and integration | Alpha-field discovery, Phase Fraction results workspace, alpha field selector in transient animation, VOF monitor field list, native alpha-extrema and phase-volume function objects, Foundation 14 runtime acceptance script | Portable software integration and generated-case structure tests passed. Phase 3 is **not numerically/runtime validated**: actual `foamRun`, hydrostatic/dam-break accuracy, alpha bounds, conservation values and interactive VTK animation still require the target Foundation 14 + Windows/Qt/VTK environment. |

## 3. Phase 0 audit findings

### Existing architecture reused

- `ProjectStore` is the project metadata persistence boundary.
- `ThreeDCaseGenerator` is the existing imported-mesh 3D case generator. VOF composes over it for common mesh scaffolding but writes its own phase-specific dictionaries and marker.
- The existing conversion helper performs Gmsh-to-OpenFOAM conversion, patch mapping, `cellZones` validation and `checkMesh` assessment.
- `inspectSolverCase` is the solver preflight boundary.
- The existing WSL process backend launches Foundation 14 `foamRun`.
- `VisualizationCaseInspector`, `ResultsViewport` and `PostProcessingWidget` form the results field/time/animation path.

### Environment and baseline

Available for portable validation: GCC 14.2, CMake 3.31.6 and the repository's `linux-core-validation` preset. Not available here: Qt 6 SDK, `qmake6`, OpenFOAM Foundation 14 tools, `foamVersion`, `wsl.exe`, and the target Windows/MSVC runtime.

Before edits, the core Debug build completed successfully and all 53 existing CTest tests passed. After the Phases 0–3 changes, both `linux-core-validation` (Debug) and `linux-core-release` (Release) builds completed successfully. The final post-change CTest suite contains 54 tests and passed **54/54 in Debug and 54/54 in Release**. The long process-sync/mock tests were run separately or in bounded batches to avoid the command harness timeout. `bash -n scripts/validate-vof-foundation14.sh` also passed. The portable CMake presets disable the Qt GUI; these results do not validate GUI compilation.

### Foundation 14 solver choice

The generated VOF case selects:

```foam
solver incompressibleVoF;
```

and launches via `foamRun`. Do not replace this with the legacy `interFoam` command. Foundation 14 also contains a distinct `multiphaseEuler` solver module; it is not the solver for this VOF case.

Foundation 14's dam-break guide uses `incompressibleVoF`, per-phase `physicalProperties.<phase>` dictionaries, `phaseProperties`, `p_rgh`, the `alpha` field and native alpha/MULES controls. It also documents zonal box initialization in the `alpha` field, the `interfaceCompression` convection scheme, `maxAlphaCo`, and `foamRun`. The generated `fvSchemes` follows the Foundation 14 reference defaults for Laplacian and `snGrad` (`Gauss linear uncorrected` and `uncorrected`). References: <https://doc.cfd.direct/openfoam/user-guide-v14/dambreak> and Foundation 14 API documentation for `volFieldValue`: <https://cpp.openfoam.org/v14/classFoam_1_1functionObjects_1_1fieldValues_1_1volFieldValue.html>. Foundation 14's `volFieldValue` reference documents `cellZone all` and `volIntegrate` for integrating the alpha field over the full mesh.

## 4. VOF implementation details

### Model configuration and project compatibility

New source module:

- `src/physics/multiphase_model.h`
- `src/physics/multiphase_model.cpp`

The configuration stores the selected model, phase names, density and dynamic viscosity, VOF surface tension, gravity, initial alpha mode/values/box and alpha patch overrides. VOF validation currently restricts this implementation to exactly two incompressible phases. Existing version-1 `.cfdw` project files without the new optional metadata keys continue to load.

The first Workbench VOF generator supports a 3D imported Gmsh volume mesh (including an explicitly extruded 2D mesh), transient PIMPLE and laminar momentum transport. Other VOF turbulence configurations are rejected rather than emitting a partly configured case.

### Generated native VOF case

New source module:

- `src/backends/openfoam/vof_case_generator.h`
- `src/backends/openfoam/vof_case_generator.cpp`

The generator writes or updates the native case files, including:

- `system/controlDict` with `solver incompressibleVoF`, adaptive time stepping and `maxAlphaCo`.
- `system/fvSchemes` with interface-compression convection for `alpha` and density-weighted momentum convection.
- `system/fvSolution` with alpha correctors/sub-cycles, MULES settings and PIMPLE controls.
- `0/alpha.<phase1>`, with uniform or zonal box initialisation.
- `0/U` and `0/p_rgh`; the incompatible single-phase `0/p` is removed from the staged VOF case.
- `constant/phaseProperties`, `constant/physicalProperties.<phase1>`, `constant/physicalProperties.<phase2>` and `constant/g`.
- `system/cfdw-engineering-model.cfg` and `system/cfdw-vof.properties` Workbench contracts used by mesh/solver preflight.
- `system/cfdworkbenchVofDiagnostics`, included from `system/controlDict`, with `fieldMinMax` alpha bounds and `volFieldValue` phase-volume integration.

The generated case remains a normal OpenFOAM case. Native dictionary access remains available through the existing case browser/editor. The reference-case Laplacian and normal-gradient settings are `Gauss linear uncorrected` and `uncorrected`, respectively; a dedicated test locks those Foundation 14 values.

### Boundary conditions

- Alpha conditions are inferred from the saved engineering patch roles by default: velocity inlet → `fixedValue`, pressure outlet → `inletOutlet`, wall/open/default → `zeroGradient`, and mesh constraints retain their `empty`, `symmetry` or `wedge` type.
- Explicit per-patch VOF alpha overrides are supported by the model data contract and native `0/alpha.<phase1>` remains editable. The current project dialog does not yet expose a full per-patch alpha-condition table; refine `0/alpha.<phase1>` directly for non-default use and preserve that edit with a backup before regenerating.
- `p_rgh` pressure boundaries map from the existing engineering model roles; pressure outlet defaults to `fixedValue`, no-slip wall defaults to `fixedFluxPressure`, and `totalPressure` maps to the Foundation 14 `prghTotalPressure` form.
- Unsupported pressure-condition combinations are rejected by the generator rather than silently emitted.

### Safe update policy

- VOF cases use their own `.cfdworkbench-vof-generated` marker.
- New files are generated in a staging directory, structurally checked, then committed.
- Recognised prior VOF cases are retained as complete timestamped backups before replacement.
- Non-empty unrecognised targets are refused; user-owned case directories are not overwritten.
- Existing single-phase targets are not accepted as VOF-owned targets.

## 5. Results, visualization and animation

The VTK results reader and case-field discovery now recognize all fields named `alpha.<phase>` in addition to `p`, `p_rgh` and `U`.

The UI additions include:

- A central `Phase Fraction (VOF)` results workspace.
- A phase field selector populated from actual result fields.
- Alpha fields shown as scalar fields in the VTK results viewport, with a phase-fraction title/legend.
- A transient animation field selector for `p`, `p_rgh`, `U` and `alpha.<phase>`.
- Selecting alpha in the animation toolbar switches the shared results viewport to Phase Fraction mode and selects the chosen alpha field across saved time directories.
- The alpha field selector remains enabled for a live solver view. Time-step playback itself is enabled when at least two saved result times are available and the solver is not running.

The portable visualization-case tests check alpha field discovery, including alpha-only datasets. The VTK/Qt source could not be compiled or interactively exercised in this container.

## 6. Native diagnostics and target runtime acceptance

Each generated VOF case includes Foundation 14 function objects for:

- `fieldMinMax` on the transported alpha field: review the minimum and maximum against `[0,1]`, allowing only round-off tolerance.
- `volFieldValue` with `cellZone all` and `operation volIntegrate`: review the integrated phase volume over saved times.

For a closed impermeable domain, compare the integrated alpha volume over time. For an open domain, account for net boundary phase flux before treating a change in in-domain phase volume as a conservation failure.

After mesh conversion, run:

```bash
source /path/to/OpenFOAM-14/etc/bashrc
./scripts/validate-vof-foundation14.sh /path/to/generated/VOF/case
```

The script checks the Foundation release and native solver selector, runs `checkMesh`, launches `foamRun`, and checks for saved alpha fields and native diagnostic output. It deliberately does not claim a case-specific numerical conservation tolerance or compare dam-break results with an analytical/reference solution. Those checks require recording mesh, timestep, solver logs, alpha extrema, integrated phase volume and reference comparison on the actual Foundation 14 installation.

Minimum target-machine test matrix before marking Phase 3 fully validated:

1. Run a closed-domain static/hydrostatic VOF case; check the interface remains stationary and the pressure/gravity equilibrium is physically consistent.
2. Run a small dam-break/advection case on a documented mesh and timestep; check the expected interface motion.
3. Record `min(alpha)` and `max(alpha)` at every written time; require no material excursion outside `[0,1]`.
4. Compare `volIntegrate(alpha.<phase1>)` through time. Use net boundary phase flux for open cases; use phase-volume constancy for impermeable closed cases.
5. Confirm `foamRun` reaches the requested end time, writes diagnostics, and exits normally.
6. Open the case in the Workbench Results viewport and an independent OpenFOAM-compatible VTK/ParaView reader; select alpha and animate across at least two saved times.
7. Run the entire regression suite and the Windows/Qt build after the target checks.

## 7. Source files changed or added in this delivery

- `CMakeLists.txt`
- `README.md`
- `src/physics/multiphase_model.h` (new)
- `src/physics/multiphase_model.cpp` (new)
- `src/core/project_store.h`
- `src/core/project_store.cpp`
- `src/backends/openfoam/vof_case_generator.h` (new)
- `src/backends/openfoam/vof_case_generator.cpp` (new)
- `src/backends/openfoam/three_d_case_generator.cpp`
- `src/backends/openfoam/solver_execution.h`
- `src/backends/openfoam/solver_execution.cpp`
- `src/ui/results_viewport.h`
- `src/ui/results_viewport_stub.cpp`
- `src/ui/results_viewport_vtk.cpp`
- `src/ui/post_processing_widgets.h`
- `src/ui/post_processing_widgets.cpp`
- `src/app/main_window.cpp`
- `tests/multiphase_vof_tests.cpp` (new)
- `tests/visualization_case_tests.cpp`
- `scripts/validate-vof-foundation14.sh` (new)

The GUI source changes need a target Windows/Qt build. Do not interpret a portable core compile as a GUI build result.

## 8. Commands and portable test evidence

Configure and build:

```bash
cmake --preset linux-core-validation
cmake --build --preset linux-core-validation -j2
```

Focused VOF/regression checks:

```bash
ctest --test-dir build/linux-core-validation --output-on-failure \
  -R 'multiphase_vof_contract|visualization_case_contract|solver_execution_contract|three_d_case_generator_contract|core_contract'
```

Baseline before changes: 53/53 pre-existing tests passed. Final post-change result: **54/54 CTest tests passed in Debug and 54/54 passed in Release**. Commands used:

```bash
cmake --preset linux-core-validation
cmake --build --preset linux-core-validation -j2
ctest --test-dir build/linux-core-validation --output-on-failure -I 1,25
ctest --test-dir build/linux-core-validation --output-on-failure -I 26,50
ctest --test-dir build/linux-core-validation --output-on-failure -R '^(phase7_solver_wrapper_live_sync|milestone9_post_processing_structure|milestone10_benchmark_harness|milestone10_runner_mock_integration)$'

cmake --preset linux-core-release
cmake --build --preset linux-core-release -j2
ctest --test-dir build/linux-core-release --output-on-failure -I 1,25
ctest --test-dir build/linux-core-release --output-on-failure -I 26,50
ctest --test-dir build/linux-core-release --output-on-failure -R '^(phase7_solver_wrapper_live_sync|milestone9_post_processing_structure|milestone10_benchmark_harness|milestone10_runner_mock_integration)$'

bash -n scripts/validate-vof-foundation14.sh
```

The GUI is not enabled in these Linux core presets. Qt/VTK source compilation and interactive behavior remain unverified here.

## 9. Not included / next work

- Foundation 14 Eulerian `multiphaseEuler` model-specific dictionaries, phase-system and interaction-model UI, case generation, preflight and verification (Phases 4–5).
- Runtime-validated VOF static/hydrostatic and dam-break benchmarks on the user's Foundation 14 WSL installation (target acceptance pending; Phase 3 remains not numerically validated).
- Native Windows Qt/MSVC build and interactive VTK animation verification (target acceptance pending).
- Shared single-phase/VOF/Eulerian integration regression and project-switching checks (Phase 6).
- Final friend/distribution package (Phase 7; intentionally not prepared).
