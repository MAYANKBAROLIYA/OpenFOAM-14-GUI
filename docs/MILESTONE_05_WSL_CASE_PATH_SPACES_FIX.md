# CFD Workbench M5 — OpenFOAM WSL Case Paths Containing Spaces

**Date:** 22 November 2026  
**Application:** CFD Workbench 0.8.0  
**Source branch retained:** `milestone-5-3d-openfoam-case-generation`  
**Source baseline HEAD retained:** `5bc8e00`  
**Scope:** Targeted M5 conversion and checkMesh working-directory fix. Existing project worktree changes are preserved.

## 1. Observed failure

The user's real Windows/WSL run successfully:

1. Read the original Gmsh 4.x MSH file.
2. Converted it to ASCII MSH 2.2 with Gmsh 4.12.1.

Foundation 14 then aborted in `gmshToFoam` with:

```text
fileName::stripInvalid() called for invalid fileName
/mnt/c/Users/MAYANKBAROLIYA/OneDrive/Documents/CFDWorkbenchProjects/test3/case/OpenFOAM14_3D
... gmshToFoam ... Aborted (core dumped)
```

The intended WSL case path contains the Windows account-name space (`MAYANK BAROLIYA`). The OpenFOAM process was being launched with its current working directory beneath `/mnt/c/...` and Foundation 14 rejected that path while normalizing its `fileName`.

This occurs before `gmshToFoam` imports the mesh. Therefore exit code 134 in this log is not evidence of a bad mesh or a `checkMesh` quality failure.

## 2. Minimal implementation change

OpenFOAM Foundation 14 commands for generated M5 cases now execute from a short, space-free temporary directory on the WSL Linux filesystem (`/tmp`). The original Windows/OneDrive project location remains the persistent case location.

### Initial conversion

The generated `system/cfdw-convert-gmsh-to-foam.sh` now:

1. Resolves the original case root and source mesh while Bash is still at the original path; shell quoting preserves the space.
2. Creates a private `/tmp/cfdw-m5-convert.XXXXXX/case` staging directory.
3. Copies the case's `system` dictionaries/manifests and preserved `constant/geometry` source assets into staging.
4. Changes directory into the space-free staging case before running Gmsh, `gmshToFoam`, `foamDictionary` or `checkMesh`.
5. Converts the staged source to ASCII MSH 2.2, confirms its format and physical names, imports it, applies configured wall/symmetry patch types, verifies the required polyMesh files/cellZones, and runs full topology/geometry `checkMesh`.
6. Only after the checkMesh process exits successfully, prepares the converted MSH2 file and polyMesh beside the persistent case and switches the validated polyMesh into place.
7. Uses rollback handling if the deploy step fails. A failed conversion or checkMesh does not replace an existing accepted polyMesh.
8. Leaves the original MSH 4.1 source untouched and removes the temporary WSL staging directory.

The script retains the complete delimited `checkMesh` output and does not suppress mesh-quality warnings. A zero process status is not presented as proof that every quality metric passed.

### CheckMesh on an already converted M5 case

A generated M5 case also receives `system/cfdw-check-mesh.sh`. The GUI uses this helper when the converted polyMesh already exists. It stages the case's `system` and `constant` directories beneath `/tmp`, runs `checkMesh -allTopology -allGeometry` there, delimits the assessment output and cleans the staging directory. This avoids reintroducing the original path-with-spaces failure on a subsequent standalone Check Mesh action.

Non-M5 / legacy OpenFOAM cases without this helper retain the pre-existing direct `checkMesh` execution path.

## 3. Files changed specifically for this follow-up

- `src/backends/openfoam/three_d_case_generator.cpp`
  - Stage the conversion under `/tmp` and transactionally commit validated outputs.
  - Generate the standalone M5 checkMesh staging helper.
  - Validate both generated helper scripts.
- `src/ui/openfoam_panel.cpp`
  - Route generated M5 cases with the helper through staged checkMesh.
  - Preserve the legacy direct path for non-M5 cases.
- `tests/milestone5_conversion_script_mock_test.py`
  - Deliberately use a temporary case path containing spaces.
  - Verify OpenFOAM mocks execute with a `/tmp` working directory without spaces.
  - Verify source MSH preservation, patch mapping, successful commit, warning retention, failure propagation and rollback.
  - Exercise the already-converted standalone checkMesh helper against a case path containing spaces.
- `tests/milestone5_check_mesh_workflow_structure_test.py`
- `tests/milestone5_3d_case_generation_structure_test.py`
- `tests/three_d_case_generator_tests.cpp`
- `docs/MILESTONE_05_WSL_CASE_PATH_SPACES_FIX.md`

No numerical solver, CAD importer, Gmsh mesh parser, engineering model, FEM module, legacy 2D workflow or unrelated GUI feature was rewritten for this fix.

## 4. Verification

Executed on the available Linux validation host with GCC 14.2 and Ninja:

| Verification | Result |
|---|---:|
| Debug core configure/build | Passed |
| Debug CTest | **31/31 passed** |
| Release core configure/build | Passed |
| Release CTest | **31/31 passed** |
| `git diff --check` | Passed |
| Conversion mock with a case path containing spaces | Passed |
| Standalone checkMesh mock with a case path containing spaces | Passed |

The shell mock exercises the generated scripts and command working directories, but it is not a substitute for the real Foundation 14 runtime.

## 5. Validation boundary and Windows acceptance procedure

The portable Linux builds use `CFDWORKBENCH_BUILD_GUI=OFF`; this host does not have the user's MSVC/Qt/OpenCASCADE Windows installation or their WSL2 OpenFOAM Foundation 14 installation. Therefore this follow-up has **not** been natively compiled on the user's Windows machine and has **not** yet been proven against real `gmshToFoam` / `checkMesh` in that WSL installation.

On Windows:

1. Keep the existing working folder and recovery backup untouched; extract this source archive into a separate test folder.
2. Configure and build with the existing `windows-msvc2022` preset and the installed OCCT 7.9.3 config path.
3. Run the full Windows Debug CTest suite.
4. Launch the application and open the project containing the path with spaces.
5. Regenerate the M5 OpenFOAM case using the updated generator so the new `cfdw-convert-gmsh-to-foam.sh` and `cfdw-check-mesh.sh` are written into that case.
6. Run the Check Mesh action. Verify the output says it is using the `/tmp/cfdw-m5-convert...` staging location, that `gmshToFoam` completes, and that `checkMesh` output is shown.
7. Confirm the original MSH 4.1 is unchanged and `constant/polyMesh` is committed only after successful `checkMesh`.
8. If checkMesh reports quality warnings, retain and review them; do not suppress the known small-determinant diagnostic or call it harmless without engineering review.

M5 must not be marked fully accepted and M6 must not begin until this real Windows/WSL Foundation 14 acceptance has completed.

## Follow-up: Windows-hosted CTest regression-fixture portability

The first Windows CTest run after the space-path patch reported one failure in
`milestone5_conversion_script_mock`: the mock did not emit its simulated
quality-warning output. This was isolated to the test harness control mechanism,
which used environment variables to signal the mocked `checkMesh` process.
The production conversion/checkMesh scripts were not implicated.

The mock now uses marker files placed under `system/`, which is copied into the
Linux `/tmp` staging case by the actual helper. This makes warning and failure
scenarios deterministic across POSIX and Windows-hosted Bash/CTest, while still
exercising the real generated shell script. The marker files are test-only and
are not part of generated CFD cases.

Validation after this adjustment: the M5 conversion shell mock passes directly,
and the complete Linux core validation suite passes 31/31. The user's Windows
run should be repeated with `ctest --preset windows-debug` to confirm the
Windows-hosted suite now passes. Native WSL OpenFOAM Foundation 14 conversion
remains a separate acceptance test.
