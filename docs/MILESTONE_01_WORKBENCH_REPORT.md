# CFD Workbench — Milestone 1 Workbench Shell and Project Workflow Report

**Date:** 22 November 2026  
**Base checkpoint:** Milestone 0 consolidated source (`a104e83`)  
**Working branch:** `milestone-1-workbench-shell`  
**Application version:** `0.8.0` (retained; this is an integration checkpoint, not a product-version release)

## 1. Objective

Milestone 1 builds on the Milestone 0 consolidated source. Its goal is to make the current Qt workbench shell navigable and action-oriented, connect the Simulation Tree to the Properties panel, and make the project remember the supported geometry, mesh and case references across save/open operations.

This milestone does not claim that every future engineering editor exists. Unsupported objects are identified as unavailable instead of being represented as completed engineering functions.

## 2. Simulation Tree and Properties workflow

The MainWindow now wires these interactions:

- Selecting a tree item updates the Properties title, description and property table.
- The Properties panel exposes a primary action for supported object types, using the same QAction paths as the menus/toolbars.
- Right-clicking supported tree nodes opens a contextual menu with the actions relevant to that object or its monitoring dock.
- Double-clicking a leaf node invokes its supported action. Double-clicking a folder remains reserved for normal expand/collapse, avoiding accidental dialogs when users navigate the tree.
- Supported actions include project create/edit, CAD import/replace, Gmsh mesh import, Gmsh generation, `checkMesh`, physics setup, case generation, simulation run/stop and monitoring dock activation.
- Tree tooltips expose current object status, including loaded geometry/mesh, patch counts, physics state, backend readiness and solver state.
- Cell zones, numerical schemes, solution controls, initialization, VTK pressure/velocity rendering and animation remain explicitly unavailable. Their status and Properties descriptions do not claim these editors/renderers are implemented.

The existing CAD-aware viewport, monitoring docks and OpenFOAM process integration are preserved. The VTK renderer is still not substituted for the CAD viewport because the two viewport APIs have not yet been unified.

## 3. Project workspace persistence

### 3.1 Optional `.cfdw` version-1 metadata

The existing format version remains `1`. The following fields are optional additions:

| Key | Meaning |
|---|---|
| `geometry_asset` | Project-relative CAD source or Gmsh `.geo` script path |
| `geometry_kind` | `cad` or `gmsh-script` |
| `mesh_asset` | Project-relative Gmsh `.msh` file or OpenFOAM `polyMesh` directory |
| `mesh_kind` | `gmsh22`, `gmsh41` or `openfoam-polyMesh` |
| `physics_case` | Project-relative case where physics configuration was applied |
| `active_case` | Project-relative selected/generated simulation case |
| `physics_summary` | Human-readable fluid/model summary |

Existing v1 files without these keys open with empty workspace references. A direct regression fixture verifies this backward compatibility.

### 3.2 Qt-independent asset service

Filesystem operations live in `src/core/workspace_assets.*`, not in MainWindow. The public operations:

- copy selected external file/directory assets into the standard `geometry/` or `mesh/` project subdirectories;
- avoid overwriting an existing same-named asset by selecting a numbered suffix;
- avoid re-copying an asset already inside the project;
- produce portable generic-separator relative references;
- resolve a saved reference only after canonical path-containment validation;
- reject parent/dot path components, absolute paths, Windows backslashes and drive/alternate-stream syntax;
- reject symbolic links in directory assets, preventing the project from capturing references to external content through a copied directory.

The GUI persists CAD, Gmsh source, Gmsh mesh and OpenFOAM polyMesh references. On project reopen it restores available CAD/mesh inputs through the existing import/read services. It restores case references only after verifying that the canonical directory remains inside the project and exists.

The project store validates path metadata before serializing and after parsing. The workspace asset service independently validates references at resolution time, so a malformed or tampered project file cannot rely only on lexical path checks.

## 4. Defects found and corrected during Milestone 1

1. **Unverified GUI helper defect:** source review found an undefined project-root variable in the initial MainWindow-local asset-copy implementation. The code was replaced with the tested `core::copyWorkspaceAssetIntoProject` service; the invalid identifier is no longer present.
2. **Cross-platform traversal:** lexical project-reference checks originally depended on the host path parser. Explicit backslash and drive syntax rejection now covers Windows-style paths even when tests execute on POSIX.
3. **Case restore trust boundary:** physics/active case references are now canonicalized through the project asset resolver before they are used as a restored path. Missing or escaped paths are reported and not accepted as project references.
4. **Directory asset symlinks:** recursive directory copies now reject symlink entries rather than silently bringing external file links into a portable project.
5. **Double-click navigation:** folders expand/collapse; only leaf items launch their supported action.
6. **Unsupported tree entries:** Cell Zones, numerical schemes, solution controls, initialization and transient result features display explicit availability status. No false editor or renderer is claimed.
7. **Project format compatibility:** the workspace fields are optional, and the version-1 legacy fixture confirms older projects still open.

## 5. Files changed

- `src/app/main_window.cpp`, `src/app/main_window.h` — interaction wiring, Properties actions, dynamic tree state, project asset copy/restore orchestration and path-safe case restoration.
- `src/ui/properties_panel.cpp`, `src/ui/properties_panel.h` — reusable Properties primary-action button.
- `src/ui/simulation_tree_widget.cpp`, `src/ui/simulation_tree_widget.h` — per-node status storage/tooltips.
- `src/core/project_store.cpp`, `src/core/project_store.h` — optional workspace metadata serialization, backward-compatible parsing and path validation.
- `src/core/workspace_assets.cpp`, `src/core/workspace_assets.h` — Qt-independent project asset copy/reference/restore service.
- `src/main.cpp` — extended GUI startup contract for Properties navigation/action availability.
- `cmake/ProjectSettings.cmake` — workspace asset service in the core target.
- `CMakeLists.txt`, `tests/core_tests.cpp`, `tests/milestone1_workbench_structure_test.py` — Milestone 1 CTest registration and regression coverage.
- `README.md`, `docs/PROJECT_FORMAT.md`, `docs/HANDOFF_CURRENT.md` and this report — updated project documentation and continuation handoff.

## 6. Acceptance and limitations

### Passed in the available portable environment

- Qt-independent core compiles with GCC 14.2 Debug and Release, Clang 17 Debug, and GCC AddressSanitizer + UndefinedBehaviorSanitizer Debug.
- The complete portable CTest suite passes 22/22 in each configuration.
- Direct core contract test reports 125 checks passed.
- The Milestone 1 source-structure test verifies the expected Qt signal/action wiring and integration registration, but it is explicitly a source-structure test, not a substitute for GUI compilation or interaction.

### Not yet accepted

The available execution environment has no Qt 6 SDK, no Windows/MSVC toolchain and no OpenCASCADE C++ development package. Consequently:

- native Qt/MSVC Debug and Release builds have not been run here;
- the desktop application has not been launched or visually inspected here;
- context menus, double-clicks, Properties updates and tree navigation need runtime acceptance on Windows;
- OCCT-enabled CAD import/reopen has not been runtime-tested;
- VTK field rendering, WSL2/Foundation 14 process execution and a real CFD simulation are outside this milestone's validation evidence.

Do not call the entire Milestone 1 closed until the native Windows build and GUI interaction check pass. The portable core and the project asset service are tested; the Qt call sites remain source-checked pending target-machine acceptance.

## 7. Next milestone

Milestone 2 should begin with native Windows build/runtime acceptance of this branch, then complete CAD geometry behavior: compatible MSVC v143 OpenCASCADE linkage, STEP/IGES/BREP/STL import, body/face selection and highlighting, project save/reopen, and error handling for large/invalid CAD inputs. Once the CAD workflow is accepted, proceed to complete 3D volume meshing and the unified CAD/mesh/results viewport.
