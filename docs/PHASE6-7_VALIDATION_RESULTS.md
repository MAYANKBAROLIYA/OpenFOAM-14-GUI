# Phase 6–7 Validation Results

**Date:** 26 November 2026  
**Source:** M17.3 / CFD Workbench 0.8.0  
**Compiler:** GCC 14.2.0  
**CMake:** 3.31.x  
**Build system:** Ninja  
**GUI configuration:** `CFDWORKBENCH_BUILD_GUI=OFF`  
**CTest count:** 60

## 1. Build matrix

| Configuration | Configure | Build | GUI scope |
|---|---|---|---|
| Debug (`linux-core-validation`) | PASS | PASS | Qt GUI excluded |
| Release (`linux-core-release`) | PASS | PASS | Qt GUI excluded |

Incremental rebuild after the last source-level UI updates reported “no work to do” because those changed files are in `MainWindow`/VTK GUI sources which are deliberately excluded by the portable presets. This is **not** a compile result for those GUI files.

## 2. CTest matrix

| Configuration | Tests | Result |
|---|---:|---|
| Debug | 1–50 | 50/50 PASS |
| Debug | 51–52 | 2/2 PASS |
| Debug | 53 (`phase7_solver_wrapper_live_sync`) | 1/1 PASS, run separately |
| Debug | 54–59 | 6/6 PASS |
| Debug | 60 (`milestone10_runner_mock_integration`) | 1/1 PASS, run separately |
| **Debug total** | **60** | **60/60 PASS** |
| Release | 1–50 | 50/50 PASS |
| Release | 51–54 | 4/4 PASS |
| Release | 55 (`phase6_shared_workflow_regression`) | 1/1 PASS, run separately |
| Release | 56–59 | 4/4 PASS |
| Release | 60 (`milestone10_runner_mock_integration`) | 1/1 PASS, run separately |
| **Release total** | **60** | **60/60 PASS** |

The 60 tests cover the existing core and single-phase contracts, VOF and Eulerian generator/validation contracts, mesh extrusion, solver execution and process control, monitoring, post-processing, visualization metadata discovery, WSL wrapper contracts, and the new Phase 6 shared-workflow source guard.

## 3. Direct checks

| Check | Result | Scope |
|---|---|---|
| `tests/phase6_shared_workflow_regression_test.py` | PASS | Source contract only |
| `tests/multiphase_ui_integration_structure_test.py` | PASS | Source contract only |
| `tests/m17_3_windows_build_hotfix_structure_test.py` | PASS | Source contract only |
| `bash -n scripts/validate-vof-foundation14.sh` | PASS | Shell syntax only |
| `bash -n scripts/validate-eulerian-foundation14.sh` | PASS | Shell syntax only |
| `bash tests/test-eulerian-foundation14-validation-script.sh` | PASS | Mocked command/case script-flow test only |

The Eulerian script mock does not execute OpenFOAM; it uses synthetic `foamVersion`, `foamDictionary`, `checkMesh`, and `foamRun` commands.

## 4. Test logs

`docs/phase6-7-validation/` contains the captured batches:

- `debug_01_50.log`
- `debug_51_52.log`
- `debug_51_59.log` (earlier grouped attempt; may end at live-sync timeout)
- `debug_53.log` or live-sync output in prior run
- `debug_54_59.log`
- `debug_60.log`
- `release_01_50.log`
- `release_51_59.log` (earlier grouped attempt; may end before the final standalone checks)
- `release_51_54.log`
- `release_55.log`
- `release_56_59.log`
- `release_60.log`

A grouped command sometimes hit the execution harness limit while entering the live-sync/runner tests. The affected tests were then run individually and passed; the batch interruption is not counted as a passing test.

## 5. Not executed / not certified

This environment did not contain Windows/MSVC 2022, Qt 6.12, Qt-enabled VTK, WSL2 or OpenFOAM Foundation 14. Therefore the following remain target-machine acceptance tasks:

- Full Windows Qt GUI compilation/link and launch.
- VTK-enabled results renderer compilation and interactive display/animation.
- Visual confirmation of the model-selection dialog layout on Windows.
- Actual Gmsh extrusion-to-OpenFOAM conversion and `checkMesh` on the user's WSL installation.
- Actual VOF and Eulerian `foamRun` simulations.
- Alpha bounds and phase-volume conservation under solution, phase continuity, mesh/time-step sensitivity and reference benchmark comparisons.
- Actual ship free-surface/wave case validation.

Do not infer those results from the portable test matrix. See `docs/PHASE6-7_COMPLETION_HANDOFF.md` for exact target-machine acceptance steps and known limitations.
