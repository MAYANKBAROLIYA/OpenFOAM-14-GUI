# Milestone 13 — Fluent-style Solution Workflow and Foundation 14 Schemes

## Objective

Extend the existing CFD Workbench application without replacing its CAD,
meshing, OpenFOAM conversion, solver algorithms, themes or post-processing
architecture. The scope combines the approved workflow separation, transient
PIMPLE correction, term-specific Foundation 14 incompressible FV-scheme
profiles, Reference Values, and separate monitor tasks.

## Main implementation changes

### 1. Transient PIMPLE solver dictionary

`src/backends/openfoam/three_d_case_generator.cpp` now adds transient-only
final solver entries. Laminar transient cases receive `UFinal` inheriting `$U`
with `relTol 0`; RAS cases receive final entries for the velocity and the
transported turbulence variables. The steady SIMPLE path is not given these
transient-only entries.

The generation tests check SIMPLE and PIMPLE output separately. The fix is in
the source generator, not a manual patch to an already generated case.

### 2. Solver failure diagnostics and staged case preservation

`src/backends/openfoam/wsl_utils.cpp` records hashes of the exact staged
`fvSolution`, `fvSchemes` and `controlDict`. On non-zero solver exit, it retains
those dictionaries and a failure record under the original case's
`.cfdworkbench/failed-runs/<timestamp>/` directory.

`OpenFoamPanel` exposes the solver completion state and exit code. MainWindow
refreshes result data only after a successful completion and reports a failed
run as failed rather than presenting the partial-output copy as success.

### 3. Simulation tree task separation

The Simulation Tree now exposes individual tasks for:

- Mesh: Global Settings, Gmsh Meshing, blockMesh, snappyHexMesh,
  surfaceFeatureExtract, Mesh Statistics, Boundary Patches and Check Mesh.
  Global Mesh Settings opens the mesh-settings editor; Gmsh Meshing launches
  the Gmsh generation workflow as a separate action.
- Physics: Models, Materials, Cell Zones, Boundary Conditions and Reference
  Values.
- Solution: Generate OpenFOAM Case, Numerical Schemes, Solution Controls, Initialization,
  Report Definitions, Residuals, Force Coefficients, Mass Balance, Flow Rates
  and Run Calculation.
- Results remains responsible for viewing and post-processing results.

MainWindow routes these task keys to their own action/editor rather than
sending different tasks through a single configuration command. Numerical
Schemes first verifies that a real case `system/fvSchemes` exists (or asks the
user to select a case); it no longer falls through to the 3D engineering-model
setup when no case has been generated.

### 4. Independent task editors

The Physics Setup dialog uses distinct pages for Models & Materials, Numerical
Schemes, Boundary Conditions and Initialization.

The new `SolutionControlsDialog` edits the selected case's active SIMPLE or
PIMPLE block, takes a timestamped backup of `system/fvSolution`, and saves
atomically. It exposes corrector counts, the PIMPLE momentum-predictor switch
and pressure-reference settings. It does not overwrite numerical schemes or
unrelated matrix-solver/relaxation entries. The page warns when the time scheme
is inconsistent with the active algorithm. Advanced `fvSolution` linear-solver,
preconditioner, tolerance and under-relaxation editing remains a follow-up item.

The post-processing setup now has distinct pages for probes/sampling, reports
& flow rates, and force coefficients/reference values. The Simulation Tree
routes Reference Values and Flow Rates to their respective pages.

### 5. Foundation 14 incompressible scheme catalogue

The scheme guide is included at
`docs/FOUNDATION14_INCOMPRESSIBLE_SCHEME_GUIDE.md`.

The editor is organized by equation term, not a universal list:

- `ddtSchemes`: steadyState, Euler, backward, CrankNicolson and localEuler
  (with localEuler identified as pseudo-time, not physical transient time).
- `gradSchemes`: Gauss linear, cell-limited Gauss linear, leastSquares and
  Gauss cubic.
- Vector momentum `div(phi,U)`: upwind, linear, linearUpwind, linearUpwindV,
  LUST, limitedLinearV and bounded forms as applicable.
- Scalar convection for RAS fields: upwind, limitedLinear, vanLeer, vanAlbada
  and selected limited linear-upwind forms.
- `laplacianSchemes`: Gauss linear with corrected, limited-corrected,
  orthogonal or uncorrected surface-normal gradient treatments.
- `snGradSchemes`: corrected, limited corrected, orthogonal and uncorrected.
- `interpolationSchemes`: linear and cubic, with local runtime discovery.
- `wallDist`: meshWave, Poisson and advectionDiffusion.

Three editable starting profiles are included: Robust (bounded first order),
Balanced (bounded second-order vector momentum) and High resolution (LUST /
TVD-oriented). These are starting points, not guarantees of convergence.

The installed Foundation 14 environment remains authoritative for local
runtime selection. The application includes an action to inspect the local
`foamToC -solver incompressibleFluid -all` output. The Foundation 14 User Guide
and installed tutorial dictionaries should be used when adding further
term-specific choices.

### 6. Reference values and coefficient monitoring

The Reference Values task routes to force-coefficient reference inputs:
reference density, velocity, area, length, force directions and moment centre.
The Monitor tree separates Residuals, Force Coefficients, Mass Balance and
Flow Rates. The existing force/post-processing pipeline is reused rather than
introducing a second monitor engine.

## Regression coverage

- `milestone13_fluent_workflow_structure_test.py` checks tree routing,
  independent editors, reference-value/report tabs, scheme profiles, separate
  vector/scalar convection, PIMPLE control editing, UFinal generation and
  staged failure-dictionary retention.
- `three_d_case_generator_tests` checks transient UFinal and RAS final solver
  entries while retaining the steady SIMPLE path.
- `milestone11_end_to_end_structure_test.py` was aligned to the verified
  Foundation 14 scheme choices; it no longer requires a stale QUICK selector.
- Existing M5 conversion mock and M12 boundary-condition regressions remain.

## Test results in this environment

- Portable core build: `cmake --build --preset linux-core-validation --parallel 4`
  completed; the final invocation reported no work to do.
- CTest excluding the intermittent M10 runner mock: **40/40 passed**.
- M10 runner mock run separately: **1/1 passed** (18.08 s).
- WSL solver wrapper syntax check: passed.
- M10 source preflight: passed for the included Poiseuille, Re=100 cavity and
  3D duct benchmark input cases.
- M10 benchmark harness test: passed as part of the 40-test batch.

The first rerun found a stale M11 structural test assertion for `Gauss QUICK`.
That assertion was replaced with `Gauss LUST grad(U)`, which is part of the
Foundation 14 incompressible momentum scheme options being exposed. The
40-test regression batch then passed.

## Explicit validation limitations

This environment did not contain the Windows MSVC/Qt/VTK/OCCT desktop build
stack, WSL2 or an OpenFOAM Foundation 14 runtime. Thus:

- The Windows Qt GUI was not compiled or launched here.
- The transient `foamRun` case was not executed here.
- The Re=100 cavity was not numerically solved here and no Ghia error metric is
  claimed.
- ForceCoeffs, Cd/Cl/Cm histories, and live monitor updates were not verified
  against a real Foundation 14 run.
- Actual runtime availability of individual optional scheme classes must be
  checked on the target Ubuntu installation using `foamToC` and the local
  tutorial dictionaries.

The work is source-implemented and portable-regression-tested, but final
machine-specific GUI and OpenFOAM runtime acceptance remains required.

## Changed source files

- `CMakeLists.txt`
- `src/app/main_window.cpp`, `src/app/main_window.h`
- `src/backends/openfoam/physics_configuration.cpp`,
  `src/backends/openfoam/physics_configuration.h`
- `src/backends/openfoam/three_d_case_generator.cpp`,
  `src/backends/openfoam/three_d_case_generator.h`
- `src/backends/openfoam/wsl_utils.cpp`
- `src/ui/engineering_model_setup_dialog.cpp`,
  `src/ui/engineering_model_setup_dialog.h`
- `src/ui/openfoam_panel.cpp`, `src/ui/openfoam_panel.h`
- `src/ui/physics_setup_dialog.cpp`, `src/ui/physics_setup_dialog.h`
- `src/ui/post_processing_widgets.cpp`, `src/ui/post_processing_widgets.h`
- `src/ui/simulation_tree_widget.cpp`
- `src/ui/three_d_case_generator_dialog.cpp`,
  `src/ui/three_d_case_generator_dialog.h`
- `src/ui/solution_controls_dialog.cpp`, `src/ui/solution_controls_dialog.h`
- `tests/milestone11_end_to_end_structure_test.py`
- `tests/milestone13_fluent_workflow_structure_test.py`
- `tests/physics_configuration_tests.cpp`
- `tests/three_d_case_generator_tests.cpp`
- `scripts/test-wsl-solver-wrapper-syntax.py`
- `docs/FOUNDATION14_INCOMPRESSIBLE_SCHEME_GUIDE.md`

## Next target-machine validation

1. Build Windows Release with the existing MSVC 2022 / Qt 6.12 / VTK 9.4
   environment, then open the application.
2. Check each Simulation Tree entry opens its own task editor.
3. Run one known steady SIMPLE case.
4. Generate and run one transient PIMPLE case; inspect the staged dictionaries
   retained for that run and ensure `UFinal` is present.
5. Run the 2D Re=100 cavity, sample centreline U and V and run
   `scripts/compare_ghia_cavity.py` against the supplied Ghia reference CSVs.
6. Verify Force Coefficients produces Cd, Cl and Cm time histories from real
   Foundation 14 output.
7. Run a 3D incompressible regression and verify M5 Gmsh conversion remains
   unaffected.
