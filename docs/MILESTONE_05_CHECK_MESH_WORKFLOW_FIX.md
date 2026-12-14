# CFD Workbench — M5 Check Mesh Workflow Integration

**Prepared:** 22 November 2026  
**Application version:** 0.8.0  
**Source branch:** `milestone-5-3d-openfoam-case-generation`  
**Source HEAD:** `5bc8e00` — `Align M5 handoff with verified Foundation 14 output`  
**Scope:** Integrate and test the Check Mesh workflow fix on the uploaded M5 source tree while preserving the existing M5 working-tree changes.

## 1. Source identity and comparison result

The uploaded `RELEASE_METADATA (2).zip` is the M5 source snapshot. Its embedded `RELEASE_METADATA.txt` was stale and described an M3 checkpoint, but the actual repository state showed:

- Git branch: `milestone-5-3d-openfoam-case-generation`.
- HEAD: `5bc8e00`.
- Parent M5 implementation commit: `4a37ed5`.
- M4 and M3 history/tags are present.
- M5 case generation, Foundation 14 dictionaries, conversion helper, M5 tests and M5 documentation are present.

The source tree also contained uncommitted worktree changes, including changes to `src/backends/openfoam/three_d_case_generator.cpp` and `tests/milestone5_conversion_script_mock_test.py`. The Check Mesh patch passed `git apply --check` against this exact extracted tree. It was then applied in a disposable copy. The two overlapping files retained the original M5 working-tree edits; the new Check Mesh changes were added around them. Other pre-existing modified/untracked source files were retained unchanged.

No change was made to the user's Windows filesystem or to the existing recovery backup. This archive is a merged candidate derived from the uploaded M5 ZIP.

## 2. Root cause

`MainWindow::checkOpenFoamMesh()` previously accepted the selected directory and called `OpenFoamPanel::checkMesh()` directly. The panel converted the path to WSL form and invoked `checkMesh`, without verifying that the selected directory was an OpenFOAM case root or that its mesh had been converted.

The M5 Gmsh-to-OpenFOAM conversion was a separate action. Consequently, the GUI could invoke `checkMesh` when `constant/polyMesh` did not exist or when the user selected the project `mesh/` folder instead of the case root. The `foamRun -help` action is separate from the Check Mesh call chain in this source; Check Mesh itself does not launch `foamRun`.

## 3. Integrated behaviour

The Check Mesh action now:

1. Requires a case root containing a non-empty `system/controlDict`.
2. Identifies an M5 generated case using the Workbench marker, source MSH mesh, conversion script and model metadata.
3. Runs `ThreeDCaseGenerator::validateGeneratedCase()` for the identified M5 case before starting WSL work.
4. Checks that `constant/polyMesh` contains non-empty `points`, `faces`, `owner`, `neighbour` and `boundary`; M5 cases must also contain `cellZones`.
5. If an M5 case is not yet converted, runs its existing conversion script first. That script converts the preserved Gmsh MSH 4.1 source to a separate ASCII MSH 2.2 file, runs `gmshToFoam`, applies configured polyPatch types, verifies cellZones and then runs checkMesh.
6. If an M5 case already has a complete polyMesh, runs its generated `system/cfdw-check-mesh.sh`, which stages the case under a space-free WSL `/tmp` directory before `checkMesh`. Non-M5/legacy cases without this helper retain the original direct `checkMesh -allTopology -allGeometry` path.
7. If a non-M5 case has no complete polyMesh, stops and tells the user to convert the mesh first; it does not run checkMesh against an empty folder.
8. Logs the selected Windows path and converted WSL path.

The original Gmsh 4.1 source is not overwritten. Conversion uses the existing rollback handling for process failures.

## 4. Result classification

The new portable `assessCheckMeshOutput()` classifies the process and output into:

- `passed`: normal exit, zero status, explicit `Mesh OK` marker;
- `completed with warnings`: normal zero exit with recognized quality diagnostics, including `Cells with small determinant` or `Failed N mesh checks`;
- `failed`: abnormal termination, non-zero process exit or a fatal OpenFOAM error;
- `inconclusive`: zero exit without an accepted success or quality-warning marker.

Zero exit alone does not establish success. The M5 conversion helper delimits the checkMesh output so the GUI assesses the relevant command output. Quality warnings are retained and shown, not suppressed. A failed conversion/check process retains the existing rollback behaviour.

## 5. Changed files from this integration

- `CMakeLists.txt`
- `src/app/main_window.cpp`
- `src/backends/openfoam/solver_execution.h`
- `src/backends/openfoam/solver_execution.cpp`
- `src/backends/openfoam/three_d_case_generator.cpp`
- `src/ui/openfoam_panel.h`
- `src/ui/openfoam_panel.cpp`
- `tests/core_tests.cpp`
- `tests/solver_execution_tests.cpp`
- `tests/three_d_case_generator_tests.cpp`
- `tests/milestone5_conversion_script_mock_test.py`
- `tests/milestone5_check_mesh_workflow_structure_test.py` (new)
- `docs/MILESTONE_05_CHECK_MESH_WORKFLOW_FIX.md`
- `docs/handoffs/MILESTONE_05_CHECK_MESH_FIX_HANDOFF.md`
- `RELEASE_METADATA.txt` (corrected to identify the M5 source and integration state)

No numerical solver, CAD algorithm, Gmsh mesh parser, FEM Workbench or legacy 2D case generator was rewritten as part of this fix.

## 6. Integration and regression tests

Executed on the merged disposable source copy using GCC 14.2:

| Verification | Result |
|---|---:|
| Debug core build | Passed |
| Debug CTest | **31/31 passed** |
| Release core build | Passed |
| Release CTest | **31/31 passed** |
| Check Mesh workflow structure test | **19/19 checks passed** |
| Conversion shell mock | Passed |

The conversion mock exercises clean `Mesh OK`, retained mesh-quality warnings, physical patch mapping, unchanged source MSH file and rollback after a failing checkMesh process. C++ tests also exercise usage-only zero-exit output, fatal OpenFOAM output, warning output, clean output and non-zero process status. The WSL argument tests include the OneDrive path containing the space in `MAYANK BAROLIYA`.

## 7. Validation still pending

The Linux validation presets deliberately use `CFDWORKBENCH_BUILD_GUI=OFF`. The host did not provide Qt 6, MSVC/Windows, WSL2, Gmsh or OpenFOAM Foundation 14; OpenCASCADE was not found either. Thus the following have **not** been validated by this integration run:

- Native Windows/MSVC Debug and Release GUI builds.
- Launching and using the modified GUI on Windows 11.
- Real Gmsh MSH 4.1 to MSH 2.2 conversion through the GUI.
- Real Foundation 14 `gmshToFoam`, `foamDictionary` and `checkMesh` execution through WSL2.
- Real output classification for the user's case and path under OneDrive.
- Independent engineering acceptance of mesh-quality warnings.

The previously observed 72-cell small-determinant diagnostic remains a separate mesh-quality concern. This integration does not change its threshold or suppress it, and does not call it harmless.

## 8. Windows acceptance procedure

First create a fresh recovery copy of the actual active project. Do not modify the existing validated backup.

From **Windows CMD**:

```bat
robocopy C:\CFDWorkbench_M5_Test C:\CFDWorkbench_M5_CheckMesh_Recovery /E /XD build .git
```

Extract this integrated source ZIP to a separate directory and test it there first. Configure/build using the project's installed Windows toolchain, or use its existing configured build tree if appropriate:

```bat
cmake --build --preset windows-debug --parallel 4
ctest --test-dir build\windows-msvc2022 -C Debug --output-on-failure

cmake --build --preset windows-release --parallel 4
ctest --test-dir build\windows-msvc2022 -C Release --output-on-failure
```

Launch CFD Workbench, open the existing M5 project, and select **Mesh → Run OpenFOAM checkMesh…**. Select the case root containing `system/controlDict`, not the project's `mesh/` directory. Test both an unconverted M5 case and an already converted M5 case. Save the full OpenFOAM Integration output and confirm:

- conversion happens before checkMesh when polyMesh is absent;
- direct full checkMesh runs when polyMesh is complete;
- the original `constant/geometry/source.msh` is unchanged;
- configured patch names/types and physical cell zones are retained;
- the Windows and WSL paths preserve spaces;
- quality warnings, including the known determinant warning if reproduced, remain visible.

## 9. Milestone status

**Status: portable-tested M5 integration candidate; native Windows/WSL acceptance pending.** Do not call M5 fully accepted until the actual GUI-generated mesh is converted and checked through the Windows GUI using OpenFOAM Foundation 14. After M5 acceptance, continue with the original roadmap at M6 — solver execution.

## Final package hardening (22 November 2026)

Following the first Windows clean-extraction test, this package additionally fixes the build/runtime setup problems exposed by that test:

- Auto-discovery of the installed OpenCASCADE 7.9.3 CMake package on the user's documented Windows path, while respecting an explicitly configured valid `OpenCASCADE_DIR`.
- OCCT runtime DLL path supplied to the CAD geometry CTest.
- Qt and OCCT runtime paths plus the offscreen Qt platform plugin directory supplied to the Qt startup smoke test.
- Optional `windeployqt` post-build deployment beside the GUI executable when the utility exists in the Qt kit.
- Restored the uploaded baseline commit/tag fields in `RELEASE_METADATA.txt`, keeping the M5 branch/tag as the current integration identity.

After these changes, fresh Linux portable Debug and Release builds each passed all 31 CTest tests. The final Windows runtime/test changes still require a rerun on the user's Windows/MSVC/Qt/OCCT host, followed by the real WSL2 Foundation 14 GUI Check Mesh acceptance run.


## 9. Follow-up: Foundation 14 abort on a OneDrive case path containing spaces

After the dialog/closed-domain follow-up, the user's live run showed that Gmsh exported ASCII MSH 2.2 successfully, but Foundation 14 `gmshToFoam` aborted inside `fileName::stripInvalid()` when its working directory was under `/mnt/c/Users/MAYANK BAROLIYA/...`. This is a path/current-working-directory failure before mesh import, not a mesh-quality result.

The latest source now runs all OpenFOAM commands for generated M5 conversions from a Linux-native `/tmp/cfdw-m5-convert.XXXXXX/case` staging directory. It copies the required system files and geometry source into staging, performs conversion, patch-type assignment and checkMesh there, and only then commits the validated polyMesh and MSH2 file into the original case. The original MSH 4.1 is unchanged and an existing polyMesh is protected by rollback. A second generated helper stages an already-converted M5 case under `/tmp` for subsequent checkMesh runs. Legacy non-M5 cases retain direct execution.

The path-with-spaces conversion mock and standalone checkMesh mock passed. Latest GCC 14.2 core CTest: Debug **31/31** and Release **31/31**; `git diff --check` passed. Native Windows/WSL Foundation 14 execution is still pending. See `docs/MILESTONE_05_WSL_CASE_PATH_SPACES_FIX.md` for implementation and target-machine acceptance steps.
