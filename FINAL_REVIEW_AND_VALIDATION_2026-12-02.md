# CFDWorkbench 0.8.0 — baseline comparison, regression fixes, and validation

Date: 2026-12-02

## 1. Source archives compared

- Previous baseline supplied in this turn: `cfdworkbenchprev(1).zip`
- Current feature archive supplied in this turn: `cuuret.zip`

The archive comparison excluded generated build/install directories, CTest output, Python bytecode/cache files, and `.git` metadata. The uploaded archives contain:

| Comparison | File count |
|---|---:|
| Previous baseline | 461 |
| Current feature archive | 486 |
| Shared files | 461 |
| Modified shared files in current archive | 16 |
| Current-only files | 25 |
| Files removed from previous baseline | **0** |

Every file in the previous source archive is present in the current one. The current archive adds ShipMesher integration, its setup/tool/tests, case persistence/settings work, and release documentation. No baseline source file was deleted. After the targeted repairs in this release, the final package contains 487 source/documentation files: all 461 baseline files remain present, 28 shared files have targeted changes (the 16 current-archive changes plus 12 additional repair changes), and 26 files are additive.

## 2. Viewport regression and VTK configuration

The original renderer files in the two uploaded archives were hash-identical before this repair:

- `src/ui/viewport_placeholder.cpp`
- `src/ui/viewport_placeholder.h`
- `src/ui/viewport_placeholder_vtk.cpp`
- `src/ui/results_viewport_vtk.cpp`

The CAD material, VTK actor construction, normals, lighting, camera, and orientation-marker implementation was not replaced by the current feature archive. The visual difference is explained by the build configuration shown in the user's existing `build/windows-msvc2022/CMakeCache.txt`: `CFDWORKBENCH_ENABLE_VTK=OFF`. That selects the painter fallback rather than the VTK CAD viewport, which does not reproduce the VTK frontend's smooth GPU shading and lighting. The Windows validation script intended to turn VTK on, but its preflight rejected the actual installed file `vtk-config.cmake` because it checked only for `VTKConfig.cmake`; CMake supports both package-config filename conventions. The script failed before reconfiguring the existing build directory, leaving the cached VTK-OFF configuration unchanged.

Corrections:

- `scripts/build-test-windows.ps1` now accepts either `VTKConfig.cmake` or `vtk-config.cmake`, reports the selected file, and retains `CFDWORKBENCH_ENABLE_VTK=ON` plus `CFDWORKBENCH_REQUIRE_VTK=ON`. It does **not** force the fallback renderer.
- The milestone/phase Windows verification scripts use the same two-name preflight, so they do not reject the same VTK 9.4 installation.
- A minimal CMake `find_package(VTK 9.2 CONFIG REQUIRED)` test resolved a package containing `vtk-config.cmake` and `vtk-config-version.cmake` as VTK 9.4. This verifies that the lower-case filename is a supported CMake config-package convention; it does not certify the user's Windows SDK binaries.
- The Windows preset continues to require the Qt 6 + MSVC 2022 VTK C++ SDK. If CMake subsequently reports missing VTK Qt support/components, that will be a real package-compatibility error rather than the old filename false-negative.
- The renderer's CAD lighting, color, surface normals, orientation widget, and camera code are preserved.

## 3. Mesh generation and viewport loading

The original Gmsh batch generation and interactive Gmsh mesh-save paths already parse generated meshes asynchronously and route them through `loadMeshResult()` / `updateMeshTreeAndViewport()`. They now become visible automatically after the mesh arrives.

Both viewport implementations now select `Mesh only` when a valid mesh is loaded and asynchronously prepare the exterior surface. The CAD model remains available via the scene selector (`CAD only`, `Mesh only`, `CAD + Mesh`, `Hidden`). Mesh-only is the automatic mode to avoid z-fighting from drawing the coincident CAD hull and CFD surface simultaneously. Importing or removing CAD does not unexpectedly hide an already loaded mesh.

Successful OpenFOAM utilities that write or alter `constant/polyMesh` now trigger an automatic background import after process completion and after the five required polyMesh files (`points`, `faces`, `owner`, `neighbour`, `boundary`) are verified:

- `blockMesh`
- `snappyHexMesh`
- `extrudeMesh`
- `createPatch`
- `renumberMesh`
- `transformPoints`

`surfaceFeatureExtract` and `topoSet` do not trigger a volume-mesh reload because they do not write a new volume polyMesh. A guard prevents a new mesh utility (including the direct `blockMesh` action) from changing files while an automatic import is still reading them. A failing pre-launch utility does not leave a stale pending state, and unrelated errors do not clear a utility that is already running.

## 4. Existing functionality retained from the current archive

1. Persistent blank OpenFOAM case scaffold without requiring a pre-existing mesh.
2. Workbench Solution settings synchronization to native case dictionaries (`controlDict`, `fvSchemes`, `fvSolution`, and applicable parallel settings), with backups, scoped writes, and read-back support.
3. ShipMesher GUI integration, managed Python setup for installed CPython 3.10–3.13, CadQuery compatibility selection, asynchronous generator execution, hull STL export, meshing dictionaries, and project case registration.
4. Poiseuille GUI case-generation choices removed while analytical/reference regression tests remain.
5. The no-VTK `ResultsViewport::loadOpenFoamCase(...)` stub overload retained to cover the earlier linker symbol in an intentionally no-VTK build.
6. Existing CFD solvers, turbulence/temporal schemes, VOF/Eulerian support, monitoring, post-processing, and mesh workflows are carried forward; no solver numerical implementation was rewritten in this repair.

## 5. Validation performed in this environment

| Validation | Result |
|---|---|
| Clean Linux Release core C++ configure/build (`linux-core-release`) | Passed |
| Complete CTest suite | **69/69 passed** (68-test parallel batch and the 1 long runner integration test, run separately) |
| Large-mesh viewport structural checks | 31/31 passed |
| Generated-mesh viewport auto-load structural test | Passed |
| ShipMesher pytest suite | **9/9 passed** |
| ShipMesher Python bytecode compilation | Passed |
| ShipMesher CLI smoke run using bundled STEP, coarse preset | Passed; exported 944-triangle hull STL and generated block/snappy dictionaries |
| OpenFOAM runtime from this environment | Not run |

The ShipMesher smoke test validates STEP import, hull surface export, configuration, and dictionary generation only. It does not validate `blockMesh`, `snappyHexMesh`, mesh quality, or a CFD solve.

## 6. Windows validation boundary

This execution environment does not contain the target Windows MSVC 2022 toolchain, Qt 6.12 MSVC kit, or the user's Qt-enabled VTK 9.4 C++ SDK. Therefore I have **not** built or launched the Windows GUI here, and cannot claim the VTK viewport was runtime-verified on the target PC. The Qt-specific changes are covered by source-structure checks, while the actual Windows Qt/VTK compile and GUI launch still need to run on the user's machine.

From Visual Studio 2022 Developer PowerShell, at the extracted project root, run:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File ".\scripts\build-test-windows.ps1" -Parallel 2 -Launch
```

The script uses the documented Qt and VTK directories. It accepts the user's `vtk-config.cmake` in `C:\VTK\install\lib\cmake\vtk-9.4`, turns VTK **on**, rebuilds the `windows-msvc2022` preset, runs CTest, and launches the executable only after successful build/tests. There is no need to install another VTK version or delete the existing build cache first. If CMake gets past package discovery but reports Qt support or a missing VTK component, send that exact CMake diagnostic; it will be a new, specific SDK compatibility issue.
