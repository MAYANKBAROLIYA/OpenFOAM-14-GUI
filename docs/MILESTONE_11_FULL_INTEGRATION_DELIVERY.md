# Milestone 11 — Gmsh, OpenFOAM incompressible workflow and 2D/3D integration

## Objective

Extend the existing CFD Workbench M10 application without replacing its CAD,
mesh IO, WSL process runner, OpenFOAM case-generation, solver-monitoring or
post-processing architecture. The original uploaded source snapshot remains
unchanged; this implementation was made in a separate working copy and is
delivered as a project-relative overlay.

## Requirement-by-requirement implementation matrix

| User requirement | Implementation in this patch | Verification / boundary |
|---|---|---|
| 1. Launch actual WSL Gmsh with imported CAD; physical groups; save and auto-import | The primary Generate Gmsh Mesh action starts `/usr/bin/gmsh` through the existing WSL launch/path helpers and `/opt/openfoam14/etc/bashrc`. A generated `.geo` startup file loads the imported STEP/IGES/BREP/STL/`.geo`. The app watches a deterministic session `.msh`, waits for stable size/time, parses it, validates domain and boundary physical groups and rejects unassigned elements, then loads the mesh into the existing app. The batch mesher remains as a separate action. | Source integration test covers launch target, watcher, post-exit drain, import and retained groups. Actual Windows/WSLg/Gmsh execution is not available here. User must save to the exact path shown in the Gmsh instruction dialog. |
| 2. Other OpenFOAM mesh workflows | Mesh menu exposes blockMesh, surfaceFeatureExtract, snappyHexMesh, extrudeMesh, topoSet, createPatch, transformPoints, renumberMesh and checkMesh through the existing WSL utility runner. Preflight checks standard dictionaries, case files, base mesh and triSurface prerequisites where applicable. | Source check verifies registration; actual utilities and dictionaries are not run in this environment. This is utility integration, not a new visual dictionary authoring wizard. |
| 3. Incompressible boundary conditions | Patch editor now sets U and p independently per physical/OpenFOAM patch, supports vector/scalar values and extra condition entries. Common Foundation 14 velocity and pressure patch-field types are included; custom values can be typed. `foamToC -solver incompressibleFluid -vectorBCs/-scalarBCs` actions query the actual installed Foundation 14 selection tables. Legacy role mapping remains for compatibility. Mesh constraints such as empty/symmetry/wedge/cyclic are treated separately. | Physics writer/validator unit tests pass. Exact availability depends on the user's loaded solver libraries; use foamToC output. A chosen class still must be compatible with the selected field/patch and have required entries. |
| 4. MSH 4.1 → 2.2 conversion and prior patch-type bug | Retains the existing ASCII MSH 4.1 → MSH 2.2 staging route and rollback. Uses nested `foamDictionary` entries `entry0/<patch>/type` and `entry0/<patch>/physicalType`; reads back and checks the resulting values before committing the converted polyMesh. The previous malformed key construction that yielded `typewall`/`physicalTypewall` is not used. | MSH parser and conversion mock pass. The actual Foundation 14 gmshToFoam/foamDictionary run is not available here. The converter's current linear-element constraints remain; high-order solution schemes do not imply high-order Gmsh cell conversion. |
| 5. Higher-order time and FV schemes | 3D case generator and physics editor expose `ddt`, gradient, div(phi,U), Laplacian, interpolation and snGrad choices. Time options include Euler, backward and CrankNicolson plus steadyState/localEuler; spatial options include linear/upwind, linearUpwind, LUST, limitedLinear/vector-limited, leastSquares/cell-limited/cubic, and corrected/limited/orthogonal treatments. Inputs are editable for additional Foundation expressions. Time-scheme checks prevent inconsistent SIMPLE/PIMPLE control combinations. | Case-generator and physics tests pass. Not every third-party or locally compiled runtime scheme is a fixed dropdown item; advanced Foundation expressions can be entered, and the user's installed runtime must validate them. |
| 6. 2D and 3D simulation | Keeps imported 3D MSH case generation and adds a true 2D cavity case built as a one-cell extrusion with frontAndBack empty. The cavity supports steady SIMPLE and transient PIMPLE with Euler/backward/CrankNicolson. Existing solver-run and post-processing flow is reused. | Cavity generator, mesh-contract and case validation tests pass. General arbitrary planar Gmsh surface-to-2D OpenFOAM polyMesh conversion is not generalized yet; see limitations below. Actual solver run is not performed. |
| 7. Preserve working features | Changes are targeted to existing code paths. Existing batch Gmsh, CAD storage/selection, legacy channel case, 3D generator/converter, WSL process runner, solver execution and post-processing are retained. New cavity code is separate. ZIP contains only changed/new project-relative files. | Regression tests for M0–M10 plus new M11 source checks pass in the split verification described below. Native Windows GUI regression is not run. |
| 8. Clear axis labels | CAD triad displays red X, green Y, blue Z axes with explicit X/Y/Z labels. | Source structural check passes; visual confirmation requires native GUI. |
| 9. Preserve dark/light theme | No theme palette, theme stylesheet or theme-selection logic was intentionally changed. New widgets/actions use existing Qt styles and roles. | Source diff confirms no theme asset changes. Actual visual confirmation requires native GUI. |
| ANSYS-inspired workflow without redesign | Adds controls to the existing Geometry/Mesh/Physics/Solution/Results menus, existing docks, patch grid, properties and model tree. No separate app or full frontend redesign. | Source wiring tests pass; native layout interaction requires Windows GUI run. |

## Specific implementation notes

### Interactive Gmsh session

- Primary action: `MainWindow::generateGmshMesh()`.
- Old batch action retained: `MainWindow::generateGmshMeshBatch()`.
- The startup `.geo` file loads the imported CAD and sets MSH 4.1 ASCII output.
- Physical groups are intentionally created by the user in Gmsh, not guessed by the Workbench.
- Save path is deterministic per session: `mesh/GmshInteractive/session_<timestamp>/cfdworkbench_interactive.msh`.
- A 750 ms timer requires three stable file polls before parsing. The watcher remains active while Gmsh is open and now has a six-second drain period after process exit, preventing an immediate close-after-save race.
- Validation requires at least one top-dimensional domain group and one boundary group; domain and boundary elements must all have physical tags. Rejected files do not replace the current mesh.
- Imported mesh and parsed physical groups are loaded through the existing `loadMeshResult` path.

### Boundary conditions and numerical schemes

- `PatchBoundaryConfiguration` now stores independent velocity and pressure condition names and values, while retaining legacy `BoundaryRole` for old presets.
- Extra field dictionary entries allow conditions with specialized or nested parameters.
- `foamToC` catalogue actions are solver-scoped to `incompressibleFluid` and field-scoped to vector U / scalar p. A further `foamToC -solver incompressibleFluid -all` action exposes the compiled runtime selection tables for inspecting available numerical-scheme classes as well as other runtime types.
- Physics setup remains case-aware: once a 3D generated case and polyMesh exist, the detailed U/p patch editor is reachable rather than always returning to the pre-case engineering-model dialog.
- Time scheme validation checks the ddt scheme against existing SIMPLE/PIMPLE controls. Users must change the simulation mode and solver controls together rather than only swapping ddtSchemes.

### Mesh utility actions

- `runMeshUtility` validates case `system/controlDict`, required dictionaries, and selected prerequisites.
- Commands are allowlisted in `OpenFoamPanel::runCaseUtility` and run with the detected WSL/OpenFOAM environment.
- snappyHexMesh requires a base mesh and triangulated surface files; the app does not automatically create a snappyHexMeshDict for arbitrary CAD.

### MSH conversion correction

- Converter staging/rollback remains in the 3D case generator.
- `foamDictionary` patch assignments now use nested dictionary entry paths and read back the assigned values. This prevents the old malformed patch-field names.
- The physical group model preserves names, tags, dimensions, entity IDs and element memberships at import time. Ambiguous multi-physical-group memberships are rejected in the conversion path rather than silently merged because gmshToFoam's mapping does not preserve arbitrary multi-tags.

## Changed and new files

- `CMakeLists.txt`
- `cmake/ProjectSettings.cmake`
- `src/app/main_window.cpp`
- `src/app/main_window.h`
- `src/backends/openfoam/lid_driven_cavity_case_generator.cpp` (new)
- `src/backends/openfoam/lid_driven_cavity_case_generator.h` (new)
- `src/backends/openfoam/physics_configuration.cpp`
- `src/backends/openfoam/physics_configuration.h`
- `src/backends/openfoam/solver_execution.cpp`
- `src/backends/openfoam/solver_execution.h`
- `src/backends/openfoam/three_d_case_generator.cpp`
- `src/backends/openfoam/three_d_case_generator.h`
- `src/mesh/mesh_io.cpp`
- `src/mesh/mesh_io.h`
- `src/ui/lid_driven_cavity_dialog.cpp` (new)
- `src/ui/lid_driven_cavity_dialog.h` (new)
- `src/ui/openfoam_panel.cpp`
- `src/ui/openfoam_panel.h`
- `src/ui/physics_setup_dialog.cpp`
- `src/ui/physics_setup_dialog.h`
- `src/ui/three_d_case_generator_dialog.cpp`
- `src/ui/three_d_case_generator_dialog.h`
- `src/ui/viewport_placeholder.cpp`
- `tests/lid_driven_cavity_case_generator_tests.cpp` (new)
- `tests/mesh_io_tests.cpp`
- `tests/milestone11_end_to_end_structure_test.py` (new)
- `tests/physics_configuration_tests.cpp`
- `tests/solver_execution_tests.cpp`
- `tests/three_d_case_generator_tests.cpp`
- `README_INSTALL.txt`

No build directory or executable is included.

## Verification performed

- Linux portable-core CMake/Ninja configure/build completed successfully. Final incremental build reported `ninja: no work to do`.
- `ctest -E '^milestone10_runner_mock_integration$'`: 38/38 passed (27.09 s in the final successful run).
- M10 runner mock: observed passing in separate isolated runs (about 15–16 s),
  but later attempts intermittently timed out while exercising its Bash/tee
  subprocess pipeline. It is classified as intermittent and is not counted
  among the 38 reproducible tests above.
- `python3 tests/milestone11_end_to_end_structure_test.py`: 36 structural checks, 0 failures after the Gmsh watcher and runtime-scheme catalogue updates.
- The combined all-39 CTest invocation timed out at the final mock integration test. The mock has passed in isolated runs, but later attempts also timed out, so it is not reported as reliably passing.

## Not verified in this environment

This execution container does not contain the user's Windows MSVC/Qt/VTK/OCCT toolchain, WSL2 Ubuntu installation, Gmsh GUI or OpenFOAM Foundation 14 runtime. Therefore the following remain target-machine acceptance tests:

1. Native Windows Release `CFDWorkbench` compile and launch.
2. Gmsh WSLg graphical window opening from the Windows app with STEP geometry already loaded.
3. User creates physical groups, saves to the shown session path, and sees immediate automatic import without manual import.
4. Check physical group patch names/types after the real Foundation 14 MSH 4.1 → 2.2 → gmshToFoam conversion.
5. Run each installed OpenFOAM mesh utility against a prepared case and verify output.
6. Execute the actual 2D cavity with OpenFOAM `blockMesh`, `checkMesh`, `foamRun`, sample centerlines and compare to Ghia Re=100.
7. Run a real 3D incompressible test and verify all configured U/p patch field combinations.
8. Visually check both dark and light theme and XYZ triad rendering.

## Known scope limitation: arbitrary planar Gmsh meshes

The MSH parser supports 2D physical curves/surfaces, and the cavity case generator creates a valid 2D one-cell OpenFOAM topology. However, the current general Gmsh→OpenFOAM converter is the 3D `gmshToFoam` route, and the 3D case generator deliberately rejects planar-only Gmsh meshes. A general-purpose arbitrary 2D Gmsh surface extrusion/conversion wizard with automatic front/back empty patch synthesis is not implemented in this patch. The validated 2D end-to-end template is the lid-driven cavity using blockMesh. This must not be described as arbitrary Gmsh 2D conversion.

## OpenFOAM scheme selection scope

Foundation 14 `fvSchemes` covers separate ddt, grad, div, laplacian, interpolation and snGrad categories. The Workbench exposes the incompressible velocity convection entry `div(phi,U)` and standard defaults for the other categories; it does not yet expose arbitrary per-term entries for every possible turbulence/species equation in a dedicated full dictionary editor. Extra custom expression syntax is accepted in editable scheme fields, but users running RAS or specialized models must verify all equation-specific div entries. The local OpenFOAM installation remains the final authority for compiled scheme availability.
