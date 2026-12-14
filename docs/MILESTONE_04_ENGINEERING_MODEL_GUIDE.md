# Milestone 4 — 3D Engineering Model Setup Guide

## Purpose and scope

Milestone 4 adds a mesh-bound engineering-model editor for the first 3D incompressible, single-fluid workflow. It configures and persists engineering intent in the CFD Workbench project. It does **not** generate OpenFOAM dictionaries or run a CFD simulation; translation to Foundation 14 case files is Milestone 5.

The new path is separate from the earlier Phase 6 case-based physics editor. A 3D imported Gmsh mesh uses the new editor; the legacy case-based editor remains available for the existing 2D workflow.

## Preconditions

- Open or create a `.cfdw` project.
- Import a 3D Gmsh MSH 2.2 or 4.x ASCII mesh. The first production target is the MSH 4.1 rectangular duct from `examples/meshing/rectangular_duct.geo`.
- The mesh must contain named physical volume groups and named physical surface patches.
- Every volume cell must belong to exactly one physical volume group.
- Every external face must map to exactly one named physical boundary patch.
- The mesh must pass the Workbench's local topology screening. Run Foundation 14 `gmshToFoam` and `checkMesh` on the target system before treating the mesh as solver-ready.

An OpenFOAM `constant/polyMesh` imported after conversion is not accepted by this editor because it does not preserve the original Gmsh physical volume-group mapping in the current Workbench mesh model. Configure the model against the original Gmsh MSH asset.

## GUI workflow

1. Load a valid 3D Gmsh mesh into the active project.
2. Open **Physics → Physics Models & Boundary Conditions**.
3. The **3D Engineering Model Setup** dialog lists the discovered physical volume regions and exact physical boundary-patch names.
4. Enter a fluid material name, density and dynamic viscosity. Kinematic viscosity is derived as `nu = mu/rho`.
5. Select Laminar, RAS standard k-epsilon or RAS k-omega SST.
6. Assign every physical volume region to the supported Fluid domain.
7. Assign a condition to every boundary patch. The editor suggests conditions based on names containing `inlet`, `outlet`, `wall` or `symmetry`; these are suggestions, not final assignments.
8. Set initial velocity, initial kinematic pressure, pressure reference cell/value and (for RAS) turbulence intensity and length scale.
9. Choose **Save Engineering Model**. The Workbench validates the complete configuration against the currently loaded mesh before saving it in `project.cfdw` and its autosave snapshot.
10. Save, close and reopen the project. The Workbench restores the mesh, reads the saved model and verifies the saved mesh signature and patch/zone assignments.

## Supported fields and boundary conditions

| Setting | Supported values / units |
|---|---|
| Fluid material | One Newtonian fluid; OpenFOAM-compatible material word |
| Density | Finite, positive `rho` in kg/m^3 |
| Dynamic viscosity | Finite, positive `mu` in Pa s |
| Derived kinematic viscosity | `nu = mu/rho` in m^2/s |
| Flow model | Laminar, standard k-epsilon RAS, k-omega SST RAS |
| Volume region | Every named region assigned to the one Fluid domain and selected material |
| Velocity inlet | Independent `(Ux, Uy, Uz)` in m/s for each patch; magnitude must be non-zero |
| Pressure outlet | Independent kinematic pressure in m^2/s^2 for each patch |
| Wall | No-slip wall |
| Other supported patches | Symmetry; open / zero-gradient |
| Initial values | Initial velocity in m/s and initial kinematic pressure in m^2/s^2 |
| Pressure reference | Zero-based cell index and kinematic pressure value |
| RAS initialization inputs | Turbulence intensity as a fraction `(0,1)` and length scale in metres |

At least one velocity inlet and one pressure outlet are required for this first single-fluid case contract. Every discovered zone and patch must be assigned once. Boundary values are stored per patch, not shared globally.

## Project persistence and mesh binding

The serialized engineering model is stored in the optional `engineering_model` key in the existing `.cfdw` version-1 text file. The value is escaped by the existing project-store serializer. No project format version bump is needed; older version-1 files without the key continue to open.

The serialized object includes a versioned model record, a deterministic mesh signature, material and physical properties, turbulence selection and inputs, initial/reference conditions, cell-zone assignments and every per-patch condition/value. The mesh signature covers mesh format/dimension, point coordinates, element connectivity, physical tags/names and reconstructed boundary-patch identity/counts; it does not depend on the absolute source path. This lets project-relative asset relocation preserve the binding while preventing stale assignments from silently attaching to another mesh.

When a new mesh or new CAD geometry is imported, stale engineering-model assignments are cleared. On project reopen, a saved model is restored only as active when it parses and validates against the restored mesh; otherwise the saved record is retained for diagnosis and the Workbench reports the mismatch.

## Current limits — do not overstate

- One incompressible Newtonian fluid only. Multiple fluids, solid zones, conjugate heat transfer, porous regions and multiphase models are not part of M4.
- Velocity inlet, pressure outlet, no-slip wall, symmetry and open/zero-gradient only. Mass-flow inlet, pressure inlet, moving wall, rotating wall and coupled interfaces are not yet supported.
- RAS model selection and turbulence intensity/length-scale inputs are stored. Actual `k`, `epsilon`, `omega`, wall-function and turbulence boundary-field dictionary generation belongs to M5 and requires Foundation 14 validation.
- The pressure reference cell is a zero-based mesh cell index in M4. M5 must translate this consistently to OpenFOAM's cell/solver reference convention and validate it.
- Only original Gmsh MSH 2.2/4.x ASCII meshes are accepted for M4 mesh discovery. Binary MSH and OpenFOAM polyMesh-to-original-region reconstruction are not supported.
- The dialog has source-level integration checks but has not been compiled or launched with Qt/MSVC in this portable Linux environment. Native Windows GUI acceptance remains mandatory.
- M3's actual Windows Gmsh run, Foundation 14 `gmshToFoam` and `checkMesh` acceptance remain open. M4 does not retroactively certify M3's target-machine acceptance.

## Acceptance checklist

- [x] Qt-independent 3D mesh discovery and engineering-model service.
- [x] Exact physical volume-region and boundary-patch binding.
- [x] Material, laminar/RAS, initial/reference and per-patch data model.
- [x] Strict validation and versioned serialize/deserialize.
- [x] `.cfdw` optional-key persistence and backward-compatible format version.
- [x] MainWindow routing for 3D meshes and preservation of the legacy 2D physics path.
- [x] Stale mesh/CAD assignment invalidation.
- [x] Portable Debug/Release and selected sanitizer/Clang contract tests.
- [ ] Native Windows Qt/MSVC GUI compile and interactive acceptance.
- [ ] Reopen-project GUI acceptance using a real generated MSH.
- [ ] Prior M3 Windows/Gmsh/Foundation 14 conversion and `checkMesh` acceptance.
- [ ] M5 Foundation 14 3D case generation and dictionary validation.
