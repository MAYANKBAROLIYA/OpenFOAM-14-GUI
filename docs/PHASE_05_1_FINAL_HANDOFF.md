# CFD Workbench 0.8.0 — Phase 5.1 Independent CAD Geometry Foundation

**Checkpoint:** 0.8.0, carried-over Phase 5.1 engineering correction on the Phase 7 baseline
**Status:** Source implementation and portable regression validation complete. Native Windows + OCCT C++/GUI acceptance is still required.

## What this checkpoint changes

This checkpoint replaces the failed Gmsh-temporary-MSH CAD-preview approach with a distinct OpenCASCADE (OCCT) CAD subsystem. It preserves the existing Phase 0–7 source baseline, the Phase 7 WSL/OpenFOAM command path, and the OpenFOAM panel scrolling correction present in the supplied source archive.

### Architecture boundary

```text
STEP / IGES / BREP / STL
        |
        v
OpenCASCADE CAD readers -> retained TopoDS_Shape / BREP
        |
        +-> OCCT BRep tessellation (display-only geometry)
        |       |
        |       v
        |   CAD vertices / triangles / edge polylines / face IDs
        |       |
        |       v
        |   interactive CAD viewport
        |
        +-> native BREP remains available for later geometry operations

Explicit Generate Gmsh Mesh action
        |
        v
Gmsh executable -> ASCII MSH 2.2/4.x -> existing mesh_io reader -> CFD mesh

Separate existing path: OpenFOAM constant/polyMesh -> mesh_io reader -> CFD mesh
```

**CAD import does not locate, require, or launch Gmsh.** It does not create an MSH file and does not call the mesh reader. The OCCT triangulation is for drawing only and is not a CFD volume mesh. Gmsh remains a separately invoked meshing adapter. Future blockMesh/snappyHexMesh adapters are not included in this checkpoint.

## Source changes

### New CAD service

- `src/geometry/cad_geometry.h/.cpp` provides a Qt-independent CAD interface.
- STEP/STP uses `STEPControl_Reader`.
- IGES/IGS uses `IGESControl_Reader`.
- BREP uses `BRepTools::Read`.
- STL uses `StlAPI_Reader` (faceted surface geometry; not analytic BREP).
- The imported OCCT `TopoDS_Shape` is retained behind an opaque native handle.
- `BRepMesh_IncrementalMesh` creates display tessellation; face IDs are retained on display triangles and edge polylines are exposed.
- Bounds and face/edge/body/solid/shell counts are calculated.
- If OCCT is not linked, import returns an explicit missing-dependency error. There is no Gmsh fallback.

### Main window and viewport

- `MainWindow::importGeometry()` calls only `importCadGeometry()`; it does not locate `gmsh.exe`, launch `QProcess`, create temporary MSH, or call `readGmsh()`.
- `Generate Gmsh Mesh` is a separate explicit action and owns Gmsh process invocation. `.geo` files are treated as Gmsh meshing scripts, not CAD geometry.
- CAD and CFD mesh are held as separate objects. Importing new CAD clears the stale active mesh; subsequently loading/generating a mesh does not discard the CAD model.
- The viewport supports CAD shaded, wireframe and shaded-with-edges modes, camera orbit, pan, wheel zoom, fit-to-view, context-menu display selection and triangle-based face picking/highlighting.
- Simulation Tree exposes CAD body/face nodes; Properties exposes source, kernel/topology and selected-face details.

### CMake / dependency handling

- `CFDWORKBENCH_ENABLE_OCCT` defaults ON; `find_package(OpenCASCADE CONFIG QUIET)` discovers a development installation.
- An OCCT-enabled build links the OCCT libraries and defines `CFDWORKBENCH_WITH_OCCT=1`.
- Windows runtime DLL deployment can use `OpenCASCADE_BINARY_DIR` or the explicit `CFDWORKBENCH_OCCT_BIN_DIR` cache path.
- Without OCCT development files the rest of the application/core can still build, but STEP/IGES/BREP/STL import is disabled and reports why.
- The Gmsh executable bundled with or installed beside the user's machine is not a substitute for OCCT C++ headers, import libraries and runtime DLLs.

### Existing functionality preserved

- Gmsh MSH 2.2 and 4.x ASCII mesh reader.
- OpenFOAM ASCII `constant/polyMesh` reader and boundary patch handling.
- Gmsh explicit mesh-generation and `gmshToFoam` conversion integration.
- OpenFOAM Foundation 14 / WSL2 process integration and Phase 7 `foamRun` execution/control code.
- Existing phase tests and project GUI source structure.
- Qt AUTOMOC and OpenFOAM Integration dock scroll-area correction from the latest supplied baseline.

## Verification performed in this environment

| Verification | Result |
|---|---:|
| GNU C++ Debug portable core build | Passed |
| Debug CTest suite | 16/16 passed |
| Release CTest suite | 16/16 passed |
| Clang 17 CTest suite | 16/16 passed |
| AddressSanitizer + UndefinedBehaviorSanitizer CTest suite | 16/16 passed |
| CAD architecture source-contract checks | 17/17 passed |
| Phase 5 mesh integration source checks | 13/13 passed |
| Existing mesh I/O contract | Passed (35 checks) |
| Existing Phase 7 solver/process tests | Passed |
| Python OCP 7.9 STEP fixture import/tessellation | Passed: 1 root, 1 solid, 6 faces, 12 display triangles; bounds approximately 1 × 2 × 3 |
| Python OCP 7.9 IGES fixture import/tessellation | Passed: 1 root, 6 displayable faces, 12 display triangles; bounds approximately 1 × 2 × 3 |

The IGES fixture transfers as a six-face surface compound, not a sewn shell/solid. That is a valid displayable IGES surface result; this test does not claim solid topology for the IGES fixture. The Python OCP test uses the native OCCT 7.9 runtime and verifies the included files, but it does not compile the Workbench C++ OCCT service.

## Validation limitations — do not overstate these

This build environment does **not** contain OCCT C++ headers/libraries, Qt 6 MSVC, Visual Studio/MSVC or the user's Windows Gmsh installation. Therefore:

1. The `CFDWORKBENCH_WITH_OCCT=1` C++ branch has not been compiled here.
2. The Windows Qt GUI has not been rebuilt or launched from this checkpoint.
3. The GUI STEP/IGES import and viewport acceptance have not yet been performed on the user's computer.
4. No claim is made that the OCCT-enabled Windows application is already runtime-validated.

The current viewport uses a Qt `QPainter` 3D projection renderer, not the originally planned custom OpenGL VBO/shader renderer. It provides the specified first-stage interactions, but GPU rendering/performance for large assemblies remains future work. CAD/body face IDs are session-level topology indices; robust persistent IDs, named selections, face-to-generated-mesh-boundary association and `.cfdw` serialization are also future engineering work. CAD import currently runs synchronously on the UI thread.

## Windows build requirements

Install a complete OpenCASCADE **C++ development** package for Windows x64 compatible with the project's MSVC 2022 v143 toolset. It must include:

- `OpenCASCADEConfig.cmake`
- OCCT headers
- matching `.lib` import libraries
- matching runtime `.dll` files

Official OCCT downloads: https://dev.opencascade.org/release
Official OCCT documentation: https://www.occt3d.com/dev/doc/overview/html/index.html

The official OCCT documentation lists Visual Studio 2022 x64 among supported Windows configurations. Use a package built for a compatible MSVC toolset/architecture; do not point CMake at Gmsh's private runtime DLL folder.

Example configure/build from `C:\CFDWorkbench\CFDWorkbench` (adjust paths to the installed package layout):

```powershell
cmake --preset windows-msvc2022 `
  -DCFDWORKBENCH_QT_ROOT="C:/Qt/6.12.0/msvc2022_64" `
  -DOpenCASCADE_DIR="C:/path/to/occt/cmake" `
  -DCFDWORKBENCH_OCCT_BIN_DIR="C:/path/to/occt/bin"

cmake --build --preset windows-debug --parallel 4
ctest --preset windows-debug
```

Check configure output for `OpenCASCADE CAD kernel: enabled` and the correct include, library and runtime directories. The executable must be able to load the OCCT DLLs. Continue using `windeployqt --debug --compiler-runtime` for the Qt Debug runtime deployment where required.

## Required Windows acceptance sequence

1. Confirm CMake detects OCCT and the app builds under MSVC 2022 x64.
2. Run `cfdworkbench_cad_geometry_tests` with OCCT enabled; both included fixtures must import, retain a native shape and generate display triangles.
3. Temporarily make Gmsh unavailable (or ensure it is not selected/on PATH); import `tests/fixtures/cad_unit_box.step`. It must display without Gmsh being installed, located or launched.
4. Repeat with `tests/fixtures/cad_unit_box.iges`. Expect a displayable six-face model; do not require the fixture to be sewn into a solid.
5. Check shaded/wireframe modes, orbit, pan, zoom, fit-to-view and face selection/highlighting.
6. Only after CAD is visible, explicitly invoke Generate Gmsh Mesh and verify mesh generation/import as a separate operation.
7. Recheck Gmsh MSH 2.2/4.1 import, OpenFOAM polyMesh import, WSL/OpenFOAM 14 detection and `foamRun -help`.

Do not mark Phase 5.1 native Windows runtime acceptance complete until these steps are run and logged.
