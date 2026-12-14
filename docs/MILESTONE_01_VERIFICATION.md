# CFD Workbench — Milestone 1 Verification Report

**Date:** 22 November 2026  
**Source branch:** `milestone-1-workbench-shell`  
**Application version:** `0.8.0`  
**Verification scope:** Milestone 0 + Milestone 1 portable source/core checkpoint

## 1. Test matrix

| Configuration | Compiler | Build | CTest result |
|---|---|---:|---:|
| Debug | GCC 14.2 | Passed | **22/22 passed** |
| Release | GCC 14.2 | Passed | **22/22 passed** |
| Debug + ASan + UBSan | GCC 14.2 | Passed | **22/22 passed** |
| Debug | Clang 17 | Passed | **22/22 passed** |

AddressSanitizer/UndefinedBehaviorSanitizer were enabled with `-fsanitize=address,undefined -fno-omit-frame-pointer`. `ASAN_OPTIONS=detect_leaks=0` was used for this environment; therefore this is an address/undefined-behavior instrumented test run, not a LeakSanitizer result.

The direct `cfdworkbench_core_tests` executable reported **125 core contract checks passed**.

## 2. CTest coverage

| Test | What it covers |
|---|---|
| `core_contract` | Project creation/open/save/recovery, legacy format compatibility, workspace metadata, asset copying and path security, OpenFOAM helper/configuration contracts |
| `phase1_source_structure` | Main application source structure |
| `phase2_project_structure` | Project store structure and project format |
| `phase3_openfoam_structure` | WSL/OpenFOAM integration source contract |
| `phase4_case_generator_structure` | Case generator structure |
| `phase4_reference_case_structure` | Analytical reference case source contract |
| `phase5_mesh_integration_structure` | Mesh import and integration source contract |
| `phase6_physics_configuration_structure` | Physics configuration source contract |
| `phase7_solver_execution_structure` | Solver execution and UI integration source contract |
| `phase8_solver_monitoring_structure` | Monitoring integration source contract |
| `phase9_embedded_visualization_structure` | Visualization-inspector/VTK source contract |
| `milestone0_consolidation_structure` | Milestone 0 integration guard |
| `milestone1_workbench_structure` | Tree/property/project-workspace source integration guard |
| `cad_geometry_architecture` | CAD architecture contract |
| `phase4_poiseuille_analytic_reference` | Analytical reference profile contract |
| `cad_geometry_contract` | CAD portable contract executable |
| `mesh_io_contract` | Mesh I/O parser and statistics tests |
| `physics_configuration_contract` | Foundation 14 physics configuration tests |
| `solver_execution_contract` | Solver case preflight and argument tests |
| `solver_monitoring_contract` | Residual/continuity/postProcessing parser tests |
| `visualization_case_contract` | Time-directory and field-inspection tests |
| `phase7_solver_process_control` | Bounded fake-process stop/exit test |

The source-structure checks inspect expected GUI wiring and build registration; they do not run a Qt GUI.

## 3. Milestone 1 workspace asset tests

The core test suite executes the real Qt-independent filesystem service and verifies:

- external geometry file copied into the project `geometry/` folder;
- relative reference generation and canonical resolution;
- re-import of an already project-local asset does not create a duplicate;
- same-named external geometry receives a unique suffix instead of overwriting;
- OpenFOAM `polyMesh` directory and contents copied recursively;
- saved project-relative directory reference resolves correctly;
- `../` traversal rejected;
- Windows `..\\` traversal rejected on POSIX;
- drive-relative `C:...` reference rejected;
- unsupported destination folder rejected;
- directory assets containing symlinks rejected (the symlink fixture ran successfully on this host).

The project store also verifies:

- optional workspace keys round-trip;
- save rejects unsafe references before writing;
- a legacy `.cfdw` version-1 file with no workspace keys still opens;
- malformed saved paths do not escape the project root.

## 4. Known build warnings / dependency status

CMake reports that OpenCASCADE was not found in the portable environment. As designed, the portable build defines native CAD support as disabled. This is not a test failure; it means STEP/IGES/BREP/STL native import is not built or validated here.

The Linux portable presets explicitly set `CFDWORKBENCH_BUILD_GUI=OFF`. Qt 6 was not installed in this environment. As a result, the Qt translation units are not compiled by these runs. Windows/MSVC/Qt and OCCT-enabled builds remain required.

## 5. Not tested / not claimed

- Windows MSVC 2022 / Qt 6.12 Debug or Release desktop build.
- GUI runtime, screenshot or human interaction check of tree menus, Properties actions, theme or project save/reopen.
- Native OCCT-enabled CAD import/geometry restoration.
- Gmsh process invocation or actual 3D volume mesh generation.
- Foundation 14 `checkMesh`, `foamRun` or a real CFD simulation.
- Qt/VTK integration or actual pressure/velocity field rendering.
- Transient result playback or export.
- CFD accuracy or benchmark validation.

## 6. Target-machine acceptance sequence

On the user's existing Windows machine, from the extracted repository root:

```powershell
cmake --preset windows-msvc2022
cmake --build --preset windows-debug --parallel 4
ctest --preset windows-debug
```

Then launch:

```powershell
.\build\windows-msvc2022\Debug\CFDWorkbench.exe
```

Verify at minimum:

1. New project creation, save and reopen.
2. Project Properties action.
3. Tree selection updates Properties.
4. Right-click project, geometry, mesh, physics, solution and results items; confirm contextual actions are relevant and disabled actions explain why.
5. Double-click folders expands/collapses without opening dialogs; double-click supported leaf nodes launches the corresponding action.
6. Dark theme is neutral black/charcoal/grey; Light theme remains readable.
7. Import a Gmsh mesh and confirm the mesh appears; save/close/reopen and confirm the project restores the mesh.
8. With compatible OCCT installed, import a STEP fixture and save/reopen to confirm geometry restoration.
9. Confirm backend detection, monitoring docks and project state do not regress.

Do not proceed to claim full Milestone 1 acceptance until this Windows runtime sequence has been performed. The source package is ready for that test, but the current report does not claim it has already happened.
