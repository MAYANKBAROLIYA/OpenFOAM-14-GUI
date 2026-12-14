# Milestone 12 — Incompressible Boundary Conditions

## Objective

Add separate geometric patch, velocity-field (`U`), and pressure-field (`p`)
boundary-condition configuration to the existing imported 3D engineering-model
workflow. Retain the M11 architecture, existing 2D cavity generator, MSH
conversion, Gmsh integration, and solver implementation.

## Implementation

- Extended `BoundaryConditionConfiguration` with `meshPatchType`,
  `velocityCondition`, and `pressureCondition`; legacy role fields remain for
  model-file migration and backward compatibility.
- Bumped engineering-model serialization to format 2 and kept format-1
  deserialization by deriving the former default mesh/U/p choices from the
  legacy role.
- Reworked the existing 3D engineering-model dialog to expose separate mesh
  patch, U, and p selectors and appropriate value/gradient inputs.
- Updated the Foundation 14 3D case writer to write `0/U` and `0/p`
  independently, with condition-specific dictionary entries.
- Added validation for legal combinations of field conditions and geometric
  polyPatch types, including symmetryPlane/symmetry and wedge/wedge matching.
- Updated RAS auxiliary-field boundary dictionaries for wall, slip,
  symmetryPlane, wedge, fixed-value, inletOutlet, and freestream patches.
- Kept the existing M5 conversion correction intact. Both `foamDictionary`
  patch-type readbacks in the generated helper still use `-value`, and the
  existing M5 conversion-script mock remains in the test suite.
- Added Milestone 12 structural-scope regression coverage and expanded the
  engineering model and generated-case contract tests.

## Conditions represented

### Velocity `U`

- `fixedValue`
- `noSlip`
- `movingWallVelocity`
- `slip`
- `fixedGradient`
- `zeroGradient`
- `inletOutlet`
- `pressureInletOutletVelocity`
- `freestream` (and `freestreamVelocity` alias supported by the writer)
- `symmetry`
- `wedge`
- `empty` remains part of the dedicated true-2D workflow; the imported 3D
  editor rejects it.

### Kinematic pressure `p`

- `fixedValue`
- `zeroGradient`
- `fixedFluxPressure`
- `totalPressure`
- `inletOutlet`
- `calculated`
- `symmetry`
- `wedge`
- `empty` remains part of the dedicated true-2D workflow; the imported 3D
  editor rejects it.

## Intentional solver-scope limitation

`prghPressure` and `prghTotalPressure` are not emitted into `0/p`.
They are `p_rgh` boundary conditions for buoyant solvers. The current 3D case
path uses Foundation 14 `incompressibleFluid` with kinematic pressure `p`,
not a `p_rgh` field. The editor identifies these as p_rgh-only and model
validation rejects them with a specific diagnostic. Enabling them correctly
requires a p_rgh/buoyant solver case path, including the corresponding field
and solver configuration; simply adding the names to the `p` writer would
produce an invalid case.

`movingWallVelocity` is implemented with its OpenFOAM semantics: it obtains
wall velocity from mesh motion. It is not the prescribed lid velocity on a
stationary mesh. For a classical stationary-grid lid-driven cavity, use
`fixedValue` on the top wall. `movingWallVelocity` remains appropriate for
moving-mesh cases.

## Files changed

- `CMakeLists.txt`
- `src/backends/openfoam/three_d_case_generator.cpp`
- `src/physics/engineering_model_setup.cpp`
- `src/physics/engineering_model_setup.h`
- `src/ui/engineering_model_setup_dialog.cpp`
- `src/ui/engineering_model_setup_dialog.h`
- `src/ui/physics_setup_dialog.cpp`
- `tests/engineering_model_setup_tests.cpp`
- `tests/three_d_case_generator_tests.cpp`
- `tests/milestone12_boundary_condition_scope_test.py` (new)
- `README_INSTALL_M12_BOUNDARY_CONDITIONS.txt` (new)

## Validation

Portable build:

- `cmake --build --preset linux-core-validation --parallel 4` — passed.

Targeted CTest:

- `milestone12_boundary_condition_scope` — passed.
- `three_d_case_generator_contract` — passed.
- `engineering_model_setup_contract` — passed.

Full CTest:

- 40/40 tests passed, including the Milestone 5 conversion-script mock and
  the Milestone 10 runner mock integration.

## Not verified in this environment

- Native Windows Qt/VTK/OCCT GUI compilation and interactive GUI inspection.
- Real OpenFOAM Foundation 14 `checkMesh` and `foamRun` execution for cases
  generated with each boundary-condition combination.
- p_rgh/buoyant solver support, which is outside this incompressibleFluid
  case-generation milestone.
