# Multiphase development validation record

> Historical Phase 0–5/initial Phase 6 snapshot. Its earlier 58-test totals are superseded by `docs/PHASE6-7_VALIDATION_RESULTS.md`, which records the latest 60-test Phase 6–7 source tree.

**Date:** 2026-11-26  
**Source:** M17.3 / CFD Workbench 0.8.0, multiphase development tree  
**Compiler:** GCC 14.2  
**Build system:** CMake 3.31.6  
**Scope:** portable C++ core, generator contracts, project serialization, solver/monitor contracts, source integration, script flow and synthetic application-side benchmarks.

## Build configurations

| Configuration | CMake options | Result |
|---|---|---|
| Debug | `CFDWORKBENCH_BUILD_GUI=OFF`, `CFDWORKBENCH_ENABLE_OCCT=OFF` | Configure and build passed |
| Release | `CFDWORKBENCH_BUILD_GUI=OFF`, `CFDWORKBENCH_ENABLE_OCCT=OFF` | Configure and build passed |

The native Qt/VTK GUI is excluded from these portable builds. A successful core build is not evidence of a Windows GUI build.

## CTest matrix

| Build | Test indices | Count | Result |
|---|---:|---:|---|
| Debug | 1–20 | 20 | 20/20 passed |
| Debug | 21–40 | 20 | 20/20 passed |
| Debug | 41–51 | 11 | 11/11 passed |
| Debug | 52–58 | 7 | 7/7 passed |
| **Debug total** | **1–58** | **58** | **58/58 passed** |
| Release | 1–20 | 20 | 20/20 passed |
| Release | 21–40 | 20 | 20/20 passed |
| Release | 41–51 | 11 | 11/11 passed |
| Release | 52 | 1 | 1/1 passed |
| Release | 53–58 | 6 | 6/6 passed |
| **Release total** | **1–58** | **58** | **58/58 passed** |

The long live solver-wrapper synchronization and runner mock integration tests were run in separate bounded batches as needed. All final results above passed.

Additional checks:

- `bash -n scripts/validate-vof-foundation14.sh`: passed.
- `bash -n scripts/validate-eulerian-foundation14.sh`: passed.
- `tests/test-eulerian-foundation14-validation-script.sh`: passed using fake OpenFOAM commands and a synthetic case. This validates the script flow only; it is not a Foundation 14 solver test.
- `tests/multiphase_ui_integration_structure_test.py`: passed. This is a source-contract check, not a Qt/VTK compile or interactive GUI test.
- Existing single-phase generator, project compatibility, solver execution, process control, monitoring, mesh and post-processing tests remained in the 58-test matrix and passed.

Raw CTest batch logs are in this directory:

- `debug_1_20.log`, `debug_21_40.log`, `debug_41_51.log`, `debug_52_58.log`
- `release_1_20.log`, `release_21_40.log`, `release_41_51.log`, `release_52_52.log`, `release_53_58.log`

## Application-side performance benchmarks

These are synthetic microbenchmarks, not VOF/Eulerian CFD benchmarks and not measurements of VTK rendering.

| Benchmark | Build | Workload | Result |
|---|---|---|---|
| Visualization case-directory inspection | Debug | 500 synthetic time directories, 10 scans | 0.0118206 s; 845.98 scans/s |
| Visualization case-directory inspection | Release | 500 synthetic time directories, 10 scans | 0.00489842 s; 2,041.48 scans/s |
| Solver log parsing | Release | 400,000 synthetic log lines / 28.5 MB | 4.337 s; 92,229.31 lines/s; 6.57 MB/s |

The visualization fixture contained synthetic `p` and `U` fields. No multiphase simulation was run for these timings.

## Not run / not certified

This host does not contain Windows/MSVC, Qt 6 Widgets, the native VTK GUI runtime, WSL2, or OpenFOAM Foundation 14. Therefore the following results are **not available**:

- Windows GUI compilation, startup, interactive results view or animation playback.
- Foundation 14 parsing of generated VOF/Eulerian dictionaries on the target installation.
- Actual `gmshToFoam`, `checkMesh`, `foamRun` runs for VOF or Eulerian.
- Hydrostatic balance, dam-break/interface transport, alpha bounds under actual solution, VOF phase-volume conservation.
- Bubble-column/fluidised-bed benchmark, Eulerian phase continuity/mass conservation, mesh/time-step convergence or comparison errors.
- Target-machine single-phase regression against the user installation.
- Clean Windows/WSL friend/distribution installer validation.

Use `scripts/validate-vof-foundation14.sh` and `scripts/validate-eulerian-foundation14.sh` on the configured Foundation 14 target after generating and converting a representative case. Their success is a runtime smoke check; numerical benchmark acceptance still requires checking conservation, reference results and mesh/time-step sensitivity.
