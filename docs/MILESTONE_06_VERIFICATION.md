# Milestone 6 — Verification Record

## Build environment used for this package

- Linux x86-64 container, GCC 14.2, CMake/Ninja.
- GUI disabled by the portable core-validation presets.
- OpenCASCADE, Qt 6/MSVC, WSL2 and OpenFOAM Foundation 14 are not installed in this validation environment.

## Tests executed — final source snapshot

Both presets were freshly configured and built after the final source changes. The full Debug and Release suites each passed **32/32 CTest tests**.

| Check | Purpose | Expected acceptance |
|---|---|---|
| `cmake --build --preset linux-core-validation --parallel 4` | Fresh/updated Debug core build | Build succeeds |
| `ctest --preset linux-core-validation --output-on-failure` | Full Debug regression suite | All tests pass |
| `cmake --build --preset linux-core-release --parallel 4` | Release core build | Build succeeds |
| `ctest --preset linux-core-release --output-on-failure` | Full Release regression suite | All tests pass |
| `bash -n scripts/test-solver-process-control.sh scripts/validate-phase7-solver.sh` | Shell syntax | Passed; no syntax errors |
| `bash scripts/test-solver-process-control.sh` | Functional fake-foamRun test from a space-containing case path | Passes both SIGTERM and SIGKILL paths; copies time/postProcessing outputs back; preserves source MSH and log |
| `python3 scripts/test-wsl-solver-wrapper-syntax.py` | Extracts the actual C++ production wrapper and runs `bash -n` | Passes |
| `python3 tests/phase7_solver_execution_structure_test.py` | Solver wiring and source contract | Passes |
| `git diff --check` | Whitespace/conflict marker hygiene | Clean |

## Validation scope

Portable tests validate the M6 code paths and process protocol, including mock Linux execution of the exact staging behavior. They do not emulate all Windows process semantics or Foundation 14 internal path handling. The following are therefore **not claimed as completed** by this package:

1. Current-source Debug and Release builds using the user's Windows MSVC 2022 + Qt 6.12 + OpenCASCADE 7.9.3 toolchain.
2. Launching the packaged GUI on Windows and checking CAD, STEP, Gmsh/MSH 4.1, the legacy 2D workflow and FEM UI after the M6 changes.
3. A live WSL2 Ubuntu 24.04 / OpenFOAM Foundation 14 `foamRun` run from the actual space-containing OneDrive case path.
4. A real solver Stop, SIGKILL escalation or `-latestTime` restart in WSL2.
5. The steady laminar duct benchmark: pressure drop, velocity profile and mass balance against an analytical result.

## Known M5 mesh-quality note

The user's previously observed `checkMesh` small-determinant warning (72 cells) remains a mesh-quality warning. M6 does not modify it, hide it, or block this execution milestone beyond the existing M5 conversion/checkMesh rules. Do not spend M6 effort trying to suppress that diagnostic unless a separate mesh-quality task is opened.

## Target-machine acceptance to close M6 completely

On the user's Windows machine, rebuild Debug and Release from this exact source snapshot, run the full CTest suites, open the GUI and run a short M5-generated 3D case whose case path contains spaces. Confirm that the original case receives non-zero time folders and `postProcessing`, `.cfdworkbench/foamRun.log` records the process, Stop returns control without leaving a solver process, and `Resume from latest time` starts from the copied-back latest time. Then compare a steady laminar duct case against analytical pressure-drop, velocity-profile and mass-balance expectations.
