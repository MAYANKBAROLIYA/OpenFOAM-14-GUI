# CAD Geometry and CFD Mesh Viewport

**Current implementation checkpoint:** Phase 1 — independent CAD/mesh display and large-surface rendering  
**Application baseline:** CFD Workbench 0.8.0 / M17.3  

## Architecture rule

CAD import remains independent of Gmsh and MSH files. OpenCASCADE (OCCT) remains the CAD kernel. Gmsh is invoked only after the user explicitly selects **Generate Gmsh Mesh**. CAD display triangulation is not solver input and never replaces the CFD mesh.

```text
STEP / IGES / BREP / STL
        |
        v
OpenCASCADE readers -> retained native TopoDS_Shape / BREP
        |
        +-> BRepCheck_Analyzer validates topology
        |
        +-> BRepMesh tessellation for display only
                |
                +-> CAD vertices / triangles / face IDs / body IDs
                +-> Topological edge IDs / display polylines
                |
                v
       Opaque grey CAD actor (VTK GPU renderer when VTK is enabled)

Explicit Generate Mesh action
        |
        v
Gmsh -> MSH -> independent mesh_io reader -> immutable CFD mesh
        |
        +-> lazy background extraction of display surface
                |
                +-> only exterior 3D faces (neighbour < 0)
                +-> or the 2D domain elements
                v
       Cached VTK mesh actor, independent from CAD actor
```

The retained BREP remains separate from the CFD mesh. Mesh visualization uses an immutable view of `MeshData`; it does not decimate, alter, or replace the mesh used by OpenFOAM, export, or mesh validation.

## Viewport layer controls

The Geometry/Mesh viewport exposes four explicit scene modes:

| Mode | CAD actor | CFD mesh actor |
|---|---|---|
| CAD only | Visible, opaque neutral grey | Hidden |
| Mesh only | Hidden | Visible |
| CAD + Mesh | Visible, opaque neutral grey | Visible as wireframe over CAD |
| Hidden | Hidden | Hidden |

Importing or regenerating a mesh does **not** automatically turn on mesh rendering. When CAD is present the default is CAD only; without CAD the viewport starts hidden. The user chooses when to display a computational mesh. Clearing CAD does not automatically make a large mesh visible.

CAD and mesh have separate representation controls. CAD supports shaded, wireframe and shaded-with-edges. The mesh supports shaded, wireframe and shaded-with-edges. In CAD + Mesh mode, the mesh is intentionally rendered as wireframe so the solid remains fully visible and the cells/triangles remain legible.

The CAD base actor uses a neutral-grey material and opacity 1.0, with Phong lighting, ambient/diffuse response and a restrained specular highlight. Topological edges and selection highlighting are separate actors. The selected-face highlight may be translucent, but the underlying CAD body is not.

## Large-mesh rendering architecture

### VTK-enabled Windows build

When a compatible Qt 6 + VTK 9.2+ SDK is available, CMake selects `src/ui/viewport_placeholder_vtk.cpp` for the Geometry/Mesh viewport. It uses `QVTKOpenGLNativeWidget`, VTK polydata, `vtkPolyDataMapper`, GPU-backed actors and `vtkLODActor` for large CAD/mesh display actors. Camera-interaction targets are set explicitly and the mesh/CAD point-cloud LOD populations are increased from VTK's sparse default, while the full surface is restored when interaction stops. The existing VTK Results viewport remains a separate feature and continues to be selected through its existing source file.

The display surface is prepared lazily on a low-priority background worker only after the user selects Mesh only or CAD + Mesh. For 3D volume meshes, internal faces (`neighbour >= 0`) are skipped and only the exterior boundary faces are uploaded; 2D meshes use their 2D domain elements. A point remap compacts the display surface to points referenced by the visible surface, rather than uploading interior-only volume nodes. Camera orbit, pan, zoom and standard view changes reuse the cached polydata/actor; they do not reconvert the source mesh.

Worker tasks have cancellation tokens and generation IDs. Replacing a mesh, hiding a mesh while it is being prepared, or replacing CAD invalidates stale work. The render actors are detached from their old mappers when source geometry/mesh is replaced so old GPU buffers are not kept alive by stale actor references. When a user switches a layer off, the corresponding actor releases its OpenGL graphics resources; its prepared CPU polydata is retained for quick reuse without repeating the surface extraction. Thus CAD-only mode frees the large mesh VBO/IBO allocations, and Mesh-only mode frees CAD graphics allocations.

### Build without VTK

The existing Qt painter implementation remains the Widgets-only fallback in `src/ui/viewport_placeholder.cpp`. It exposes the same four scene modes and CAD/mesh representation controls. It uses asynchronous bounds and a bounded sample of up to 12,000 exterior faces for mesh preview, and a bounded CAD triangle preview. This fallback remains useful for a Widgets-only build but is intentionally not the high-detail renderer for the user's normal Qt 6 + VTK 9.4 Windows configuration.

## Topology selection and orientation

The viewport preserves the existing body/face/edge selection model:

- click a CAD face to select/highlight it;
- Shift-click a CAD edge to select/highlight it;
- selecting a body highlights its faces;
- the Simulation Tree still resolves the same body, face and edge IDs.

The standard camera selector (Isometric, Front, Back, Left, Right, Top and Bottom), Fit control and XYZ orientation marker remain available. VTK uses an orientation marker widget linked to the QVTK interactor; the fallback uses the existing projected triad.

## Important mesh-display scope

The mesh layer displays the actual **external surface mesh** of a 3D volume mesh (or the 2D domain mesh for planar cases). It does not draw all internal volume faces through a solid model, because that would make the surface opaque and visually unreadable. Internal mesh inspection requires a clipping plane, slice or cutaway tool, which is outside this Phase 1 scope. The authoritative full volume mesh remains loaded and unchanged.

Live transient result fields (`U`, `p`, `alpha`, etc.) arriving during solver execution are a separate Results/live-visualization workflow (Phase 2 of the wider plan). Phase 1 improves Geometry/Mesh rendering and must not be described as implementing live solver-result streaming.

## Project and solver compatibility

- `MeshData` remains immutable through the display path.
- Project persistence, native CAD asset storage, CAD topology, mesh parsing, Gmsh generation, OpenFOAM case generation and solver execution are unchanged.
- The Geometry/Mesh renderer does not call OpenFOAM or Gmsh and does not modify `constant/polyMesh`.
- The separate ResultsViewport implementation is not replaced.

## Verification boundary

The source-level feature contract checks confirm the layer modes, default visibility, opaque CAD material, exterior-only mesh extraction, asynchronous preparation, cache reuse, cancellation, CMake renderer selection, existing import workers and CAD topology selection.

A portable core build and CTest suite can run on a Linux host with GUI disabled. However, the Geometry/Mesh VTK translation unit is only compiled in the Windows MSVC 2022 + Qt 6 + VTK configuration. The user's target machine must perform that GUI build and test the actual 7.5-million-cell mesh interactively. No GUI build, VTK rendering benchmark, GPU-memory benchmark or Windows interaction test should be claimed unless it is actually run on that target SDK/machine.
