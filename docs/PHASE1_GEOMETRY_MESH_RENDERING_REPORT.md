# Phase 1 — Geometry and Mesh Viewport Implementation Report

## Baseline

- Source baseline supplied: `benchmarks(20261129-135048).zip`
- Baseline application metadata: CFD Workbench 0.8.0 / M17.3
- Existing app architecture: Qt 6 Widgets/C++, OCCT CAD model, immutable `MeshData`, optional VTK 9.4.2 embedded renderer.
- Existing separate VTK Results viewport is preserved.

## Implemented features

| Requested feature | Implementation | Source |
|---|---|---|
| Opaque ANSYS-like CAD solid | Neutral grey CAD actor, opacity 1.0, Phong lighting, ambient/diffuse/specular material | `src/ui/viewport_placeholder_vtk.cpp` |
| CAD only | Explicit scene mode | `ViewportPlaceholder::SceneDisplayMode` |
| Mesh only | Explicit scene mode, lazily prepares exterior mesh | VTK and fallback viewport |
| CAD + Mesh | Opaque CAD plus independent mesh wireframe actor | VTK viewport |
| Hide both | Explicit Hidden scene mode; mesh defaults hidden | VTK and fallback viewport |
| Separate CAD representation | Shaded / Wireframe / Shaded + edges | VTK and fallback controls |
| Separate mesh representation | Shaded / Wireframe / Shaded + edges | VTK and fallback controls |
| Actual mesh display | Full exterior face set for 3D volume meshes, 2D domain elements for planar meshes | `buildMeshDisplay` |
| Avoid internal volume faces | Skip faces with `neighbour >= 0` | VTK surface preparation |
| GPU rendering | QVTK widget, polydata mapper and VTK actors | VTK-selected build path |
| Large-mesh surface preparation off UI thread | `QRunnable` / `QThreadPool`, low priority | VTK and fallback viewport |
| Reuse on camera movement | Cached VTK polydata and mapper actors | VTK viewport |
| Large geometry LOD | `vtkLODActor` CAD and mesh actors, explicit 24 fps interaction target, 12k CAD / 30k mesh point-cloud LOD | VTK viewport |
| Release GPU memory for hidden layers | Hide actor and release VBO/IBO resources; retain prepared CPU polydata for fast re-show | VTK viewport |
| Minimize GPU point upload | Compact only points referenced by visible surface faces | VTK mesh preparation |
| Cancel stale preparation | Cancellation tokens and generation counters | VTK and fallback viewport |
| Preserve CAD selection | Face/body cell metadata, face picker, edge selection | VTK and fallback viewport |
| Preserve axes/camera tools | Isometric/front/back/left/right/top/bottom, Fit and orientation triad/widget | VTK and fallback viewport |
| Widgets-only fallback | Same scene modes, opaque grey CAD, bounded surface LOD | Qt painter fallback |
| Preserve mesh import | Existing MainWindow async mesh import path unchanged | `src/app/main_window.cpp` |
| Preserve Results viewport | Existing `results_viewport_vtk.cpp` untouched | CMake source selection |

## Renderer selection

CMake defaults to the existing Qt painter viewport. When a Qt 6-enabled VTK SDK is found, CMake selects `viewport_placeholder_vtk.cpp` for the Geometry/Mesh scene and links VTK's Qt/OpenGL and InteractionWidgets modules. This keeps the existing fallback build available when VTK is not installed while enabling GPU rendering for the user's Qt 6.12 / VTK 9.4.2 build.

## Intentional scope limits

1. The mesh actor shows the true exterior surface mesh of the 3D volume mesh, not every internal cell face. Internal mesh inspection needs cut-plane/slice/cutaway support and is not included in Phase 1.
2. Live simulation-result streaming remains a separate Phase 2 task.
3. The fallback without VTK uses a capped LOD preview; it is not the high-detail path for a large ship mesh.
4. No solver, case-generation, VOF/Eulerian model, turbulence model, `fvSchemes`, `fvSolution`, post-processing or project schema behavior has intentionally been changed.

## Validation status

See `docs/PHASE1_GEOMETRY_MESH_RENDERING_VALIDATION.md`. Do not treat static source-contract success as proof that the Windows VTK GUI compiles, runs, or maintains interactive frame rate on the user's 7.5-million-cell mesh.
