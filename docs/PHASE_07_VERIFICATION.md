# Phase 7 Verification Report — Solver Execution and Control

**Source checkpoint:** Phase 6 `v0.7.0-phase6`
**Target release:** Phase 7 `v0.8.0-phase7`
**Validation host:** portable Linux build environment
**Status:** portable source/core validation passed; Windows/Qt/WSL/OpenFOAM runtime acceptance pending.

## 1. Test matrix

The tests were rebuilt and executed against the final Phase 7 implementation, including the PID-safety hardening.

| Configuration | Compiler | CTest | Result |
|---|---|---:|---|
| Debug | GCC 14.2.0 | 14/14 | PASS |
| Release | GCC 14.2.0 | 14/14 | PASS |
| Debug + ASan/UBSan | GCC 14.2.0 | 14/14 | PASS |
| Debug | Clang 17.0 | 14/14 | PASS |

CTest contains Phase 0–7 regression contracts, structural checks, the analytical Poiseuille utility test, mesh and physics contracts, the solver-execution contract and the process-control smoke test.

## 2. Direct contract results

| Executable / test | Result |
|---|---:|
| `cfdworkbench_core_tests` | 104/104 passed |
| `cfdworkbench_mesh_io_tests` | 32/32 passed |
| `cfdworkbench_physics_configuration_tests` | 51/51 passed |
| `cfdworkbench_solver_execution_tests` | 35/35 passed |
| `phase7_solver_execution_structure_test.py` | PASS |
| `bash -n scripts/validate-phase7-solver.sh scripts/test-solver-process-control.sh` | PASS |
| `git diff --check` | PASS |

## 3. Process-control smoke test

Command:

```bash
bash scripts/test-solver-process-control.sh
```

The script compiles a small fake executable named `foamRun` and exercises the same supervision pattern as the production wrapper. It checks:

1. Child PID marker creation.
2. SIGTERM reaches the expected fake solver process.
3. A deliberately SIGSTOP-frozen child stays present after SIGTERM and can be targeted by SIGKILL escalation.
4. The wrapper reaps the child and propagates the expected exit status (143 for its SIGTERM handler; 137 after SIGKILL).
5. The PID marker is removed at wrapper exit.

This validates the Linux process-control shell pattern and helper semantics only. It does not invoke OpenFOAM, WSL2 or the Qt `QProcess` adapter.

## 4. Reproduction commands

From the repository root:

```bash
cmake --preset linux-core-validation
cmake --build --preset linux-core-validation --parallel
ctest --preset linux-core-validation --output-on-failure

cmake --preset linux-core-release
cmake --build --preset linux-core-release --parallel
ctest --preset linux-core-release --output-on-failure

cmake --build build/linux-asan-ubsan --parallel
ASAN_OPTIONS=detect_leaks=0 ctest --test-dir build/linux-asan-ubsan --output-on-failure

cmake --build build/linux-clang-debug --parallel
ctest --test-dir build/linux-clang-debug --output-on-failure
```

The last two build directories are preconfigured with GCC ASan/UBSan and Clang 17 respectively; reconfigure them with the appropriate compiler/toolchain if recreating from a clean checkout.

## 5. What was not tested

The following are not available in this Linux environment and remain explicit target-machine acceptance tasks:

- Native Windows MSVC 2022 x64 compilation of the Qt 6 Widgets GUI.
- Windows Qt deployment and GUI startup/interactions.
- Actual `wsl.exe` launch/stop from the Windows `QProcess` adapter.
- OpenFOAM Foundation 14 `foamDictionary` parsing of the selected case.
- Actual `foamRun` solver execution and non-zero exit/error handling against a real case.
- Actual SIGTERM/SIGKILL stop through WSL, log capture and GUI time progress.
- Restart/resume from an existing latest time directory.
- Numerical benchmark with convergence criteria and reference comparison.

No Qt build, Windows GUI smoke test, WSL process test, Foundation 14 parser validation or CFD benchmark is represented as passed.

## 6. Target Windows/WSL acceptance

From PowerShell at `C:\CFDWorkbench`:

```powershell
.\scripts\verify-phase7.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -Launch
```

This runs the previous phase verifier before the optional case validation. The user has explicitly deferred opening the GUI until the planned phases are complete; this test is therefore pending by choice.

For a complete case, validate dictionaries and executable availability without running a simulation:

```powershell
.\scripts\verify-phase7.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -ValidateCase `
  -CaseDirectory "C:\path\to\OpenFOAMCase"
```

When the case is ready and a real run is intentionally desired, add `-RunSolver`. The script asks the user to type `RUN` before it invokes `foamRun` to the case's `controlDict` stop condition.

Before Phase 8 work, use a small bounded case and preserve:
- the exact input case and mesh;
- `foamRun.log` and full OpenFOAM log;
- process exit code and stop behaviour;
- written time directories;
- evidence of latest-time restart;
- an independent benchmark comparison if one is claimed.

## 7. Benchmark statement

**Phase 7 has no completed CFD benchmark.** The process-control smoke test uses a synthetic executable and is not CFD. The existing Poiseuille reference CSV is analytical data from Phase 4 and cannot be cited as a solver result. A real Foundation 14 solver run and benchmark must be performed on the target WSL installation before claiming numerical validation.
