# Phase 8 Verification — Live Solver Monitoring

## Test environment

- Linux x86_64 development container.
- GCC 14.2.0 and Clang 17.0.0.
- CMake 3.31 / Ninja.
- GUI disabled using `CFDWORKBENCH_BUILD_GUI=OFF`; no Qt SDK is installed in this verification environment.
- The user's Windows/MSVC/Qt/WSL/OpenFOAM environment is not accessible from this container.

## Commands and results

### GCC Debug

```bash
cmake --preset linux-core-validation
cmake --build --preset linux-core-validation --parallel 4
ctest --preset linux-core-validation --output-on-failure
```

Result: **16/16 passed**.

### GCC Release

```bash
cmake --preset linux-core-release
cmake --build --preset linux-core-release --parallel 4
ctest --preset linux-core-release --output-on-failure
```

Result: **16/16 passed**.

### GCC Debug, AddressSanitizer + UndefinedBehaviorSanitizer

```bash
cmake -S . -B build/linux-asan -G Ninja \
  -DCFDWORKBENCH_BUILD_GUI=OFF -DBUILD_TESTING=ON \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' \
  -DCMAKE_EXE_LINKER_FLAGS='-fsanitize=address,undefined'
cmake --build build/linux-asan --parallel 4
ctest --test-dir build/linux-asan --output-on-failure
```

Result: **16/16 passed**.

### Clang 17 Debug

```bash
cmake -S . -B build/linux-clang -G Ninja \
  -DCMAKE_CXX_COMPILER=/usr/local/swift/usr/bin/clang++ \
  -DCFDWORKBENCH_BUILD_GUI=OFF -DBUILD_TESTING=ON \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build/linux-clang --parallel 4
ctest --test-dir build/linux-clang --output-on-failure
```

Result: **16/16 passed**.

### Direct contract executables

| Executable | Result |
|---|---:|
| `cfdworkbench_core_tests` | 104/104 |
| `cfdworkbench_mesh_io_tests` | 32/32 |
| `cfdworkbench_physics_configuration_tests` | 51/51 |
| `cfdworkbench_solver_execution_tests` | 35/35 |
| `cfdworkbench_solver_monitoring_tests` | 27/27 |
| `scripts/test-solver-process-control.sh` via CTest | passed |

All four configurations include the same 16 CTest entries. The portable run preserves the existing project/mesh/physics/solver-execution/process-control checks and adds Phase 8 parser and structure tests.

### Synthetic parser throughput probe

A Release-library microbenchmark in `tools/benchmark_solver_monitoring.cpp` generated 10,000 synthetic time steps per repetition (one time line, two residual lines and one continuity line), delivered output in 4 KiB chunks and repeated the input 10 times. One measured run on this Linux development container processed **400,000 lines / 28.4 MB in 4.342 s**, or approximately **92,100 lines/s (6.54 MB/s)**. It retained the expected capped histories. This is a parser-throughput probe only: it does not measure OpenFOAM, disk scanning, Qt rendering, Windows performance or CFD solver throughput.

The probe can be rebuilt against the Release core library on Linux with:

```bash
c++ -std=c++17 -O3 -DNDEBUG -Isrc tools/benchmark_solver_monitoring.cpp \
  build/linux-core-release/libcfdworkbench_core.a -o /tmp/cfdw-monitor-benchmark
/tmp/cfdw-monitor-benchmark
```

## What the tests establish

- The portable core builds in GCC Debug/Release, GCC ASan+UBSan Debug and Clang 17 Debug.
- Stdout parsing handles time, residual, continuity, fragmented lines and overlong malformed lines without fabricating values.
- Post-processing parsing selects the total `Cl` and `CmPitch` columns where component columns also exist.
- A signed flux balance is emitted only for same-time inlet/outlet series with compatible quantity types.
- Missing tables, incompatible types, non-synchronous values and scan limits do not create synthetic zero results.
- Earlier phase source-structure and direct contract tests remain passing.

## Not established by these tests

- The Qt GUI target has not been compiled with MSVC/Qt in this environment.
- Qt deployment and GUI startup/interaction have not been performed.
- WSL2/Foundation 14 commands have not been invoked here.
- No real case was executed; no residual convergence, mass conservation, drag/lift result or physical CFD accuracy has been validated.
- The fake-child process smoke test is not an OpenFOAM solver run.

## Windows acceptance still required

Run from `C:\CFDWorkbench\CFDWorkbench` in PowerShell:

```powershell
.\scripts\verify-phase8.ps1 -QtRoot "C:\Qt\6.12.0\msvc2022_64" -Launch
```

The script delegates through the full prior verifier chain and requests Windows Debug/Release CTest, Qt install/deployment, WSL2/OpenFOAM Foundation 14 preflight and Debug GUI launch. Check that the Phase 8 dock widgets render and update during a short live run. For a particular case:

```powershell
.\scripts\verify-phase8.ps1 -QtRoot "C:\Qt\6.12.0\msvc2022_64" -ValidateCase -CaseDirectory "C:\path\to\OpenFOAMCase"
```

A real monitoring acceptance must capture solver stdout and the case's actual `postProcessing` outputs, including the function-object settings used to produce them. Do not claim benchmark validation until the mesh, physical properties, boundary conditions, numerical schemes, convergence, measured coefficients/fluxes, and an independent reference are documented.
