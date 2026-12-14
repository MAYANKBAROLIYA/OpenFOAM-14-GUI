# CFD Workbench — Milestone 3 Implementation Report

**Milestone:** 3 — 3D meshing workflow
**Application version:** 0.8.0 (retained baseline version)
**Status:** Portable implementation and automated verification complete; native Windows/Gmsh/OpenFOAM acceptance pending
**Date:** 22 November 2026

## 1. Objective

Extend the cumulative Milestone 0–2 application with a real 3D volume-meshing workflow. CAD BREP, generated CFD mesh and future solution data must remain distinct project objects. Gmsh is a separate meshing backend. The target first validation model is a three-dimensional rectangular duct with a named fluid volume and named inlet, outlet and wall boundary patches.

## 2. Implemented work

### 2.1 Portable Gmsh service

Added `src/mesh/gmsh_meshing.h/.cpp` as a Qt-independent meshing service. It provides typed options and validation for dimension, minimum/maximum characteristic size, scale factor, curvature sizing, algorithm, element order and optional axis-aligned inlet/outlet classification. It builds an argument vector rather than a shell command string, preserves paths containing spaces as individual arguments, and requests ASCII MSH 4.1 output.

Supported 3D algorithm selections are Gmsh Delaunay (1), Frontal (4) and HXT (10). Linear and quadratic element orders are exposed. Optional optimization and characteristic length controls are represented in the generated invocation.

### 2.2 Geometry wrappers

For STEP/STP, IGES/IGS and BREP/BRP solid inputs, the service can generate an OpenCASCADE `.geo` wrapper using `ShapeFromFile`, require a volume entity, and define a physical fluid volume. It can assign inlet/outlet using min/max bounding-box planes along a selected Cartesian axis, with remaining outer faces grouped as walls. For complex geometries, a user-authored `.geo` file is supported so physical groups can be defined explicitly.

For STL, a separate wrapper uses Gmsh surface classification and parametrization before constructing a volume from a closed single-shell surface. This path is intentionally restricted: open, disconnected, self-intersecting or non-manifold STL input may fail and should be repaired or replaced by a sewn solid CAD model.

### 2.3 3D mesh parsing and topology

Extended the mesh model to preserve multiple physical tags/names on mesh elements and multiple patch memberships on reconstructed faces. Added 3D cell-family counts for tetrahedra, hexahedra, prisms and pyramids. Volume cell faces are reconstructed from corner topology and matched against explicit physical surface elements.

A defect affecting quadratic meshes was corrected: second-order boundary faces contain midside nodes, whereas reconstructed cell faces are represented by corner nodes. Surface association now uses the correct corner-node count for supported second-order triangle and quadrilateral element families. The high-order elements remain recorded in the parsed mesh; the current display/topology reconstruction is not a curved high-order visualization implementation.

### 2.4 Solver-readiness screening

Generated mesh acceptance is stricter than simple parser success. For a solver-oriented 3D result, the validation requires:

- a non-empty 3D mesh with supported volume-cell connectivity;
- at least one named physical volume region;
- every volume cell assigned to a physical volume region;
- physical surface groups covering every external face;
- exactly one physical boundary patch on each external face;
- no screened degenerate cells/faces or non-manifold faces.

Overlapping physical memberships remain preserved for inspection, but a face assigned to multiple external patches is rejected for solver-ready output because it is ambiguous as an OpenFOAM boundary patch. A second-order tetrahedral fixture and an MSH 4.1 multi-physical-membership fixture cover these cases.

### 2.5 Safe generation and output replacement

The GUI workflow starts Gmsh as a process with separate arguments. It directs generation to a temporary MSH path, parses and screens the result, and commits it to the selected output only after validation. The previous output is retained if generation, parsing or validation fails; the commit helper uses a backup/rollback path for the final replacement.

The dialog exposes size, curvature, algorithm, order, optimization and optional axis classification settings. Mesh properties and logs expose supported cell-family counts, bounds, local screening and patch-coverage findings. The existing Gmsh-to-OpenFOAM conversion and `checkMesh` actions remain the next backend acceptance steps.

### 2.6 Reference duct and documentation

Added `examples/meshing/rectangular_duct.geo`, a 2.0 m × 0.20 m × 0.20 m axis-aligned duct with physical groups `fluid`, `inlet`, `outlet` and `walls`. Added `docs/MILESTONE_03_MESHING_GUIDE.md` describing the GUI workflow, input restrictions, physical-group contract, screening limitations and first target-machine test.

## 3. Defects corrected during this milestone

- Quadratic surface elements were not associated with corner-only reconstructed volume faces; fixed with explicit surface corner-count handling and a regression fixture.
- Mesh acceptance did not sufficiently distinguish successful parsing from OpenFOAM-ready patch coverage; added volume-region coverage and exactly-one-patch checks.
- Gmsh output replacement could risk overwriting an existing result before validation; generation is staged and replacement is transactional.
- Physical-group overlap is retained as inspectable information but rejected for solver-ready mesh acceptance.
- The current handoff and older source-structure tests contained stale next-milestone language; the handoff is now aligned to Milestone 4 engineering setup.

## 4. Test evidence

On the final source state, the portable CTest suite contains 25 tests. GCC Debug, GCC Release, GCC AddressSanitizer + UndefinedBehaviorSanitizer Debug, and Clang 17 Debug each pass **25/25**.

Direct C++ contract counts from the portable build:

| Test executable | Checks |
|---|---:|
| Core contracts | 125 |
| OCCT-disabled CAD contract | 16 |
| Gmsh meshing | 55 |
| Mesh I/O | 49 |
| Physics configuration | 51 |
| Solver execution | 35 |
| Solver monitoring | 27 |
| Visualization case inspection | 15 |
| **Total direct checks** | **373** |

The existing independent Python OCP fixture validation passes **5/5** CAD fixtures. This validates the fixture files with Python OCP; it does not compile or execute the Workbench's native C++ OpenCASCADE adapter. MSH fixture tests cover first-order and quadratic tetrahedral boundary association, plus multiple physical-group membership.

## 5. Acceptance boundary — what is not claimed

The portable environment did not provide a Gmsh executable, Qt 6 SDK, Windows/MSVC toolchain, WSL2 or OpenFOAM Foundation 14. Therefore:

- no actual Gmsh process run or generated duct MSH file is claimed;
- the Qt/MSVC GUI target and its runtime workflow have not been compiled or launched here;
- the OCCT-enabled C++ CAD path remains unverified on Windows;
- `gmshToFoam` conversion and Foundation 14 `checkMesh` have not been run;
- no CFD simulation or analytical/physical benchmark has been performed for M3.

The 3D meshing dialog does not yet expose boundary-layer/inflation controls. Prism elements are parsed and screened, but that is not evidence of an inflation mesh generator. Local screening is preliminary and does not calculate a full industrial mesh metric suite (for example, skewness, non-orthogonality, aspect ratio or high-order Jacobian quality). Foundation 14 `checkMesh` remains mandatory before any solver run.

## 6. Git checkpoint

- Integration branch: `milestone-3-3d-meshing`.
- Milestone 3 implementation commit: `542ac708c23c988aa3e22b89d27441814b428500`.
- Final cumulative checkpoint tag: `milestone-3-3d-meshing-2026-11-22`.
- Original Phase 0–7 and Milestone 0–2 tags are preserved.

## 7. Next milestone

Milestone 4 is engineering model setup: fluid material properties, cell zones, initial conditions and per-patch boundary-condition editors with strict validation against the imported 3D volume mesh and physical patch names. Preserve the existing 2D Foundation 14 case generator. Before substantial M4 implementation, perform the M3 target-machine acceptance described in `docs/MILESTONE_03_MESHING_GUIDE.md`: build the Windows GUI, generate the duct mesh in Gmsh, inspect patches, save/reopen, convert using Foundation 14 `gmshToFoam` and run `checkMesh`. Fix any M3 defects found there first.
