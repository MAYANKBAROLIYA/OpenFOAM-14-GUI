# Editing incompressible VOF and Eulerian simulation inputs

This build provides two complementary parameter-editing layers:

1. **Physics → Configure Physics** contains typed controls for the parameters implemented by the current Foundation 14 VOF and Eulerian case generators.
2. **Simulation Tree → Multiphase Simulation Inputs** and **All Native Case Files** open the real OpenFOAM files under the active `case/` directory. The native editor exposes the complete dictionary text, including every internal-field value, patch boundary condition, model coefficient, nested dictionary, and advanced/custom entry that exists in the case.

The second layer is the universal escape hatch for parameters that are not currently represented by a dedicated widget. A text editor is necessary because Foundation dictionaries support arbitrary nested structures and optional closure-specific parameters; the application must not pretend that a text field in a generic form makes an unsupported solver closure available.

## Native case locations

| GUI section | OpenFOAM path | Main contents |
|---|---|---|
| Initial Fields and Boundary Conditions | `0/` | `U`, VOF `p_rgh`, Eulerian `p_rgh`, `alpha.<phase>`, `U.<phase>`, `e.<phase>`, all internal fields and patch dictionaries |
| Physical Properties and Phase Models | `constant/` | `g`, `phaseProperties`, `physicalProperties.<phase>`, `momentumTransport.<phase>`, and any other phase/material dictionaries |
| Interphase Models | `constant/` | `momentumTransfer`, `heatTransfer`, phase-pair drag/virtual-mass/lift/wall-lubrication/turbulent-dispersion dictionaries and custom interaction dictionaries |
| Time, Numerics and Solver Controls | `system/` | `controlDict`, `fvSchemes`, `fvSolution`, `decomposeParDict`, function-object includes, `fvModels`, `fvConstraints`, and custom numerical dictionaries |
| Written simulation data | time folders and `postProcessing/` | Fields written by the solver and function-object output; these are not input directories |

The browser enumerates files dynamically, so it does not assume that phases are named `water` or `air`. Search for paths such as `p_rgh`, `alpha.liquid`, `U.gas`, `e.gas`, `phaseProperties`, `momentumTransfer`, `heatTransfer`, or `fvSolution`. Double-click a text file or choose **Edit Selected File**. Files above 16 MiB are listed but are not loaded into the text editor.

## Typed VOF controls

The current `incompressibleVoF` form exposes the parameters written by the Workbench VOF template:

- Two phase names, densities, dynamic viscosities, gravity vector, and surface tension.
- `0/p_rgh` initial internal value (kinematic pressure, m²/s²).
- `0/alpha.<phase>` uniform or box/zonal initialization, box limits, and per-mesh-patch alpha condition type, `value`, and `inletValue`.
- Alpha transport: `nCorrectors`, `nSubCycles`, `MULESCorr`, `alphaApplyPrevCorr`, MULES `nIter`, `tol`, `globalBounds`, `extremaCoeff`, `boundaryExtremaCoeff`, `smoothingCoeff`, `maxAlphaCo`, and interface-compression `cAlpha`.
- Alpha linear solver, smoother where applicable, `tolerance`, and `relTol`.
- The shared Simulation Setup controls for time stepping, write controls, pressure/velocity solvers, PIMPLE correctors, and ddt/gradient/convection/laplacian/interpolation/snGrad schemes.

`p_rgh` patch types/values, complete `U` field boundaries, and any additional VOF dictionary entries can be edited in `0/p_rgh`, `0/U`, `system/fvSchemes`, and `system/fvSolution` through the native editor.

## Typed Eulerian controls

The current Foundation 14 `multiphaseEuler` form exposes:

- Per phase: phase name, density, dynamic viscosity, initial volume fraction, constant diameter, `residualAlpha`, `alphaMax`, equation of state, molecular weight, `Cp`, `Pr`, initial `e`, formation enthalpy `hf`, and phase-continuity blending thresholds.
- Interphase momentum: selected drag model, virtual-mass model and `Cvm`, segregated-drag `m`/`n`, and PIMPLE `dragCorrection`.
- Interphase heat transfer: enable/disable, selected heat-transfer model, `residualAlpha`, per-phase heat-blending thresholds, and surface-tension enable/value.
- Pressure and fields: common `p_rgh` reference/internal value in Pa; per-phase velocity and energy fields are available under `0/` for direct native editing.
- Alpha transport: `nAlphaSubCycles`, `nCorrectors`, `MULESCorr`, `MULESCorrRelax`, `vDotResidualAlpha`, MULES `nIter`, `tol`, `globalBounds`, `extremaCoeff`, `boundaryExtremaCoeff`, `smoothingCoeff`, and `clip`.
- Energy equation: linear solver, smoother where applicable, `tolerance`, `relTol`, and `nEnergyCorrectors`.
- PIMPLE switches: `momentumPredictor`, `faceMomentum`, and `dragCorrection`, plus shared PIMPLE corrector counts.
- Common Simulation Setup controls for time stepping, write controls, p_rgh/U solvers, and numerical schemes.

The Eulerian generator currently uses the model families implemented in this Workbench template: Schiller–Naumann drag, constant-coefficient virtual mass, optional Ranz–Marshall heat transfer, and optional constant phase-pair surface tension. Other pair models and their coefficients are editable in the actual native dictionaries, but a model name should only be selected if the installed Foundation 14 solver includes that model and all its required coefficients.

## Parameters not represented by dedicated widgets

The typed form is intentionally not an exhaustive replacement for all possible Foundation 14 OpenFOAM dictionary syntax. Use the native editor for:

- `p_rgh` patch-specific `type`, `value`, `refValue`, `refGradient`, `valueFraction`, and other condition-specific entries.
- Full `U.<phase>` and `e.<phase>` internal/boundary fields, and per-phase velocity boundary overrides.
- Custom turbulence, interfacial area, lift, wall-lubrication, turbulent-dispersion, virtual-mass, drag, heat/mass-transfer, surface-tension and phase-change model entries.
- Optional solver-specific `fvModels`, `fvConstraints`, relaxation factors, residual controls, additional `fvSolution` solver blocks, and custom `fvSchemes` terms.
- Any dictionary or include file added by the user or by another OpenFOAM utility.

This ensures parameters are editable without hardcoding every optional model into the form. It does **not** imply the Workbench generator implements every optional closure or that the installed solver has the corresponding library/model.

## Native editor safeguards and regeneration

- Native files are edited directly inside the active OpenFOAM case. The case remains under `case/`; solver outputs remain in the normal OpenFOAM time directories and `postProcessing/`. This feature does not move the whole case to `results/`.
- Existing dictionary content is backed up under `.cfdworkbench/backups` before saving. The editor prevents path traversal, checks balanced delimiters, and detects external file changes before replacing a file.
- The delimiter check is a structural guard, not a full OpenFOAM dictionary parser. Run the Workbench preflight and Foundation 14 case checks after editing.
- A later **Generate OpenFOAM Case** action regenerates Workbench-managed dictionaries from the saved project settings. The editor warns before saving to these files. Keep a backup of important native edits before regenerating.

## Supported generator scope

The VOF case generator is Foundation 14 `incompressibleVoF`, transient PIMPLE, two immiscible incompressible phases, and laminar momentum transport. The Eulerian generator is Foundation 14 `multiphaseEuler`, transient PIMPLE, 2–8 phases, and the currently implemented laminar phase models. `multiphaseEuler` is the compressible-phase Eulerian solver; it is not the incompressible VOF solver. RAS/LES multiphase setup and arbitrary third-party closures are not claimed by this release.
