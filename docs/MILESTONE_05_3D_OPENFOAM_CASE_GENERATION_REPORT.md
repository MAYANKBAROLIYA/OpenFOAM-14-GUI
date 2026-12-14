# CFD Workbench — Milestone 5 Implementation Report

**Milestone:** 5 — 3D OpenFOAM Foundation 14 case generation
**Application version:** `0.8.0` (retained baseline)
**Parent checkpoint:** `milestone-4-engineering-model-setup-2026-11-22`
**Implementation status:** portable implementation and regression verification complete; native Windows/WSL/OpenFOAM acceptance pending

## 1. Objective

Milestone 5 consumes the exact 3D Gmsh mesh and validated Milestone 4 engineering model and generates a reproducible OpenFOAM Foundation 14 case. It is a separate 3D path. The existing 2D `blockMesh` channel generator and its `frontAndBack` / `empty` boundary treatment remain intact.

The target workflow is:

1. Load/import a 3D Gmsh volume mesh and complete Milestone 4 engineering setup.
2. Generate a 3D Foundation 14 case from the saved engineering model.
3. Convert a staged copy of the Gmsh source mesh to the format accepted by Foundation 14 `gmshToFoam`.
4. Map named physical boundaries and cell zones into `constant/polyMesh`.
5. Apply configured OpenFOAM patch types and run `checkMesh`.
6. Only after mesh conversion/validation should the case proceed to solver execution (Milestone 6 integration/acceptance).

## 2. Architecture and source changes

### 2.1 Qt-independent case generation service

Added:

- `src/backends/openfoam/three_d_case_generator.h`
- `src/backends/openfoam/three_d_case_generator.cpp`

`ThreeDCaseGenerator` is independent of Qt and the Windows UI. It accepts a `mesh::MeshData` object, an exact `physics::EngineeringModelConfiguration`, a source MSH path, a destination, and time controls. It returns the generated case path, file list, computed kinematic viscosity, and turbulence initialization values.

The service validates the mesh and model before writing. It re-reads the source mesh, checks its topology/signature against the M4 model, checks all required volume-zone and boundary-patch assignments, validates model values and solver controls, and rejects unsupported mesh families or ambiguous physical-group membership. A case must not be generated from stale model data after the mesh has changed.

### 2.2 Generated case contents

The service writes a marked, self-describing Foundation 14 case including:

- `system/controlDict`
- `system/fvSchemes`
- `system/fvSolution`
- `constant/physicalProperties`
- `constant/momentumTransport`
- `0/U` and `0/p`
- RAS initial fields (`k`, `epsilon` or `omega`, and `nut`) when the selected turbulence model requires them
- `system/cfdw-model.properties`
- `system/cfdw-patch-types.tsv`
- `system/cfdw-cell-zones.tsv`
- `constant/geometry/source.msh` (the original ASCII MSH source is copied, not rewritten)
- `system/cfdw-convert-gmsh-to-foam.sh`
- `.cfdworkbench-generated`

The Workbench metadata records material density and dynamic viscosity, derived kinematic viscosity, selected model, time controls, reference values, mesh signature, zone assignments and patch roles. For Foundation 14's incompressible-fluid layout, `constant/physicalProperties` writes `viscosityModel constant` and kinematic viscosity `nu = mu/rho`; it does not add a `rho` dictionary entry. The Workbench metadata retains the original density `rho` and dynamic viscosity `mu`, so the engineering inputs remain reproducible. The RAS dictionary declares its selected model and Newtonian viscosity model. The generated `controlDict` selects `solver incompressibleFluid`; `foamRun` is the executable used to launch this modular solver, not a substitute value for the `solver` entry. These conventions follow Foundation 14 reference cases and documentation. See the official Foundation references listed in the verification report.

### 2.3 Supported physics and solver controls

The generated model is **single-fluid, incompressible, isothermal Newtonian flow**. Supported choices are:

- Laminar.
- RAS standard `kEpsilon`.
- RAS `kOmegaSST`.

The model includes configured velocity inlet, pressure outlet, no-slip wall, symmetry and open/zero-gradient patch roles, initial velocity, kinematic pressure, pressure-reference settings, and turbulence initialization for the selected RAS model. Steady setup uses `steadyState` with SIMPLE controls. Transient setup uses Euler time discretization and PIMPLE controls. The GUI exposes end time / steady iteration limit, transient `deltaT`, write interval, pressure correctors and non-orthogonal correctors.

This is not a multi-region, conjugate-heat-transfer, compressible, multiphase, reacting or species-transport case generator. A single fluid material is assigned to the validated fluid zones.

### 2.4 Transactional output

Case generation uses a staging directory and a Workbench ownership marker. It validates its generated files before committing the new directory. It refuses to overwrite an unmanaged non-empty directory. A pre-existing case is only eligible for replacement when it carries the expected Workbench marker. The original Gmsh project mesh is not edited.

### 2.5 Foundation 14 mesh conversion

Added a case-local conversion helper at `system/cfdw-convert-gmsh-to-foam.sh` and connected it to the existing OpenFOAM/WSL process panel.

**Important MSH compatibility correction:** Milestone 3 produces the Workbench's native Gmsh ASCII MSH 4.1 output. Foundation 14 `gmshToFoam` reads legacy line-oriented MSH 2.x node/element records. Therefore the helper first uses Gmsh to export a separate ASCII MSH 2.2 conversion file. It confirms the file version/binary flag and checks that physical boundary and volume names survived conversion before invoking `gmshToFoam`. The original MSH file in the project/case remains unchanged.

After conversion, the helper applies configured polyPatch types from the saved manifest, verifies that `cellZones` exists, and runs `checkMesh`. The old `constant/polyMesh` is moved to a backup before replacement; on command failure, the helper restores the previous mesh. The script checks for required tools and stale backup state before proceeding.

This flow is tested with a mocked command environment, including successful staging and rollback when `checkMesh` fails. It has **not** been executed against a real Gmsh/Foundation 14 installation in this portable environment.

### 2.6 GUI integration and 2D preservation

Added:

- `src/ui/three_d_case_generator_dialog.h/.cpp`
- MainWindow route for **Solution → Generate 3D OpenFOAM Case** (the existing solution action dispatches to the new 3D dialog when the active mesh is 3D and retains the previous 2D generator route for 2D meshes)
- OpenFOAM panel integration for the 3D conversion helper and conversion failure-state cleanup
- post-conversion checks against the saved M4 patch names/types and cell zones

The 3D dialog displays a read-only summary of the validated M4 model, case output path, steady/transient mode and solver time controls. It explicitly states that case generation does not itself run Gmsh, convert the mesh or solve the flow.

The existing 2D `OpenFoamCaseGenerator` and Phase 6 2D case templates are not replaced by this new service.

## 3. Validation and tests

### Portable CTest matrix (Milestone 5 final source state)

| Toolchain/configuration | Result |
|---|---:|
| GCC 14.2 Debug | **30/30 passed** |
| GCC 14.2 Release | **30/30 passed** |
| Clang 17 Debug | **30/30 passed** |
| GCC ASan + UBSan Debug | **30/30 passed** |

The direct `cfdworkbench_three_d_case_generator_tests` executable passed **56/56** contract checks under GCC Debug, GCC Release, Clang 17 Debug and GCC ASan + UBSan Debug. The tests cover supported/unsupported mesh topology, source-mesh signature and M4 model validation, generated Foundation dictionaries/fields, RAS/laminar branches, time controls, patch and zone manifests, transactional output, generated-case structural checks, explicit `zeroGradient` patch output, and conversion-helper behavior. The full CTest suite also runs the mocked conversion-script test and all earlier milestone regression tests. The full CTest suite includes the independent Python OCP CAD fixture validation, which passed **5/5** fixtures.

### What these tests prove

They prove that the portable generator compiles, the generated files match the tested Foundation 14 structural contract, the original MSH input is preserved, the MSH 2.2 conversion wrapper retains named physical groups under the mocked export, and failure rollback is exercised by the mock test. They do not prove that OpenFOAM itself can parse every generated dictionary or accept the mesh after a real conversion.

## 4. Explicit acceptance boundary

The portable validation host has no native Qt 6 SDK/Windows MSVC runtime, OpenCASCADE C++ SDK, WSL2, Gmsh executable or OpenFOAM Foundation 14 installation. Accordingly, this milestone does **not** claim:

- a native Windows/MSVC/Qt GUI compile or application launch;
- a C++ OCCT-enabled native CAD build;
- a real Gmsh MSH 4.1 → MSH 2.2 export;
- a real Foundation 14 `gmshToFoam` conversion;
- Foundation 14 `foamDictionary` parsing of all generated dictionaries;
- a real Foundation 14 `checkMesh` pass;
- a 3D CFD solution, analytical comparison, mesh/time-step study or benchmark.

Milestone 3's target-machine acceptance gate is also still open: real Gmsh duct meshing, project save/reopen, conversion and `checkMesh` must be verified on the user's Windows/WSL installation. M4's native Qt dialog and `.cfdw` save/reopen acceptance must also be tested there.

## 5. Known limitations

- The M5 conversion helper requires Gmsh, `gmshToFoam`, `foamDictionary`, and `checkMesh` to be available in the selected WSL OpenFOAM environment.
- Foundation 14 conversion compatibility is handled by exporting MSH 2.2 from a staged copy; this conversion path has only been tested with mocked tools here.
- Solver-ready mesh input is limited to supported **linear first-order** tetrahedron, hexahedron, prism and pyramid volume families with supported linear triangle/quad surface families and unambiguous single physical membership. Higher-order elements and overlapping physical tags are rejected for this generation/conversion path.
- One configured Newtonian fluid is supported across configured zones. Multi-material or multi-region interface physics is not implemented.
- Mesh quality is not proven by the generator. `checkMesh` remains mandatory; a successful parser result is not a CFD benchmark.
- Turbulence model field dictionaries are generated for the supported RAS choices, but the selected wall treatment and mesh resolution must be validated against actual Foundation 14 before using results for engineering decisions.
- M5 stops at a generated case and a `checkMesh`-gated mesh conversion workflow. It does not claim a completed simulation or new run/stop/restart capability beyond the existing Phase 7 process integration.

## 6. Next milestone

Milestone 6 should integrate and validate the generated 3D case with solver execution: preflight the case, run Foundation 14 `foamRun` via WSL2, stop/restart safely, capture logs, and verify a real steady laminar duct calculation before expanding to transient/RAS. Do not begin by adding more physics features. First complete the M3/M4/M5 target-machine acceptance sequence in `docs/MILESTONE_05_3D_CASE_GENERATION_GUIDE.md`.

## 7. Git checkpoint

- Application version: `0.8.0` (unchanged).
- Branch: `milestone-5-3d-openfoam-case-generation`.
- Exact commit: run `git rev-parse HEAD` in the extracted repository.
- Tag: `milestone-5-3d-openfoam-case-generation-2026-11-22`.
- Parent: `f2cfe9890ed1741a7ceeac1b790381f37bf82a05` (Milestone 4).
- The M4 commit/tag and all earlier Phase/Milestone history are retained.
