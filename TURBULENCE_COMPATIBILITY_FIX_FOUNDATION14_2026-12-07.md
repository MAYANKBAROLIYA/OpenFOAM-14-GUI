# CFD Workbench — Foundation 14 turbulence compatibility fix

## Baseline

This release is based on the exact user-supplied archive `benchmarks(20261207-181841).zip`.

Baseline SHA-256: `a34701854b8ce67b364c6306b4a67f2430af54b71fb0a06a908e2fb0be5963fb`

## What changed

### VOF (`incompressibleVoF`)

- Added a `wallDist` sub-dictionary to generated `system/fvSchemes`, using the configured wall-distance method or `meshWave` by default.
- Made the base turbulence solver pattern match transported scalar fields with suffixes.
- Added a Foundation 14 final-iteration solver pattern for the selected transported fields. For k-omega SST this covers `kFinal` and `omegaFinal`; it uses the configured final tolerance and relative tolerance and inherits the configured `U` linear solver settings.
- Added generated-case validation for `wallDist` and the final-iteration solver pattern.

VOF keeps the same RAS/LES selection list as the incompressible single-phase workflow. The VOF solver uses a single mixture momentum/turbulence model; the Foundation 14 class documentation explicitly describes mixture-level laminar, RAS and LES modelling.

### Eulerian (`multiphaseEuler`)

- Added the configured/default `wallDist` method to generated `system/fvSchemes`.
- Added final-iteration solver patterns for phase-qualified velocity, energy and turbulence fields, including names such as `U.waterFinal`, `e.waterFinal` and `omega.waterFinal`.
- Final turbulence settings use the configured final tolerance and relative tolerance.
- Strengthened generated-case validation so a selected transported turbulence model must have its corresponding phase-qualified final solver pattern.

The Eulerian model list intentionally follows the models registered for Foundation 14's phase-compressible/multiphaseEuler implementation. The UI keeps the common standard choices (kEpsilon, RNGkEpsilon, kOmegaSST, Smagorinsky and kEqn) and the available phase-specific models. It does not expose every incompressible-only model as an Eulerian option: those names are not necessarily registered for that solver and exposing unsupported selections would simply move the failure to run time.

### Engineering Model UI

Added an explanatory note beneath the momentum-transport selector. It explains that VOF shares the single-phase RAS/LES model selection and that Eulerian options are limited to Foundation 14's phase-compressible registration table.

## Regression coverage

Extended the existing VOF and Eulerian model-selection integration tests. Each available turbulence choice is generated and checked for the expected `wallDist` and final solver dictionary entries, in addition to the existing momentum-transport checks.

## Validation performed

- CMake Linux core-validation preset configured successfully.
- Core C++ target and test executables compiled successfully with GCC 14.2.
- Final targeted CTest run: 3/3 passed (`multiphase_vof_contract`, `multiphase_eulerian_contract`, `multiphase_ui_integration_structure`).
- In the broader CTest run, 72 tests completed successfully before the command time limit interrupted the remaining long-running test; that final test (`milestone10_runner_mock_integration`) passed when run separately. The earlier and separately executed results therefore cover all 73 test cases. The multiphase and UI integration tests were rerun after the final validator refinement.

## Runtime validation boundary

This environment does not have `foamRun` or a Windows/WSL OpenFOAM Foundation 14 runtime installed, so an actual OpenFOAM solve was not executed here. The package verifies generation and validation of the dictionaries, but it does not claim a successful Foundation 14 runtime solve. The Linux validation preset also had the GUI disabled; the Qt dialog source change was covered by the UI structural test, not a Qt GUI compilation in this environment.

## Foundation 14 references checked

- `incompressibleVoF` solver module description: https://cpp.openfoam.org/v14/classFoam_1_1solvers_1_1incompressibleVoF.html
- Phase-compressible base model registration (`kEpsilon`, `RNGkEpsilon`, `kOmegaSST`, `Smagorinsky`, `kEqn`): https://cpp.openfoam.org/v14/phaseCompressibleMomentumTransportModels_8C_source.html
- Additional `multiphaseEuler` phase-specific registrations: https://cpp.openfoam.org/v14/momentumTransportModels_8C.html
