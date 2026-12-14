# Milestone 10 — Verification record

**Date:** 2026-11-23  
**Status:** Portable implementation checks passed; native Windows and real Foundation 14 CFD acceptance pending.

## Builds

| Configuration | Toolchain | Scope | Result |
|---|---|---|---|
| Debug | GCC 14.2 / CMake 3.31.6 / Ninja | `linux-core-validation`, GUI disabled | 44/44 build steps completed |
| Release | GCC 14.2 / CMake 3.31.6 / Ninja | `linux-core-release`, GUI disabled | 44/44 build steps completed |

## CTest

| Configuration | Batch 1 | Batch 2 | Result |
|---|---:|---:|---|
| Debug | 36/36 | 1/1 staged runner mock | All registered tests passed |
| Release | 36/36 | 1/1 staged runner mock | All registered tests passed |

The staged runner integration test is intentionally isolated in batch 2. It passes directly and as an isolated CTest invocation; in this container, running it after all other tests in a single CTest process hung. The checked-in scripts use the repeatable two-batch invocation.

## M10 tests and preflight

- `tests/milestone10_benchmark_harness_test.py`: 12/12 passed.
- `tests/milestone10_runner_mock_integration_test.py`: passed; fake Foundation tools exercise staging, log creation, sample generation, CSV extraction, reference comparators and run audit.
- `scripts/validate_milestone10.py preflight --include-cylinder`: passed source checks for the three mandatory cases and optional cylinder case.
- `bash -n scripts/run-milestone10-foundation14.sh scripts/run-milestone10-dfg-cylinder.sh`: passed.
- Python `py_compile` of all new helper scripts and tests: passed.
- `git diff --check`: passed before final documentation/checkpoint update; rerun during packaging.

The runner mock uses synthetic output built from the references. It validates orchestration and comparator plumbing only. No live OpenFOAM run or CFD result is implied.

## Synthetic benchmarks

| Operation | Dataset | Debug | Release |
|---|---|---:|---:|
| Solver log parser | 400,000 synthetic lines / 28.5 MB | 28,631.07 lines/s | 87,437.26 lines/s |
| Visualization time-directory metadata scan | 1,000 directories × 40 scans | 438.03 scans/s | 1,217.05 scans/s |

These are parser/filesystem microbenchmarks only. They do not measure OpenFOAM solver runtime, VTK rendering, meshing performance or CFD accuracy.

## Actual CFD status

Not run in this environment. Required tools are absent: Windows/MSVC/Qt/VTK/OCCT, WSL2, OpenFOAM Foundation 14, Gmsh and ParaView. Therefore there are no real solver residuals, mesh-quality reports, sampled profiles or physical comparisons for M10. The benchmark definitions and comparators are ready, but their numerical outputs must be generated on the target machine.

## Required target-machine run order

1. Run `scripts/verify-milestone10.ps1` from VS2022 x64 Developer PowerShell with Qt/VTK/OCCT paths.
2. Run with `-RunBenchmarks` to execute the three mandatory Foundation 14 cases.
3. Review all `checkMesh` and `foamRun` logs and each profile comparison.
4. Run with `-RunDfgCylinder` after confirming WSL Gmsh is installed.
5. Complete the manual GUI checklist in `docs/MILESTONE_10_INTEGRATION_AND_VALIDATION.md`.
6. Repeat the benchmarks on refined meshes and preserve run artifacts before calling engineering validation accepted.
