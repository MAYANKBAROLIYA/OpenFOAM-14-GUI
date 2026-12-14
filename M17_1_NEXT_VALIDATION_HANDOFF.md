# CFD Workbench M17.1 — next validation handoff

## Source baseline and extraction

- Archive: `CFDWorkbench_0.8.0_M17.1_LiveResults_Animation_Corrective_Release.zip`
- Application version: `0.8.0` (corrective package label M17.1)
- Existing target project root: `C:\\CFDWorkbenchM17`
- This ZIP contains the project files at its root. Extract the ZIP **contents directly into `C:\\CFDWorkbenchM17`**, allowing matching source files to be overwritten. It does not create a second enclosing source folder.
- First close CFD Workbench and make a full backup of `C:\\CFDWorkbenchM17`. Do not delete the existing `build\\windows-msvc2022`, generated OpenFOAM projects or user case data.

## Target-machine build

Existing environment from the M17 handoff:

- Windows 10/11 x64
- Visual Studio 2022 / MSVC v143
- Qt 6.12.0: `C:\\Qt\\6.12.0\\msvc2022_64`
- VTK 9.4.2: `C:\\VTK\\install`
- OpenCASCADE 7.9.3
- WSL2 Ubuntu 24.04 with OpenFOAM Foundation 14

From PowerShell at `C:\\CFDWorkbenchM17`:

```powershell
cmake --preset windows-msvc2022 `
  -DCFDWORKBENCH_QT_ROOT="C:/Qt/6.12.0/msvc2022_64" `
  -DQt6_DIR="C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6" `
  -DCFDWORKBENCH_ENABLE_VTK=ON `
  -DCFDWORKBENCH_REQUIRE_VTK=ON `
  -DVTK_DIR="C:/VTK/install/lib/cmake/vtk-9.4"

cmake --build .\build\windows-msvc2022 --config Release --target CFDWorkbench --parallel 2

.\build\windows-msvc2022\Release\CFDWorkbench.exe
```

Do not build Debug against the installed Release Qt/VTK stack. The Linux portable build in this package deliberately disabled the GUI, so Windows target build/startup remains a required acceptance test.

## Required target-machine acceptance tests

### A. Project configuration and persistence

1. Open a copy of an existing CFD Workbench project.
2. Before generating a case, click `Solution > fvSchemes` in the Simulation Tree. Confirm the dialog contains only the `fvSchemes` editor, not Solution or Monitor pages.
3. Change a scheme, click Apply, close, reopen the project, and reopen `fvSchemes`. Confirm the value is retained.
4. Click `fvSolution` / Solution controls and confirm only the Solution editor appears.
5. Click Monitor Manager / Reference Values and confirm only the Monitor editor appears.
6. Generate an OpenFOAM case and inspect `system/fvSchemes`, `system/fvSolution`, `system/controlDict` and Workbench monitor function objects. Confirm the project values were written without a second setup wizard.

### B. Live Cd / Cl / Cm on a whitespace path

1. Use a case under a directory whose path contains spaces, similar to the existing `OneDrive\\Documents\\CFDWorkbenchProjects\\cylinder test` path.
2. Confirm the Monitor Manager uses the actual force patch name (for the reported mesh, `CYLLINDER`), coefficient reference density/velocity/length/area, drag/lift directions and moment axis.
3. Use a short validation run with a suitable `writeInterval` so multiple output samples are written during the test.
4. While `foamRun` is still active, inspect the original case's `postProcessing` directory. New force coefficient `.dat` rows should arrive before solver exit.
5. Confirm Cd, Cl and Cm monitoring graphs/table update while the solver runs. Check that output rows are not duplicated or lost after the final sync.
6. If files update but GUI plots do not, capture the original case's `.dat` file and the Workbench console; investigate the reader/parser path next. Do not change the force formula without evidence.

### C. Live fields and Animation workspace

1. Start a transient case with at least two output time directories.
2. Select Animation before or during the run and confirm the tab remains accessible.
3. During the run, confirm the displayed fields correspond to the latest complete written time; the status should report the completed time while the next time step is being calculated.
4. Do not expect a new field image on every inner/outer solver iteration. A new visual field appears when OpenFOAM completes a write interval and publishes a complete time directory.
5. After the run, test Previous, Play, Pause, Next and manual slider selection. Confirm each updates the same ResultsViewport and visible time label.

### D. Post-processing

1. Run `Run OpenFOAM Post-process` on the same case.
2. Inspect `system/cfdworkbenchPostProcessingDict`; confirm it contains no `cfdwReadFields` / `type readFields;` entry.
3. Confirm the utility no longer reports `Unknown function type readFields` and that failure messages do not close or disable the main Workbench window.

### E. CAD / mesh standard views

In Geometry/Mesh, test Isometric, Front (−Y), Back (+Y), Left (+X), Right (−X), Top (+Z) and Bottom (−Z), plus Fit/Isometric. Confirm the XYZ triad is visible and view changes work for imported CAD and generated mesh.

## Files/components changed in M17.1

- `src/backends/openfoam/wsl_utils.cpp`
- `src/backends/openfoam/post_processing.cpp`
- `src/backends/openfoam/lid_driven_cavity_case_generator.cpp`
- `src/app/main_window.cpp`
- `src/ui/post_processing_widgets.cpp` and `.h`
- `src/ui/viewport_placeholder.cpp` and `.h`
- `CMakeLists.txt`
- relevant M9/M10/M17 tests, new `scripts/test-wsl-solver-live-sync.py`, M9 docs and manifests

## Validation evidence and limitations

See `M17_1_CORRECTIVE_RELEASE_NOTES.md`.

Portable Release core build passed. All 52 CTest tests passed across three bounded batches. The production WSL Bash wrapper passed syntax and a fake-solver live-sync integration simulation on a whitespace path.

Not run here: Windows GUI build/runtime, real WSL2/FOAM Foundation 14 case run, actual coefficient data, interactive VTK/playback or real `foamPostProcess`. Do not label those as passed until checked on the user's Windows machine.
