# CFD Workbench 0.8.0 — M17.3 Benchmark-Functionality / Native-Architecture Release

## Release intent

M17.3 is built from the user-designated `benchmarks(8).zip` end-to-end benchmark baseline. The newer architecture archive (`.zip(4)`) was used as a reference for the project-level configuration editors, native case browser, and Simulation Tree structure; its broken mesh-to-case handoff was not retained.

The benchmark solver, monitoring, post-processing, and result-visualization implementation remains the base. Key benchmark files confirmed byte-identical in this release include:

- `src/backends/openfoam/solver_execution.cpp`
- `src/backends/openfoam/solver_monitoring.cpp`
- `src/backends/openfoam/post_processing.cpp`
- `src/ui/solver_monitoring_widgets.cpp`
- `src/ui/post_processing_widgets.cpp`
- `src/ui/results_viewport_vtk.cpp`

The integration/UI changes are limited to the MainWindow and Simulation Tree workflows, project simulation-configuration storage, case generation/refresh behavior, native dictionary editing, and the OpenFOAM panel's mesh conversion handoff.

## 1. Mesh and case-generation workflow

### Mesh-stage 2D extrusion

For a planar Gmsh mesh, `Mesh -> Convert 2D Mesh to 3D Extruded Mesh`:

- prompts for extrusion thickness;
- writes `mesh/OpenFOAM_2D_Extruded.msh` inside the project;
- writes `mesh/.openfoam_2d_extrusion.ini` with the original source path, size, modification time, thickness, and the converted engineering-model serialization;
- leaves the original planar mesh unchanged.

Case generation checks the saved extrusion metadata and refuses to use it if the source mesh changed. It does not ask for extrusion thickness again and does not repeat extrusion.

### Foundation 14 polyMesh conversion

The generated imported-mesh case contains the original staged Gmsh source, patch/cell-zone manifests, and a case-local conversion helper. This is intentional: Foundation 14 `gmshToFoam` creates the actual native `constant/polyMesh` files.

The Mesh tree exposes `Convert Gmsh -> OpenFOAM polyMesh`. In addition, `Run Calculation` now checks for the complete native mesh (`points`, `faces`, `owner`, `neighbour`, `boundary`, and for M5 cases the physical `cellZones`). If missing, it automatically starts the case-local conversion helper and `checkMesh`, validates patch names/types and cell zones, and resumes the pending solver run only after those checks pass. Failed or inconclusive conversion/checkMesh results do not launch the solver. The helper stages under a space-free WSL `/tmp` directory so Windows project paths containing spaces can be handled.

This addresses the regression where a generated case contained `constant/geometry/source.msh` but no `constant/polyMesh/boundary`, then Run Calculation failed during preflight.

## 2. Case-generation dialog

`Generate OpenFOAM Case` now consumes the saved Mesh, Physics, Solution, and Monitoring configuration. The dialog is limited to case identity/output selection and read-only summaries; it no longer asks for a second set of time-step, discretization, corrector, or extrusion settings.

When refreshing an already generated managed case, the application asks for confirmation and explains what will be regenerated and what can be preserved.

## 3. Native OpenFOAM dictionary ownership

Each structured project editor has a distinct native dictionary scope:

| Workbench editor | Native OpenFOAM destination | Responsibility |
|---|---|---|
| controlDict | `system/controlDict` | `solver`, `startFrom`, `startTime`, `stopAt`, `endTime`, `deltaT`, `writeControl`, `writeInterval`, output format/precision, `runTimeModifiable`, adaptive time controls, and the runtime `functions` dictionary |
| fvSchemes | `system/fvSchemes` | `ddtSchemes`, `gradSchemes`, `divSchemes`, `laplacianSchemes`, `interpolationSchemes`, `snGradSchemes`, and related entries |
| fvSolution | `system/fvSolution` | `solvers`, linear-solver tolerance/`relTol`/`maxIter`, `pFinal`, `UFinal`, SIMPLE/PISO/PIMPLE controls, residual controls, and relaxation factors |
| Parallel Processing | `system/decomposeParDict` | Native domain decomposition configuration |
| Physics / materials | `constant/` and `0/` | Physical properties, momentum transport model, model-dependent fields, and field boundary conditions |
| Monitors | `system/controlDict` -> `functions {}` | Force/forceCoeffs, residual/flow/pressure monitors, and custom runtime function objects |

The Workbench `Monitors` category is a UI organization, not an invented OpenFOAM case directory. OpenFOAM function objects are written under `functions {}` in `system/controlDict`. A real optional `system/functions/` directory is created in generated cases for user-managed include fragments; the UI explicitly distinguishes those fragments from the actual `controlDict/functions` entries.

## 4. Native case browser and raw editor

The recursive native case browser:

- enumerates existing case directories and files dynamically, including dot-prefixed files;
- allows users to open/edit text dictionaries and field files;
- creates new native files and directories at relative paths within the case;
- rejects path traversal/absolute paths and skips symbolic links;
- protects Workbench internal marker/backup metadata from accidental editing;
- uses the existing atomic-save and backup dictionary editor;
- warns before native edits to dictionaries that are also generated from project settings.

The browser is intentionally not restricted to a predefined list such as `fvSchemes` and `fvSolution`; additional Foundation dictionaries, solver-specific dictionaries, and user-defined entries can be created and edited directly.

### Case-refresh preservation policy

When regenerating a recognized Workbench case:

- non-colliding user-created dictionaries/files/directories are preserved;
- `system/functions/` include fragments are preserved;
- additional initial fields are preserved unless they are generated turbulence fields no longer applicable to the selected model;
- numeric time directories, `postProcessing`, processor directories, and `constant/polyMesh` are preserved only when the source mesh bytes and the Workbench patch/cell-zone manifests are unchanged;
- if the mesh/patch/cell-zone contract changes, the old `polyMesh` and mesh-dependent results are invalidated;
- generated, project-managed dictionary paths are refreshed from saved project settings. Native edits to those managed dictionaries are case-local and may be replaced on regeneration; the UI warns before this operation and native saves create backups.

The regression tests exercise both same-mesh preservation and changed-source-mesh invalidation.

## 5. Existing workflow retained

The benchmark implementation of the following components was retained unchanged:

- WSL/OpenFOAM solver execution backend;
- solver monitoring and progress parsing;
- post-processing and live force coefficient readers;
- residual/force/mass-flow monitoring widgets;
- result viewport and animation/playback widget implementation.

The new MainWindow workflow keeps live-result and solver components connected to the existing implementation rather than replacing their calculation or display code.

## 6. What is and is not implemented

Implemented in this release:

- Mesh-stage 2D extrusion and saved-mesh freshness checks;
- generated MSH-to-Foundation-14-polyMesh conversion helper;
- Run Calculation auto-conversion and validation before solver launch for generated M5 cases;
- independent project-level `controlDict`, `fvSchemes`, `fvSolution`, Monitors, and `decomposeParDict` configuration pages;
- full recursive native case file/directory browser and raw dictionary text editor;
- optional `system/functions/` include directory plus native `controlDict/functions` monitoring;
- managed-case refresh confirmation and preservation/invalidation policy.

Not implemented/claimed by M17.3:

- VOF solver or VOF-specific GUI;
- Eulerian multiphase solver or phase-interaction models;
- full Parallel Processing orchestration (`decomposePar -> foamRun -parallel -> reconstructPar`). This release persists and edits `decomposeParDict`; the execution lifecycle remains a subsequent implementation task;
- an exhaustive context-filtered dropdown catalogue of every Foundation 14 scheme. The structured selectors provide common entries and the raw native editor is the unrestricted route for any valid installed Foundation 14 scheme;
- project-level merge/round-trip of arbitrary native edits to Workbench-managed dictionaries. Those edits apply to the current case and are guarded by warnings/backups before regeneration.

## 7. Validation performed in this environment

- Portable Release CMake configure: passed.
- Portable Release C++ core build: passed (GCC 14.2, GUI disabled).
- CTest: 53/53 passed. Tests were run as 26 + 26 + 1 because the final mock-runner integration is more reliable when run separately. The final isolated test passed.
- Generated M5 conversion helper mock test: passed; generated helper Bash syntax validation passed.
- WSL solver-wrapper Bash syntax and live-sync mock tests: passed.
- New regeneration tests: verified that non-colliding custom native files and optional function includes survive same-mesh refresh; time outputs, `postProcessing`, and `polyMesh` are invalidated when the source mesh changes.
- C++ lexical scan of changed GUI translation units: no unterminated ordinary string/character literals detected.

Not performed in this environment:

- native Windows MSVC/Qt/VTK/OCCT GUI compilation or interactive launch;
- actual Foundation 14 Gmsh conversion/checkMesh on the target WSL distribution;
- real CFD solver run or live GUI acceptance on Windows/WSL.

The above limits are important: this is a portable-tested source release, not a fully target-machine-validated Windows binary release.
