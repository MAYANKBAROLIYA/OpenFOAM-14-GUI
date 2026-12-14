# M17.2 — Windows / WSL validation handoff

## Source baseline and target

- Baseline: uploaded `benchmarks(6).zip` (cumulative M17.1.1 source).
- Target directory: `C:\\CFDWorkbenchM17`.
- Target build: Windows 10/11 x64, MSVC 2022, Qt 6.12.0 MSVC 2022 64-bit, VTK 9.4.2, OpenCASCADE 7.9.3.
- Runtime: WSL2 Ubuntu 24.04, OpenFOAM Foundation 14.

## Installation

Extract the ZIP contents directly into `C:\\CFDWorkbenchM17`, replacing matching source files. The ZIP has no outer project folder. Back up the directory first. Do not extract the Linux `build/` directory; it is excluded from the release archive.

Build from a Visual Studio 2022 Developer PowerShell:

```powershell
cmake --preset windows-msvc2022 `
  -DCFDWORKBENCH_QT_ROOT="C:/Qt/6.12.0/msvc2022_64" `
  -DQt6_DIR="C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6" `
  -DCFDWORKBENCH_ENABLE_VTK=ON `
  -DCFDWORKBENCH_REQUIRE_VTK=ON `
  -DVTK_DIR="C:/VTK/install/lib/cmake/vtk-9.4"

cmake --build .\\build\\windows-msvc2022 --config Release --target CFDWorkbench --parallel 2

.\\build\\windows-msvc2022\\Release\\CFDWorkbench.exe
```

## Acceptance tests

Use a COPY of the existing cylinder project. Preserve the known working live monitoring and animation case as a regression reference.

### A. Mesh-stage extrusion

1. Open the planar 2D cylinder project and load its Gmsh mesh.
2. Open Mesh → Convert 2D Mesh to 3D Extruded Mesh.
3. Choose the extrusion thickness.
4. Confirm `mesh/OpenFOAM_2D_Extruded.msh` and `.openfoam_2d_extrusion.ini` exist under the project directory.
5. Confirm the original source mesh did not change.
6. Run Generate OpenFOAM Case. It must not ask for thickness or repeat the conversion.
7. Modify/re-import the source mesh and confirm case generation refuses stale extrusion metadata until conversion is repeated.

### B. Project Solution persistence and no duplicate settings

1. Configure `fvSchemes`, `fvSolution`, and `controlDict` through their individual Solution tree entries.
2. Configure monitors separately.
3. Save the project, close Workbench, reopen the project.
4. Generate a case.
5. Confirm the case-generation dialog contains only case name/output directory and read-only summaries. No second scheme, corrector, time-control, monitor, or mesh-extrusion controls should appear.
6. Compare `system/fvSchemes`, `system/fvSolution`, and `system/controlDict` with the saved settings.
7. Click each editor independently and confirm unrelated dialogs do not open.

### C. Native OpenFOAM file browser

1. Generate a case and open Solution → Native OpenFOAM Dictionaries & Fields → Browse / Create Native Case Files.
2. Confirm the complete case tree is browsable, including `0`, `constant`, `system`, and nested subdirectories.
3. Open a test dictionary, edit it, and save. Confirm backup and atomic save behavior.
4. Create a test dictionary such as `system/cfdworkbenchTestDict` and a nested directory/file.
5. Test invalid `../` and absolute paths; they must be rejected.
6. Edit `system/fvSchemes` in native mode and confirm the warning explains that regeneration may replace it with project settings.
7. **Native edits are case-local in M17.2. Preserve them before regenerating the case. A persistent project-level native overlay is a future improvement, not implemented here.**

### D. Parallel Processing

1. Click Solution → Parallel Processing (decomposeParDict).
2. Confirm it opens `system/decomposeParDict` through the native editor.
3. Create/save a Foundation 14-compatible dictionary and validate through the actual decomposer before attempting a parallel run.
4. The graphical decomposition-method wizard and parallel run orchestration are not part of M17.2.

### E. Regression checks

1. Run a short Foundation 14 transient cylinder case.
2. Confirm residuals and Cd/Cl/Cm continue updating while `foamRun` is running.
3. Confirm live visualization follows the latest completed field snapshot.
4. After completion, test Play, Pause, Previous, Next, and slider navigation.
5. Run OpenFOAM post-processing and confirm the main Workbench remains usable on success and failure.
6. Change one Solution setting and regenerate/rerun using a copy of the case. Confirm Workbench does not close unexpectedly.

## Test results already available

- Linux portable core Release build: passed.
- CTest: 53/53 passed.
- Qt GUI target: not built in the Linux test environment (`CFDWORKBENCH_BUILD_GUI=OFF`).
- No real Foundation 14 simulation or Windows GUI acceptance was performed here.
