# CFDWorkbench — project-first case workflow update

Release date: 4 December 2026  
Source baseline: `benchmarks(20261204-180550).zip`

## What changed

### 1. One Gmsh case-generation entry point

The **Generate OpenFOAM Case** action no longer asks the user to choose between creating a blank scaffold and generating a case from the loaded Gmsh mesh. The action now routes automatically using the loaded mesh dimension and the saved project physics model.

- **2D Gmsh:** retains the explicit Mesh → Convert 2D Mesh to 3D Extruded Mesh step. The case generator consumes the saved extruded 3D Gmsh mesh and its saved engineering-model metadata; it does not silently extrude again.
- **3D Gmsh:** uses the loaded volume mesh directly.
- **Single-phase, VOF and Eulerian:** retain their existing dedicated generator implementations. The VOF and Eulerian paths do not fall back to the single-phase generator.
- Both 2D- and 3D-Gmsh routes default to the common project case directory `case/OpenFOAM14`. Users can still select a different output directory in the case dialog.
- After case generation, Gmsh-to-OpenFOAM conversion remains an explicit mesh operation. It stages/converts the mesh to `constant/polyMesh` and retains the existing `checkMesh` validation path.
- When no mesh is loaded, the action now explains that a mesh is required and points to mesh import or the CAD/ShipMesher route. It no longer falls through into the dormant sample-channel case generator.

### 2. Project settings are saved before Gmsh case generation

Runtime controls, `fvSchemes`, `fvSolution`, monitoring references/function objects and parallel/decomposition settings remain in project metadata before a case exists. The case-generation preflight opens the project settings editor when these settings have not yet been saved, including for an older project with a generated case reference but no serialized project settings.

The saved engineering model remains mesh-bound and is configured before case generation. Existing 2D extrusion validation, 3D mesh validation, boundary-patch checks, multiphase validation and generator-specific preflights remain in place.

### 3. Native OpenFOAM files are authoritative after generation

Project-level settings are no longer automatically applied to an already-generated case when opening the project settings editor. After a generated case is active, Physics, numerical-scheme and project dictionary actions route to the Native OpenFOAM Case Files browser/editor. The dedicated FV Solution editor remains available for structured editing of the active native `system/fvSolution`.

An explicit case regeneration still uses the saved project configuration and warns that generated dictionaries and initial fields can be replaced. Ordinary project-setting edits do not silently overwrite native dictionary edits.

Legacy blank scaffolds remain supported for compatibility with older projects and conversion tools, but the Generate OpenFOAM Case action no longer offers to create a new blank scaffold.

### 4. CAD / ShipMesher workflow remains distinct

The CAD-first ShipMesher workflow is retained as a separate meshing route because `blockMeshDict`, `snappyHexMeshDict` and the hull surface are needed to produce the mesh before a final CFD polyMesh exists. It now collects and saves project-level runtime/scheme/solution/monitor/parallel settings before starting ShipMesher and uses the shared `case/OpenFOAM14` default root (with a numbered sibling when that location is occupied). The generated workspace is initialized once; native files are authoritative afterward.

### 5. Physics and FV Solution dialog sizing

- The Physics model-selection dialog now uses the display hosting the main window, applies screen-aware minimum and maximum dimensions, and centers itself within the usable display area.
- The project-level OpenFOAM settings dialog has the same screen-aware sizing behavior.
- The FV Solution dialog uses the screen hosting its parent window, constrains itself to the available work area, and centers itself there.
- The FV Solution graphical controls are inside a vertical scroll area. The 22-column per-field solver table also has horizontal scrolling; the complete native dictionary tab is retained.

## Validation performed

### Passed

- Fresh Linux core configuration with CMake/Ninja: passed.
- Fresh Linux core compilation: passed (63 build steps; GUI disabled).
- Full CTest suite from the clean build: **71/71 tests passed**.
- The new `project_first_case_workflow_structure` test passed. It checks the project-first lifecycle, common Gmsh case root, preserved 2D extrusion, retained 3D/VOF/Eulerian generators, post-generation Gmsh conversion, native-case authority, ShipMesher preflight and responsive dialog layout.
- Existing Gmsh, mesh extrusion, single-phase, VOF, Eulerian, project-settings, dictionary, solver-wrapper, monitoring and post-processing contract tests passed.

### Not verified in this environment

- The Linux build used `CFDWORKBENCH_BUILD_GUI=OFF`. It does **not** compile the modified Qt `MainWindow` or Qt dialog sources.
- No Windows MSVC 2022 + Qt 6.12 + VTK 9.4 GUI build or interactive GUI acceptance run was available here. The screen-layout fixes therefore have source-level checks, not visual confirmation on the user's Windows display.
- OpenCASCADE was not installed in the Linux build environment, so native CAD import was disabled for that build.
- OpenFOAM Foundation 14 / WSL was not available. No actual `gmshToFoam`, `blockMesh`, `snappyHexMesh`, `checkMesh` or CFD solver run was performed.

The 71 passing tests validate the core contracts and source-structure regressions; they do not replace the Windows GUI and Foundation 14 runtime checks above.
