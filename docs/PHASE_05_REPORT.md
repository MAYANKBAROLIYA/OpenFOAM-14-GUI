> Historical checkpoint: the original Phase 5 report documents the initial mesh and filename-registration implementation. The carried-over CAD kernel and viewport work added after Phase 7 is documented separately in `docs/PHASE_05_1_CAD_GEOMETRY_REPORT.md`; it supersedes the old Gmsh-generated CAD-preview proposal.

# Phase 5 — Geometry and Mesh Integration Report

**Application version:** `0.6.0`
**Release checkpoint:** `v0.6.0-phase5`
**Scope:** Gmsh/OpenFOAM mesh import, Gmsh meshing/conversion workflow, boundary patches, mesh statistics and viewport wireframe.

## 1. Implemented

### Geometry and Gmsh workflow

- `Geometry > Import Geometry…` registers a geometry source for meshing. Supported source filters include Gmsh `.geo`, STEP, IGES, BREP and STL files. Geometry tessellation is delegated to the existing Gmsh executable; this application does not implement a CAD kernel.
- `Geometry > Generate Gmsh Mesh…` locates `gmsh.exe`/`gmsh` on `PATH` or asks the user to locate the existing executable. It launches Gmsh using a `QProcess` argument list (not a shell command), writes ASCII MSH 4 output, and imports the generated mesh when Gmsh exits successfully. The user selects 2D or 3D generation.
- The Qt-independent mesh reader imports ASCII Gmsh 2.2 and Gmsh 4.x (the 4.1 block layout is covered by a fixture). Common line, triangle, quadrilateral, tetrahedron, hexahedron, prism and pyramid element families are mapped. Unsupported element types and binary MSH files return explicit errors.
- Gmsh physical names/tags are retained as boundary patch names for topological-dimension-minus-one elements. For a Gmsh entity with multiple physical groups, the current reader retains its first physical tag.

### OpenFOAM integration

- `Mesh > Convert Gmsh → OpenFOAM…` calls the existing OpenFOAM Foundation 14 / WSL2 process adapter and runs `gmshToFoam` in the selected, existing OpenFOAM case directory. Windows drive paths and supported WSL UNC paths are converted using the Phase 3 path helpers. Conversion runs through the existing `wsl.exe` argv-safe process path.
- `Mesh > Import OpenFOAM polyMesh…` reads ASCII `constant/polyMesh/points`, `faces`, `owner`, `neighbour` and `boundary`. It maps each boundary patch's `type`, `nFaces` and `startFace`, then assigns patch IDs to the face range.
- Binary and compressed OpenFOAM mesh files are not supported by the local reader. Run the mesh through OpenFOAM utilities and write ASCII files before importing if required.
- `Mesh > Run OpenFOAM checkMesh…` invokes Foundation 14 `checkMesh` in the selected case through WSL. This command is the solver-backend quality authority; the local checks are screening diagnostics, not a replacement for `checkMesh`.

### Mesh properties and viewport

- The simulation tree is populated with the imported boundary patch names. Selecting a patch displays its name, type, number of boundary faces/elements, and OpenFOAM start-face index or Gmsh physical tag as applicable.
- Selecting a boundary patch highlights its edges in the central viewport. Gmsh surface elements and OpenFOAM polyMesh faces are drawn as a fit-to-view isometric wireframe. The viewport remains an ordinary Qt Widgets / QPainter widget; no VTK dependency or field visualization was added in Phase 5.
- Mesh statistics include point, element, cell, face, internal-face, boundary-face, edge and patch counts; coordinate bounds; minimum/maximum edge lengths; degenerate face count; and invalid connectivity count.

## 2. Source locations

- `src/mesh/mesh_io.h/.cpp` — Qt-independent mesh data model, Gmsh 2.2/4.x reader, OpenFOAM polyMesh reader and statistics/quality screening.
- `src/ui/viewport_placeholder.h/.cpp` — now renders wireframe mesh and selected-patch highlighting while retaining the pre-mesh empty state.
- `src/ui/simulation_tree_widget.*` — dynamic boundary-patch tree children.
- `src/ui/openfoam_panel.*` — Gmsh conversion and checkMesh WSL operations.
- `src/app/main_window.*` — geometry selection, Gmsh process management, imports, conversion/checkMesh actions, mesh properties and UI wiring.
- `tests/mesh_io_tests.cpp`, `tests/phase5_mesh_integration_structure_test.py`, `tests/fixtures/` — parser/quality fixtures and UI/source contract checks.
- `scripts/validate-gmsh-to-openfoam.sh`, `scripts/verify-phase5.ps1` — WSL integration validation and Windows build/acceptance orchestration.

## 3. Verification performed in this development environment

The supplied Phase 4 repository rebuilt successfully before edits and passed its original **7/7 CTest tests** in GCC 14.2 Debug. After Phase 5 changes, the following checks were run:

| Configuration | Build | CTest |
|---|---|---:|
| GCC 14.2 Debug | Passed | 9/9 |
| GCC 14.2 Release | Passed | 9/9 |
| GCC 14.2 Debug with AddressSanitizer + UndefinedBehaviorSanitizer | Passed | 9/9 |
| Clang 17 Debug | Passed | 9/9 |

The dedicated mesh I/O executable reports **32/32 checks passed**. Coverage includes Gmsh 2.2 2D triangles, Gmsh 4.1 block-based nodes/elements, Gmsh 2.2 tetrahedral 3D mesh, physical patch names, OpenFOAM polyMesh topology/patch parsing, coordinate bounds, edge counts/lengths, degenerate face detection, invalid connectivity detection and explicit binary Gmsh rejection. Existing Phase 0–4 structural/contract and analytical tests remain green.

## 4. Explicitly not verified here

This environment has no Qt 6 SDK, Windows MSVC 2022 toolchain, WSL2, Gmsh executable or OpenFOAM Foundation 14 installation. Consequently, the following are **not claimed as passed**:

- Native Windows Qt 6.12/MSVC 2022 Debug or Release GUI compilation/deployment.
- GUI launch, rendering appearance, real Gmsh `QProcess` launch, or interactive patch selection.
- Real Foundation 14 `gmshToFoam` conversion or `checkMesh` execution.
- Conversion of the user's actual mesh, physical patch correspondence on a production mesh, or solver-readiness/CFD benchmark validation.

Use the Windows instructions in `scripts/verify-phase5.ps1` and the optional real-mesh conversion parameters described below. A successful conversion must still be followed by a manual review of the `gmshToFoam` and `checkMesh` output.

## 5. Known limitations and design boundaries

- Gmsh input is ASCII only. MSH 2.2 and 4.x are accepted; the fixture matrix directly exercises 2.2 and 4.1. Unsupported element codes are rejected rather than skipped silently.
- The Gmsh reader stores first-order corner connectivity for high-order element families. Higher-order geometry curvature/interpolation is not rendered.
- Gmsh physical groups are currently represented using the first physical tag associated with an entity; multi-membership grouping is not fully modeled.
- The OpenFOAM reader supports standard ASCII polyMesh files and a conventional `boundary` dictionary. Binary/compressed files and nonstandard custom mesh formats are outside scope.
- Local quality checks do not calculate cell volumes, non-orthogonality, skewness, aspect ratio, concavity or mesh topology closure. Foundation 14 `checkMesh` remains required before a solver run.
- The embedded viewport is a QPainter wireframe. A later CAD-preview enhancement uses Gmsh to generate a temporary surface tessellation from supported CAD sources and displays it in the viewport; this is not native BREP rendering. VTK, scalar/vector field rendering, mouse picking, camera controls and shaded CAD rendering remain outside this implementation.
- Gmsh conversion requires a case with an existing `system/` directory and a detected Foundation 14 WSL environment. It does not create a case, automatically repair patches or guarantee that the converted mesh matches the case's existing boundary fields.
- Geometry source and mesh references are not yet serialized into `.cfdw`; those session-scoped selections are cleared when switching/creating projects. Re-import the geometry/mesh after reopening a project.

## 6. Windows verification procedure

From PowerShell in the project root:

```powershell
.\scripts\verify-phase5.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -Launch
```

This delegates Phase 4's Windows Debug/Release build, tests, Qt deployment and WSL/Foundation14 preflight. Launch the app, import a Gmsh or OpenFOAM mesh, inspect the wireframe and select each patch child in the Simulation Tree.

To run a real Gmsh conversion and OpenFOAM quality check:

```powershell
.\scripts\verify-phase5.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -ValidateGmshConversion `
  -GmshMeshPath "C:\path\to\mesh.msh" `
  -CaseDirectory "C:\path\to\OpenFOAMCase"
```

The manual WSL helper is `scripts/validate-gmsh-to-openfoam.sh <case-directory> <mesh-file>` after sourcing Foundation 14. Use only an existing case directory with a valid `system/` directory.

## 7. Acceptance summary

**Phase 5 source implementation and portable mesh parser verification are complete.** Native Windows GUI acceptance and real Gmsh/OpenFOAM runtime conversion remain pending target-machine execution. No CFD benchmark is claimed in this phase.
