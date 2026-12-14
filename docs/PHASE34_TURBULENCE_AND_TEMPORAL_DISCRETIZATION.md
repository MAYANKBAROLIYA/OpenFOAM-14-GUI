# CFD Workbench — Phase 3 and Phase 4 handoff

This implementation extends the Phase 2 baseline with ship-CFD turbulence presets, an explicit near-wall treatment selector, and complete project/case handling for the Foundation 14 temporal-scheme dictionaries. It does not replace the existing solver, CAD/mesh pipeline, ParaView integration, or live-results implementation.

## Phase 3 — Turbulence configuration

### Supported model families already present in the baseline

The implementation retains the baseline's model registry and Foundation 14 case writers. For the single-fluid incompressible/VOF paths this includes laminar; kEpsilon, RNGkEpsilon, realizableKE; kOmega, kOmega2006, kOmegaSST and kOmegaSSTSAS; SpalartAllmaras; and the existing LES selections (Smagorinsky, WALE, kEqn and dynamicKEqn where applicable). The `multiphaseEuler` path keeps its own phase-compressible model list, including LaheyKEpsilon, kOmegaSSTSato, continuousGasKEpsilon, mixtureKEpsilon, SmagorinskyZhang, NicenoKEqn and continuousGasKEqn. These are intentionally not treated as interchangeable with incompressible-fluid model names.

### Ship-resistance presets

The Engineering Model editor now offers:

- **Ship resistance — k-ω SST + standard wall functions** (recommended initial RANS setup).
- **Ship resistance — k-ω SST + continuous Spalding wall function**.
- **Ship resistance comparison — k-ε + standard wall functions**.
- **Ship resistance comparison — k-ε + continuous Spalding wall function**.
- **Custom / keep current model**.

The Physics Setup editor also provides k-ω SST and k-ε second-order scheme profiles. These are starting points, not universal optima. k-ω SST is a practical first model for hull resistance and separated stern flow; k-ε is retained as a comparison model. Final selection remains case-dependent and should be assessed using mesh/time refinement and benchmark comparison.

### Wall treatment and initial fields

The wall-treatment selector is applicable to two-equation RANS models. The default remains the existing Foundation 14 standard wall-function path (`kqRWallFunction`, `epsilonWallFunction` or `omegaWallFunction`, together with `nutkWallFunction`). The optional continuous Spalding treatment writes `nutUSpaldingWallFunction` for `nut`; the k/epsilon/omega wall fields keep their model-specific wall functions. It is not presented as a wall-resolved low-Re treatment. The option is disabled for `multiphaseEuler` until phase-specific Spalding configuration is explicitly implemented.

For RANS/LES models requiring turbulence initialization, the existing intensity/length-scale inputs are retained. The case generator derives `k`, `epsilon`, `omega` (or `nuTilda` for Spalart–Allmaras) from the configured inlet velocity magnitude, intensity and length scale and writes the model-required initial fields. Model coefficients remain at their Foundation 14 model defaults unless the user edits the native OpenFOAM dictionaries; the preset does not invent a universal coefficient set.

### Mesh guidance for ship hulls

The ITTC ship-CFD guidance distinguishes wall-function and wall-resolved meshes. As a practical starting point, standard wall-function meshes commonly target first-cell `30 < y+ < 100`; wall-resolved SST meshes target `y+` around 1 and require substantially more near-wall resolution. A continuous Spalding wall function is still a wall function, not a substitute for a resolved boundary layer. Inspect the achieved `y+`, boundary-layer cell count, growth, non-orthogonality and skewness after meshing; do not infer mesh suitability from the preset name.

## Phase 4 — Temporal discretization

### First derivative: `ddtSchemes`

The existing selector and per-case `fvSchemes` support are preserved. The exposed defaults/options are:

| Entry | Intended role |
|---|---|
| `steadyState` | Steady solution; no physical time derivative. |
| `Euler` | First-order implicit physical transient integration. |
| `backward` | Second-order implicit time integration. |
| `CrankNicolson 0.5`, `0.9`, `1` | Crank–Nicolson off-centering choices. |
| `localEuler` | Local pseudo-time stepping for steady convergence; not a physical time-accurate transient method. |

The selected value continues to be editable independently of the ship-RANS spatial-scheme profile. For physical transient ship simulations, use a time-accurate scheme and demonstrate time-step independence; for steady SIMPLE workflows use `steadyState`.

### Second derivative: `d2dt2Schemes`

OpenFOAM Foundation 14 documents `Euler` as the available `d2dt2Schemes` scheme. The UI therefore exposes the supported value rather than offering unsupported schemes that would produce an invalid case. `d2dt2Schemes { default Euler; }` is now written and validated for generated base channel, cavity, 3D, VOF and Eulerian cases. Existing case edits can insert/update the block without requiring it to exist beforehand.

`d2dt2Scheme` is persisted in project simulation setup schema 8. Older project schemas 1–7 migrate to `Euler`. Engineering-model serialization is format 3; older format 1/2 records continue to load with standard wall functions.

## Ship-RANS spatial-scheme profiles

The Physics Setup dialog includes:

- **Ship RANS — k-ω SST (balanced second order)**.
- **Ship RANS comparison — k-ε (balanced second order)**.

These presets populate field-specific gradient, momentum convection, scalar turbulence convection, laplacian, interpolation and surface-normal-gradient entries. The controls remain individually editable. The profile is a reasonable numerical starting point, not a guarantee of stability: inspect mesh quality and Courant number, check residuals and conservation, and validate force coefficients against suitable benchmark data.

## Changed integration points

- Project Simulation Setup save/load and schema migration.
- Engineering-model serialization and backward-compatible migration.
- Engineering Model and Physics Setup UI controls.
- OpenFOAM Physics Configuration update path.
- Base, cavity, single-phase 3D, VOF and Eulerian `fvSchemes` generation and structural validation.
- Turbulence field boundary-condition generation for optional continuous Spalding `nut`.
- Unit/contract tests for model settings, migration, case generation and `d2dt2Schemes`.

## Validation and remaining acceptance tests

The portable GCC 14.2 Release core build and CTest suite pass in this environment. This validates source-level integration, generation contracts and mocked workflows. The build used GUI disabled and VTK disabled; the Windows Qt/VTK frontend has not been compiled here. No claim is made that a real Foundation 14 run has been executed or that a ship case has converged.

Before accepting this on the Windows workstation:

1. Build the full GUI with the project's Qt 6, VTK and MSVC toolchain.
2. Generate one 3D single-phase hull case for each SST wall treatment, plus a k-ε comparison case.
3. Run Foundation 14 dictionary parsing and `checkMesh`; verify selected model names and wall-function availability in the installed distribution.
4. Run the same mesh with standard wall functions and a properly wall-resolved alternative as appropriate; inspect achieved `y+` and force convergence.
5. For transient runs, compare at least two time steps and verify `ddtSchemes` in the generated case. Verify `d2dt2Schemes/default Euler` using the installed Foundation 14 utilities.
6. Repeat the Phase 2 live-results acceptance test on the large hull case. Confirm the GUI remains responsive, first-result discovery works, pause/resume does not stop the solver, and camera orientation is retained.

## References

- ITTC, *Practical Guidelines for Ship CFD Applications* (2024): https://www.ittc.info/media/11958/75-03-02-03.pdf
- ITTC, *Practical Guidelines for Ship Resistance CFD* (2024): https://www.ittc.info/media/11960/75-03-02-04.pdf
- OpenFOAM Foundation v14 User Guide, *Numerical schemes*: https://doc.cfd.direct/openfoam/user-guide-v14/fvschemes
- OpenFOAM Foundation v14 User Guide, *Turbulence models*: https://doc.cfd.direct/openfoam/user-guide-v14/turbulence
