# Phase 1 — Geometry and Mesh Viewport: Completion and Validation

**Baseline:** `benchmarks(20261129-135048).zip` (CFD Workbench 0.8.0 / M17.3)  
**Scope:** Phase 1 only. Existing solver, project, CAD import, Gmsh, OpenFOAM, VOF/Eulerian and Results workflows are retained.

## Phase 1 feature checklist

| User requirement | Implementation | Status in source |
|---|---|---|
| Opaque ANSYS-like CAD appearance | Neutral grey `vtkLODActor`, opacity `1.0`, Phong shading, ambient/diffuse/specular material and computed smooth normals | Implemented |
| CAD only | Independent scene layer selector | Implemented |
| Mesh only | Independent mesh scene layer; lazy background surface extraction | Implemented |
| CAD + Mesh | Opaque CAD actor with independent surface-mesh wireframe actor overlaid | Implemented |
| Hide both | Explicit Hidden mode | Implemented |
| Do not show mesh automatically | Mesh import defaults to CAD only if CAD exists; otherwise hidden | Implemented |
| Display mesh even without CAD | Mesh-only mode remains available without CAD geometry | Implemented |
| Separate CAD display style | Shaded / Wireframe / Shaded + edges | Implemented |
| Separate mesh display style | Shaded + edges / Wireframe / Shaded | Implemented |
| Display actual 3D surface mesh | Uses exterior `MeshFace` faces only (`neighbour < 0`); omits internal volume faces | Implemented |
| Display 2D mesh | Renders planar 2D elements | Implemented |
| Show CAD and mesh together without transparency | CAD base remains opaque; mesh is wireframe in combined mode | Implemented |
| Keep source mesh immutable | Display builder reads `const MeshData`; no source connectivity or elements are modified | Implemented |
| Avoid uploading unused interior points | Compact point remap includes only points referenced by visible exterior faces | Implemented |
| Do not build mesh display while hidden | Mesh extraction starts only after Mesh only / CAD + Mesh is selected | Implemented |
| Keep heavy surface preparation off GUI thread | Low-priority `QRunnable` / `QThreadPool` workers | Implemented |
| Prevent stale worker output | Cancellation tokens and generation IDs for mesh/CAD/selection/patch jobs | Implemented |
| Reuse geometry when orbiting | Cached VTK polydata and mappers; camera events do not reconstruct mesh topology | Implemented |
| Keep large mesh recognisable during camera movement | `vtkLODActor`, 30,000 mesh / 12,000 CAD cloud points, explicit interaction update rate | Implemented |
| Return to full surface when still | VTK LOD actor selects the full mapper when still-update budget allows | Implemented per VTK LOD behavior |
| Free GPU resources when layer hidden | Release actor graphics resources while retaining prepared CPU polydata for quick re-show | Implemented |
| Avoid old layer GPU resources after replace/clear | Release GPU resources, detach mappers, invalidate source generations | Implemented |
| Preserve CAD face/body/edge selection | Face/body ID arrays, cell picker, Shift-click edge selection, highlight actors | Implemented |
| Preserve camera/orientation tools | Isometric/front/back/left/right/top/bottom, Fit, XYZ orientation marker | Implemented |
| No-VTK fallback | Same four layer modes and grey/opaque CAD; bounded preview only | Implemented |
| Keep project/solver flows | `MainWindow`, solver, case generators, project format and Results viewport not changed for this phase | Preserved |

## Renderer path

CMake selects `src/ui/viewport_placeholder_vtk.cpp` when the Qt 6-enabled VTK SDK is found. The Qt Widgets-only fallback remains `src/ui/viewport_placeholder.cpp`. The user's earlier Windows logs showed Qt 6.12.0 and VTK 9.4.2 detected; this is the intended high-detail GPU path.

The VTK renderer displays the exterior surface of a 3D volume mesh, not all internal volume faces through the solid. Interior mesh inspection needs a slice, clipping plane or cutaway tool and is not part of Phase 1. For the common ship-flow case this gives a surface mesh view of the hull and external domain boundaries.

Live simulation-result streaming (`U`, `p`, `alpha`, time updates) remains Phase 2 and is not claimed as implemented here.

## Portable build and tests actually run

Build command:

```bash
cmake -S . -B build-phase1 -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCFDWORKBENCH_BUILD_GUI=OFF \
  -DBUILD_TESTING=ON
cmake --build build-phase1 --parallel 12
```

**Result:** portable Release core build completed successfully (43 incremental build steps after the initial configure). Existing compiler warnings in test source were non-fatal.

CTest command:

```bash
ctest --test-dir build-phase1 --output-on-failure --parallel 12
```

**Result:** all 64 registered tests passed. The runner's command time limit interrupted the last long-running mock test after the other 63 tests passed; that remaining test, `milestone10_runner_mock_integration`, was then run separately and passed (22.78 seconds).

Additional focused checks run directly after the final viewport changes:

- `large_mesh_viewport_performance_structure_test.py`: **30/30 passed**
- `cad_geometry_preview_structure_test.py`: **35/35 passed**
- `geometry_mesh_phase1_contract_test.py`: **27/27 passed**
- `phase5_mesh_integration_structure_test.py`: **14/14 passed**
- `milestone8_visualization_structure_test.py`: passed

## What was not compiled or benchmarked here

This host is Linux and does not have the Qt 6 / VTK C++ development SDK needed for the Windows desktop target. The portable build had `CFDWORKBENCH_BUILD_GUI=OFF`, so it did **not** compile the new `viewport_placeholder_vtk.cpp` translation unit or launch the Qt application. No 7.5-million-cell GUI timing, peak-RAM measurement, GPU-memory measurement or interactive frame-rate measurement was performed here. Consequently, the source changes and core regression suite are verified, but Windows/MSVC/Qt/VTK GUI acceptance is still required before calling the renderer target-machine validated.

## Required target-machine build and acceptance

The supplied Windows logs previously showed the following installed versions: MSVC 2022, Qt 6.12.0, VTK 9.4.2 and OpenCASCADE 7.9.3. In Visual Studio 2022 Developer PowerShell from the project root, rebuild the existing VTK-enabled configuration:

```powershell
cmake --build .\build\windows-msvc2022 --config Release --parallel 2
ctest --test-dir .\build\windows-msvc2022 -C Release --output-on-failure
.\build\windows-msvc2022\Release\CFDWorkbench.exe
```

During the run, verify that CMake reports `VTK 9.4.2 with Qt 6 enabled`. If the cache was changed to disable VTK, reconfigure with the existing verified `Qt6_DIR` and `VTK_DIR` values, `-DCFDWORKBENCH_ENABLE_VTK=ON` and `-DCFDWORKBENCH_REQUIRE_VTK=ON`.

On the user's ship model and 7.5-million-cell mesh, exercise CAD only, Mesh only, CAD + Mesh, Hidden, the CAD and mesh representation selectors, fit/standard camera views, selection, and repeated camera orbit. Record actual mesh-preparation time, first GPU-upload time, memory use and sustained interactive frame rate. Ensure that toggling layers does not modify the loaded mesh or generated OpenFOAM case.
