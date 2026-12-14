# CFD Workbench Multiphase Development Handoff — Phases 0–7

**Source baseline:** M17.3 / CFD Workbench 0.8.0  
**Development label:** M17.3-multiphase-dev  
**Date:** 2026-11-26  
**Scope:** Preserve the user-confirmed working single-phase baseline; add Foundation 14 VOF and Eulerian workflows without replacing the single-phase path.

## 1. Delivery status at a glance

This is a historical Phases 0–5 snapshot. The Phase 6/7 source integration and latest 60-test portable validation supersede the Phase 6/7 status in this earlier handoff; see `PHASE6-7_COMPLETION_HANDOFF.md` and `PHASE6-7_VALIDATION_RESULTS.md`. Phase 3/5 numerical CFD acceptance and the final Windows friend installer remain gated on target-machine tests.

| Phase | Source implementation | Portable verification | Target runtime / acceptance | Status |
|---|---|---|---|---|
| 0 — source audit and baseline lock | M17.3 source inspected; architecture and existing single-phase path mapped | Existing baseline and subsequent regressions recorded | Baseline was user-confirmed; no Foundation14 environment in this host | Complete |
| 1 — multiphase model foundation | Single-phase, VOF and Eulerian project configurations; versioned model persistence; validation | Old-project and model-serialization tests pass | Native GUI save/load requires Windows Qt test | Implemented; portable tests pass |
| 2 — VOF case generation | Separate `incompressibleVoF` generator and native dictionaries/fields | Generated-case structural contract passes | Foundation14 parser, mesh conversion and `foamRun` not run here | Implemented; runtime pending |
| 3 — VOF validation/integration | Alpha diagnostics, field discovery, animation selection and live-frame completeness | VOF generator, alpha discovery, frame-gating and monitoring tests pass | Hydrostatic and dam-break numerical benchmarks and interactive VTK animation pending | Source integration present; runtime validation pending |
| 4 — Eulerian model foundation/generation | Separate `multiphaseEuler` generator, phase materials, pair interactions, phase fields, diagnostics, solver dispatch and monitor support | Eulerian generator, persistence, dispatch and monitor tests pass | Foundation14 parser/solver runtime not run here | Implemented; runtime pending |
| 5 — Eulerian validation | Target-machine validation script and alpha/phase-volume diagnostics included | Portable generated-case tests and script syntax pass | Bubble-column/fluidised-bed benchmark, conservation and phase-continuity checks not run here | Partially implemented; numerical acceptance pending |
| 6 — shared workflow/regression | 2D extrusion dispatch, Eulerian marker lifecycle, results roots, phase monitoring, vector/scalar visualization routing | 60/60 Debug and 60/60 Release CTest | Windows GUI/VTK and WSL runtime pending | Portable integration passes; target acceptance pending |
| 7 — source delivery/acceptance workflow | Root-level overlay package, all-target Windows build/test script, handoff and acceptance steps | Archive extraction and portable tests pass | Windows/MSVC/Qt/VTK and Foundation 14 tests not run in this host | Source milestone delivered; final friend installer remains gated |

## 2. Preserved existing workflow

The original single-phase implementation remains on its existing code path. The new VOF and Eulerian paths have separate model configurations and generators. The shared Workbench infrastructure is reused for project storage, mesh/patch discovery, WSL process execution, case browsing, monitoring, and VTK result discovery where appropriate.

No single-phase numerical solver was rewritten or replaced. The single-phase project schema is still loaded through backward-compatible defaults; simulation setup schema 7 adds the selected pressure field while accepting schema 1–7 input. Schema 6 projects retain their former `p` pressure-field default.

## 3. Model workflows delivered

### 3.1 Single-phase

- Existing single-phase case generator, solver dispatch, native dictionary editor, run/stop workflow, monitoring and visualization remain the default path.
- Existing force and force-coefficient monitoring remains available for the single-phase model.
- Regression tests continue to cover case generation, solver execution, monitor setup, visualization field discovery and project persistence.

### 3.2 VOF

- Native Foundation 14 solver module: `incompressibleVoF`, launched through `foamRun` (not legacy `interFoam`).
- Separate VOF generator and project model selection.
- Phase properties, gravity, surface tension, uniform/box alpha initialization, interface and time-step controls.
- Native `0/alpha.<phase1>`, `0/U`, `0/p_rgh`, `constant/phaseProperties`, phase thermophysical property files, `constant/g`, `system/fvSchemes`, `system/fvSolution`, diagnostics and model metadata.
- `maxAlphaCo`, MULES/alpha controls, alpha-bound and integrated phase-volume function objects.
- VOF results field discovery; scalar alpha field selection; phase-fraction contour workspace; animation selection across actual saved time directories.
- Live result discovery does not advance to a newer VOF time until the declared `alpha.<phase>` field, velocity and pressure are all present.
- VOF generation currently requires a 3D volume mesh (a planar mesh must first be extruded) and the generated verified workflow is laminar. RAS/LES VOF phase-transport support is not claimed.

### 3.3 Eulerian multiphase

- Native Foundation 14 solver module: `multiphaseEuler`, launched through `foamRun`.
- Separate model and generator; 2–8 configured compressible phases.
- Per-phase density, viscosity, initial volume fraction, constant diameter, `residualAlpha`, `alphaMax`, molecular weight, heat capacity, Prandtl number and supported equation-of-state selection (`rhoConst` or `perfectGas`).
- Native `constant/phaseProperties`, `constant/momentumTransfer`, `constant/heatTransfer`, `constant/physicalProperties.<phase>`, `constant/momentumTransport.<phase>`, gravity, phase-specific `0/alpha.<phase>`, `0/U.<phase>`, `0/e.<phase>`, common `0/p_rgh`, `system/fvSchemes`, `system/fvSolution` and diagnostic function objects.
- Implemented closures are deliberately limited to Schiller–Naumann drag, constant-coefficient virtual mass, optional Ranz–Marshall heat transfer and optional constant phase-pair surface tension. The generated model keeps lift, wall-lubrication and turbulent-dispersion groups empty; these closures are not exposed as active physics.
- PIMPLE includes the Foundation14 phase-flow correction switches verified against the v14 `bubbleColumn` reference dictionary.
- Eulerian requires a 3D volume mesh (or an explicitly extruded 2D mesh), transient PIMPLE and phase-specific laminar transport in this first implementation. RAS/LES, interphase mass transfer, population balance, non-constant diameter models and detailed phase-specific patch-composition editors are not included in this release. Native `0/alpha.<phase>` and related dictionaries remain editable through the case browser/editor.
- Per-phase alpha bounds and integrated phase volumes are configured through native function objects.

## 4. Visualization, animation and monitoring acceptance matrix

| Feature | Source path present | Portable check | Interactive / solver result check |
|---|---|---|---|
| VOF alpha field discovery | Yes | Pass | Pending Foundation14 result read |
| VOF phase-fraction scalar/contour workspace | Yes | Source contract + core discovery pass | Pending Qt/VTK runtime |
| VOF animation field selector (`alpha.<phase>`, `U`, `p_rgh`) | Yes | Source contract pass | Pending actual time-series playback |
| VOF incomplete-time gating (requires `alpha.<phase>`) | Yes | Test passes | Pending concurrent solver test |
| Eulerian per-phase alpha / U / e field discovery | Yes | Test passes | Pending Foundation14 results |
| Eulerian phase-velocity magnitude/component selection | Yes | Source contract pass | Pending Qt/VTK runtime |
| Eulerian phase energy/temperature scalar field selector | Yes | Source contract pass | Pending Qt/VTK runtime |
| Eulerian animation across saved times | Yes | Source contract pass | Pending real solver output |
| Eulerian complete-frame gating (`p_rgh` + all phase alpha/U/e) | Yes | Test passes | Pending concurrent solver test |
| VOF/Eulerian `p_rgh` pressure-drop monitor | Yes | Post-processing tests pass | Pending Foundation14 output |
| Eulerian phase mass flux `alphaRhoPhi.<phase>` | Yes | Post-processing tests pass | Pending actual generated field and function-object run |
| Phase alpha extrema and volume-integral diagnostics | Yes | Generator structural tests pass | Pending function-object runtime output |
| Single-phase `forceCoeffs` | Preserved for single-phase; explicitly disabled in multiphase UI/generation | Structure and regression tests pass | Existing Foundation14 baseline remains user-confirmed; new target run not performed |
| Mixture-integrated Cd/Cl/Cm for multiphase | Not provided | Not applicable | Not claimed; needs a separately validated force formulation |

## 5. Portable build and regression evidence

Environment: GCC 14.2, CMake 3.31.6, Linux portable core configuration with `CFDWORKBENCH_BUILD_GUI=OFF`, `CFDWORKBENCH_ENABLE_OCCT=OFF`.

- Debug configuration and build: completed.
- Debug CTest: **58/58 passed** (runs were split into bounded batches; the live-sync and runner-mock tests were also verified individually).
- Release configuration and build: completed.
- Release CTest: **58/58 passed** (20 + 20 + 11 + 1 + 6).
- Focused VOF/Eulerian/project/visualization/post-processing tests: 5/5 passed.
- `bash -n` on both Foundation 14 validation scripts: passed.
- New source structure contracts cover three model routes, native solver selector names, phase dictionaries, pressure/phase-flux monitors, VOF frame gating, phase scalar/velocity selection and animation routing.

These are portable C++ and source-structure results. They do not include a Qt build, a VTK rendering test, Foundation14 dictionary parsing or a CFD solution.

## 6. Performance benchmark evidence

These are application-side microbenchmarks, not physics-solver benchmarks.

| Benchmark | Build | Workload | Observed result |
|---|---|---|---|
| Visualization case inspection | Debug | 500 numeric time directories × 10 inspector scans | 0.011821 s; 846.0 scans/s |
| Visualization case inspection | Release | 500 numeric time directories × 10 inspector scans | 0.004898 s; 2,041.5 scans/s |
| Solver log parser | Release | Synthetic 400,000 lines / 28.5 MB, ten repetitions | 4.337 s; 92,229.3 lines/s; 6.57 MB/s |

The visualization benchmark fixture contains only synthetic `p` and `U` files and measures filesystem/time-directory discovery. The parser benchmark uses synthetic OpenFOAM-like logs. Neither measures VTK rasterization, interface-capturing performance, CFD throughput, conservation or benchmark error.

## 7. Required target-machine validation

This host has no Qt 6 Widgets package, MSVC/Windows runtime, WSL2, `foamVersion`, or OpenFOAM Foundation 14 installation. The following must therefore be run on the user's Windows/WSL Foundation14 machine before the product can be called fully validated:

1. Build the full Windows Qt 6 / VTK application with the documented MSVC preset; launch it and inspect Physics Setup, the native case browser, Results, Phase Fraction and Animation tabs.
2. Generate a VOF case, convert the MSH mesh using the existing `gmshToFoam` path, check that `checkMesh` reports `Mesh OK`, and run `scripts/validate-vof-foundation14.sh <case>`.
3. Run and document a closed-domain static/hydrostatic case and a dam-break/interface-advection case. Record alpha minimum/maximum, phase volume over time, continuity and mesh/time-step refinement. Compare the dam-break interface with the Foundation14 tutorial/reference or a documented analytical/numerical reference.
4. Generate an Eulerian bubble-column or fluidised-bed case, convert/check the mesh, and run `scripts/validate-eulerian-foundation14.sh <case>`.
5. Record phase fractions, per-phase continuity/mass balance, pressure drop, gas holdup or solids distribution as appropriate. Compare with the Foundation14 `bubbleColumn` or `fluidisedBed` reference at matching geometry, material properties, drag/heat-transfer models, mesh and time controls. Run mesh and time-step sensitivity before claiming a benchmark pass.
6. Load the actual results in VTK. Select each `alpha.<phase>`, `U.<phase>`, `e.<phase>` and `p_rgh` field; move between times; play/pause/step animation; verify no time is shown as complete until all model-required arrays exist.
7. Re-open and re-run a legacy single-phase `.cfdw` project and its existing generated case; compare generated files, command path, monitor histories and visualizations against the user-confirmed single-phase baseline.
8. Only after those checks pass, produce and test the final Windows/WSL friend distribution package on a clean target environment.

### VOF runtime validation command

```bash
source /path/to/OpenFOAM-14/etc/bashrc
./scripts/validate-vof-foundation14.sh /path/to/generated/VOF/case
```

### Eulerian runtime validation command

```bash
source /path/to/OpenFOAM-14/etc/bashrc
./scripts/validate-eulerian-foundation14.sh /path/to/generated/Eulerian/case
```

The scripts run `checkMesh`, use the `foamRun` executable with the native `solver` module from `system/controlDict`, check saved phase fields, and verify generated diagnostic output. They do not automatically certify conservation or a numerical benchmark tolerance; those comparisons must be recorded separately.

## 8. Key source files added or extended

- `src/physics/multiphase_model.h/.cpp` — model types, phase/material/interaction configuration, validation and serialization.
- `src/backends/openfoam/vof_case_generator.h/.cpp` — independent Foundation14 VOF generator.
- `src/backends/openfoam/eulerian_case_generator.h/.cpp` — independent Foundation14 Eulerian generator.
- `src/backends/openfoam/solver_execution.cpp` — Eulerian model preflight and `multiphaseEuler` recognition.
- `src/app/main_window.cpp` — Physics model selection, phase editor, generator dispatch and monitor setup.
- `src/backends/openfoam/visualization_case.cpp/.h` — phase-field discovery and model-specific complete-frame detection.
- `src/ui/results_viewport_vtk.cpp` — alpha/phase velocity and scalar result selection.
- `src/ui/post_processing_widgets.cpp` — animation field selection for VOF and Eulerian phase arrays.
- `src/backends/openfoam/post_processing.cpp/.h` — `p_rgh` pressure-drop and phase mass-flux monitor support.
- `src/core/project_simulation_setup.cpp/.h` — schema 7 model-aware monitor pressure/flow fields, backward-compatible old schema load.
- `scripts/validate-vof-foundation14.sh`, `scripts/validate-eulerian-foundation14.sh` — target-machine validation scripts.
- `tests/multiphase_eulerian_tests.cpp`, `tests/visualization_case_tests.cpp`, `tests/post_processing_tests.cpp`, `tests/multiphase_ui_integration_structure_test.py` — new multiphase contract and regression tests.

## 9. Release decision

Do not use this source archive as the final friend installer. It is the complete portable development-source milestone for continuation and target-machine validation. Phase 7 distribution remains blocked until the VOF and Eulerian solver runtime benchmarks, native GUI/animation tests and single-phase target regression described above have been run and recorded.
