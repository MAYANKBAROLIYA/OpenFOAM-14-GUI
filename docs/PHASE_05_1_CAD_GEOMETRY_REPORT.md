# Phase 5.1 — Independent CAD Geometry Foundation

**Application checkpoint:** 0.8.0 (carried-over Phase 5.1 engineering correction)
**Purpose:** Replace the incomplete filename/Gmsh-preview approach with a native CAD service whose import and display are independent of meshing.

## 1. Requirements and architecture

The user requirement is explicit: importing CAD must not require a mesher executable, must not create an MSH file, and must show the model before any CFD mesh exists. Geometry and mesh remain separate objects. They are used together only in a later meshing/association workflow.

```text
CAD file -> OpenCASCADE reader -> retained TopoDS_Shape
                         |-> BREP triangulation -> display geometry -> viewport

Generate Mesh action -> selected mesher (Gmsh in current GUI) -> MSH -> mesh_io -> CFD mesh
```

## 2. Implemented source changes

- Added `src/geometry/cad_geometry.h/.cpp`, a Qt-independent CAD import service.
- STEP/STP uses `STEPControl_Reader`; IGES/IGS uses `IGESControl_Reader`; BREP uses `BRepTools::Read`; STL uses `StlAPI_Reader`.
- The original native shape is retained via an opaque `CadGeometryNative` shared object. Display data contains vertices, triangle indices with OCCT face IDs, sampled edge polylines, face names/counts, solid/shell/body counts and bounding box.
- OCCT `BRepMesh_IncrementalMesh` generates only a graphics tessellation. Relative deflection is used by default to scale across mm/m geometry. It is not exported or parsed as Gmsh MSH.
- `MainWindow::importGeometry()` calls the CAD service synchronously and never locates or launches Gmsh. When OCCT is not linked, it reports the missing native dependency and explicitly does not fall back to Gmsh.
- `Generate Gmsh Mesh` remains a separate user action and owns the Gmsh `QProcess`. Gmsh `.geo` is kept as a meshing script, not a CAD model.
- The existing mesh reader (`src/mesh/mesh_io.*`) and MSH 2.2/4.x / OpenFOAM polyMesh contracts remain independent.
- Extended the existing central viewport with shaded, wireframe, shaded-with-edges, orbit, pan, zoom, fit-to-view, context-menu display options and triangle face selection/highlighting.
- Extended the Simulation Tree with CAD body/face nodes and Properties with CAD source, kernel version, topology counts, face ID, display-triangle count and bounds.
- CMake detects `OpenCASCADEConfig.cmake`, links OCCT libraries, exposes `CFDWORKBENCH_WITH_OCCT`, auto-detects `OpenCASCADE_BINARY_DIR` for Windows runtime DLL deployment and provides an explicit `CFDWORKBENCH_OCCT_BIN_DIR` override.
- Added unit fixtures `tests/fixtures/cad_unit_box.step` and `cad_unit_box.iges`, a CAD geometry contract test, and a source-level architecture test that rejects Gmsh process/mesh-parser dependencies in CAD import.

## 3. Verification performed here

| Check | Result |
|---|---|
| Linux core Debug build (GUI intentionally OFF) | Passed |
| Linux core Debug CTest | 16/16 passed |
| Linux core Release CTest | 16/16 passed |
| Clang 17 core CTest | 16/16 passed |
| AddressSanitizer + UndefinedBehaviorSanitizer CTest | 16/16 passed |
| CAD architecture source contract checks | 17/17 passed |
| Phase 5 mesh integration source checks | 13/13 passed |
| CAD architecture source checks | Passed in CTest |
| CAD contract test with OCCT disabled | Passed; verifies explicit and actionable missing-kernel error |
| Existing Gmsh 2.2 / 4.1 parser contracts | Passed |
| Existing OpenFOAM polyMesh parser contracts | Passed |
| Python OCP 7.9 STEP fixture read + root transfer | Passed; one solid, six faces; tessellation generated |
| Python OCP 7.9 IGES fixture read + root transfer | Passed; six displayable faces and tessellation generated (fixture transfers as a surface compound, not a sewn shell/solid) |

The Python OCP validation is an independent native OCCT 7.9 runtime check of the supplied fixture files. The STEP fixture transfers as one solid with six faces and display triangles. The IGES fixture transfers as a six-face surface compound (not a sewn shell/solid) and also produces display triangles. It does not compile the C++ CAD service.

## 4. Not verified / known limitations

- The Linux container does not have OCCT C++ development headers/libraries or Qt6/MSVC. The `CFDWORKBENCH_WITH_OCCT=1` C++ branch and the Windows Qt GUI were not compiled in this environment. Configure a Windows build with an OCCT package compatible with MSVC 2022 v143 x64 and run the included `cad_geometry_contract` test there.
- The current interactive 3D view is QPainter-projected, not the originally selected custom OpenGL VBO/shader renderer. It provides shaded/wireframe display and interaction, but large CAD assembly performance may require a dedicated OpenGL renderer.
- Body/face tree nodes are a first-stage topology browser. Stable persistent IDs, assembly hierarchy, face-to-generated-boundary-element mapping, named selections and project serialization are future work.
- The CAD import call currently runs synchronously on the UI thread; very large assemblies may temporarily block the window. A cancellable background import worker is a future performance improvement.
- OCCT is required to enable STEP/IGES/BREP/STL. The build can still run without it, but CAD import then reports the dependency as unavailable.
- Gmsh must be launched separately for meshing. If Gmsh lacks OpenCASCADE support, it may reject STEP/IGES at mesh-generation time even though CFD Workbench successfully imported and displayed those formats through OCCT. This is a Gmsh build capability, not a CAD import dependency.
- Geometry source and mesh are not serialized in `.cfdw` yet; they are session-scoped.

## 5. Windows configuration and acceptance

Use an OCCT package built for Windows x64 and the MSVC v143 toolset. Official OCCT downloads/documentation:

- https://dev.opencascade.org/release
- https://dev.opencascade.org/doc/overview/html/index.html

Configure from the project root (replace paths with the actual package layout):

```powershell
cmake --preset windows-msvc2022 `
  -DCFDWORKBENCH_QT_ROOT="C:/Qt/6.12.0/msvc2022_64" `
  -DOpenCASCADE_DIR="C:/path/to/occt/cmake" `
  -DCFDWORKBENCH_OCCT_BIN_DIR="C:/path/to/occt/bin"
cmake --build --preset windows-debug --parallel 4
ctest --preset windows-debug
```

Acceptance steps:

1. Confirm CMake reports `OpenCASCADE CAD kernel: enabled` and the intended include/library/runtime locations.
2. Build the Debug app and verify that OCCT DLLs are next to `CFDWorkbench.exe`.
3. Run `cfdworkbench_cad_geometry_tests`; expected to read both `cad_unit_box.step` and `cad_unit_box.iges`, validate topology, tessellate and retain native shapes.
4. Launch the GUI. Import STEP while Gmsh is absent from PATH and no Gmsh executable has been selected. The geometry must display and the console must state that no mesher was launched.
5. Repeat with IGES.
6. Only after CAD is visible, explicitly select Generate Gmsh Mesh, choose Gmsh and produce/import a mesh. Existing MSH 2.2/4.x and OpenFOAM mesh tests must remain green.
7. Re-run the OpenFOAM detection and `foamRun -help` smoke test to confirm Phase 7 integration remains intact.

Do not mark the OCCT-enabled Windows runtime acceptance complete until these steps are recorded.
