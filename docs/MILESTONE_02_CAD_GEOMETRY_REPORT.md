# Milestone 2 — CAD Geometry and Topology Workflow

**Application checkpoint:** 0.8.0 (retained from the uploaded Phase 7 Git baseline)  
**Branch:** `milestone-2-cad-geometry`  
**Scope:** cumulative Milestone 0 + Milestone 1 + Milestone 2 source  
**Date:** 22 November 2026

## 1. Objective

Complete the first coherent CAD geometry workflow on top of the existing independent OpenCASCADE service. CAD import must remain independent of Gmsh and MSH files. The original native BREP remains retained for later CAD operations; the generated triangles and edge polylines are display-only graphics data, not a CFD volume mesh.

## 2. Implemented changes

### Native geometry model

- `CadGeometryModel` now exposes explicit `CadBodyInfo`, `CadFaceInfo` and `CadEdgeInfo` records.
- Every displayed triangle carries both its source face ID and owning body ID.
- Solids and shells are enumerated as distinct topological bodies.
- Residual standalone faces in compounds are grouped into connected surface bodies using shared topological edges. This avoids reporting disconnected IGES face entities as a single body merely because they came from one imported compound.
- Topological edges are preserved separately from their optional display polylines. Edge IDs remain valid even if a kernel edge cannot produce a drawable polyline.

### Import validation and tessellation

- STEP/STP, IGES/IGS, BREP and STL remain supported through their OpenCASCADE readers.
- `BRepCheck_Analyzer` checks imported topology before `BRepMesh_IncrementalMesh` is invoked. Invalid input is rejected with an explicit repair/re-export diagnostic.
- Analytic curves are sampled into display polylines. If an edge has no analytic curve, the importer attempts the native 3D polygon representation and applies its location transform.
- Face triangulation and edge geometry locations are applied to display coordinates.
- Relative linear deflection remains the default so the display tessellation scales with source geometry size.

### Geometry browser and viewport

- The Simulation Tree now displays actual Bodies, Faces and Edges from the imported geometry model.
- Face properties identify their owning body. Body properties list member faces. Edge properties report whether a display polyline exists.
- Selecting a body highlights all triangles belonging to that body. Face selection highlights the corresponding face. Shift+left-click selects a displayed edge and synchronizes the tree selection.
- Selected edge highlighting remains visible even when the viewport is in Shaded mode.
- Fit View now computes the combined CAD + mesh scene bounds, avoiding clipping when both independent objects are visible.
- The existing shaded, wireframe and shaded-with-edges display modes, orbit, pan, zoom and fit interactions are retained.

### Project association

- Milestone 1's project-relative CAD asset reference remains the persistence mechanism. The source geometry is copied into the project's geometry folder and its relative reference is saved in `.cfdw` v1 metadata.
- Opening a project resolves the relative asset path and re-imports the geometry through OpenCASCADE, then repopulates the tree and viewport.
- The native `TopoDS_Shape` itself is reconstructed from the source file; it is not serialized as raw kernel memory.

### Test and fixture coverage

- Added independent generated BREP and STL fixtures, plus a two-solid BREP compound fixture.
- The C++ CAD contract test now covers extension filtering and, in an OCCT-enabled build, checks STEP, IGES, BREP, STL and two independent solids, including body-to-face and triangle-to-body membership.
- `scripts/validate-cad-fixtures.py` independently opens all five fixtures through Python OCP, checks BREP validity, topology counts, connected surface-body counts, tessellation finiteness and edge displayability.
- The source architecture test now checks import-validation order, body connectivity grouping, body associations, edge selection, combined fit bounds and Shaded-mode edge highlighting.
- CMake registers the Python OCP fixture check only when the selected Python interpreter can import `OCP`.

## 3. Defects found and corrected

1. The earlier Geometry tree displayed synthetic body labels without actual body-to-face membership. The model now records and uses real membership.
2. A compound containing disconnected IGES faces could be shown as one body by count-only logic. Residual face components are now determined through shared-edge connectivity.
3. STL/faceted imports could have topological edges without a sampled analytic curve. A 3D polygon fallback is now provided.
4. Invalid BREP topology was not checked before tessellation. A BREP validity check now precedes tessellation.
5. A selected edge was not highlighted in Shaded mode. The selected edge is now rendered in that mode.
6. Fit View considered CAD points *or* mesh points rather than their union. It now fits both layers together.

## 4. Scope boundaries and known limitations

- Numeric body/face/edge IDs are generated from the imported OCCT topology enumeration. They are suitable for the current import session and for a deterministic re-import of the same source, but they are **not** guaranteed persistent topological identifiers across CAD edits, re-export, topology healing or kernel-version changes.
- Named selections, persistent geometry signatures, assembly/instance hierarchy, CAD face-to-generated-mesh-patch mapping and CAD geometry healing are not implemented in this milestone.
- STL is faceted surface input; it is not reconstructed as analytic CAD surfaces or a watertight volume solid by this importer.
- The viewport is a Qt `QPainter` projected renderer, not a GPU OpenGL/VTK renderer. Very large assemblies may require a later GPU renderer.
- CAD import still runs synchronously on the GUI thread. A cancellable worker/import-progress workflow is future performance work.
- The project stores the CAD source asset reference and reconstructs geometry by re-import. It does not serialize the full `TopoDS_Shape` or independent named selections.

## 5. Build and acceptance boundary

The available environment has GCC 14.2, Clang 17, Python OCP 7.9.3.1 and CMake, but it does not contain the OpenCASCADE C++ development headers/libraries, Qt 6 development SDK or Windows/MSVC. Therefore:

- The portable C++ core was built and tested with `CFDWORKBENCH_WITH_OCCT=0`.
- The OCCT C++ implementation is present in source but was **not compiled** with `CFDWORKBENCH_WITH_OCCT=1` here.
- The five fixtures were independently read/validated/tessellated using Python OCP, which is evidence about the fixtures and OCCT data, not a substitute for compiling the Workbench's C++ adapter.
- The Qt GUI source changes were not compiled or exercised in a native GUI in this environment.

The full native acceptance gate is to configure with an OpenCASCADE development package built for MSVC 2022 v143 x64, compile Debug and Release, launch the actual Qt application, import all five fixtures, inspect body/face/edge selection, test CAD + mesh visibility/fit, save/reopen a project and confirm the source asset is restored.

## 6. Next milestone

Proceed to Milestone 3: complete 3D meshing, while preserving the CAD/mesh object separation. The next work should add a robust CAD-to-Gmsh handoff, mesh sizing controls, boundary-layer controls where supported, physical groups/patch naming, true volume-mesh generation, visualization and solver-grade `checkMesh` validation. Do not treat OCCT display triangles as CFD mesh elements.
