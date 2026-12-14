# CFD Workbench Phase 3 + Phase 4 — Validation Report

**Baseline:** `benchmarks(20261130-103058).zip` (CFD Workbench 0.8.0)  
**Implementation date:** 2026-11-30  
**Scope:** Phase 3 ship-focused turbulence setup and Phase 4 temporal discretization  
**Source change set:** 27 modified baseline files; 4 added files (implementation guide, installation guide, validation report, and structure test). No baseline files were deleted.

## Implemented

### Phase 3 — Turbulence setup

- Preserved the existing Foundation 14 RAS, LES, and multiphaseEuler model registry and model-specific field generation.
- Added ship-resistance presets for k-ω SST with standard wall functions and continuous Spalding `nut`, plus k-ε comparison presets with both wall treatments.
- Added ship-RANS spatial-scheme presets for k-ω SST and k-ε, with individually editable gradient, momentum/turbulence convection, laplacian, interpolation and `snGrad` choices.
- Added a typed, persisted wall-treatment setting, with backward-compatible engineering-model format migration.
- Preserved the standard `kqRWallFunction`, `epsilonWallFunction`, `omegaWallFunction` and `nutkWallFunction` defaults. The optional continuous Spalding choice writes `nutUSpaldingWallFunction` for two-equation RANS `nut` fields.
- Restricted the Spalding selector to supported two-equation RANS configurations; it is not offered for `multiphaseEuler` until phase-specific handling is implemented.
- Retained turbulence intensity/length-scale initialization and model-required field generation. Model coefficients are left at Foundation 14 defaults unless explicitly overridden in native dictionaries.

### Phase 4 — Time discretization

- Preserved the existing `ddtSchemes` editor options: `steadyState`, `Euler`, `backward`, `CrankNicolson 0.5`, `CrankNicolson 0.9`, `CrankNicolson 1`, and `localEuler`.
- Added `d2dt2Schemes/default` to Project Simulation Setup and Physics Setup.
- Added project simulation schema 8; project schemas 1–7 migrate to `d2dt2Schemes/default Euler`.
- Added `d2dt2Schemes/default Euler` output and structural validation to the base, cavity, 3D, VOF and Eulerian case generators.
- Added safe insertion/update of `d2dt2Schemes` when editing an existing case that does not yet contain the dictionary.

Foundation 14 documents Euler as the available `d2dt2Schemes` scheme; the UI deliberately does not invent unsupported second-derivative choices. `localEuler` remains classified as local pseudo-time stepping, not a physical transient time integrator.

## Compatibility and regression protection

- No source files were deleted.
- The existing Phase 2 live-results pipeline remains in the source baseline; the Phase 2 contract test remains registered and passes.
- Legacy project and engineering-model serialization formats remain readable with conservative defaults.
- The overlay contains only changed/new implementation, test and documentation paths; it does not contain `build/`, `install/`, user case folders, or result directories.

## Validation performed in this environment

| Check | Result |
|---|---|
| CMake configure: Linux portable Release | Passed |
| C++ core Release build, GCC 14.2 | Passed |
| Clean extraction of complete ZIP, fresh configure/build | Passed |
| CTest regression suite (working tree and clean extraction) | **66/66 passed in each run** |
| Phase 2 live visualization structure/contract | Passed |
| New Phase 3/4 source contract | Passed |
| Legacy `d2dt2Schemes` insertion regression | Passed |
| Case-generator contracts: base, cavity, 3D, VOF, Eulerian | Passed |

Build configuration: `CFDWORKBENCH_BUILD_GUI=OFF`, `CMAKE_BUILD_TYPE=Release`. The portable build emitted a CMake warning that OpenCASCADE was not found, so native CAD import was disabled in this validation environment.

## Not verified here

- Windows MSVC / Qt 6 GUI compilation and runtime.
- VTK-enabled GUI compilation or actual interactive live visualization.
- OpenCASCADE-native CAD import in the target build.
- Parsing or execution of generated cases by a live OpenFOAM Foundation 14 installation (`foamRun` / `foamDictionary` were not available here).
- Real ship resistance convergence, force coefficients, y+ distribution, mesh independence, time-step independence, or actual 7.5-million-cell FPS/RAM/GPU performance.

The 66 passing tests validate the portable core, structural contracts, generated dictionary content and mocked workflows. They do not certify those unexecuted target-machine or physical-simulation conditions.

## Required Windows acceptance

1. Build with the project's `windows-msvc2022` preset and the installed Qt 6 / VTK / MSVC toolchain.
2. Generate SST standard-wall-function, SST Spalding, and k-ε comparison hull cases.
3. Parse dictionaries and run `checkMesh` with the target Foundation 14 installation.
4. Inspect actual hull `y+`, boundary-layer resolution, mesh quality, residuals, mass conservation, and resistance convergence.
5. Perform mesh and time-step refinement; compare against a recognized ship benchmark.
6. Repeat the Phase 2 live-results acceptance test on the large ship case.

## Technical references

- ITTC (2024), *Practical Guidelines for Ship Resistance CFD*: https://www.ittc.info/media/11960/75-03-02-04.pdf
- ITTC (2024), *Practical Guidelines for Ship CFD Applications*: https://www.ittc.info/media/11958/75-03-02-03.pdf
- OpenFOAM Foundation v14 User Guide, *Numerical schemes*: https://doc.cfd.direct/openfoam/user-guide-v14/fvschemes
- OpenFOAM Foundation v14 User Guide, *Turbulence models*: https://doc.cfd.direct/openfoam/user-guide-v14/turbulence
