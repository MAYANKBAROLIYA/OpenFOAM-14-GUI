# CFD Workbench — Milestone 0 Verification Record

**Execution date:** 22 November 2026
**Source:** `milestone-0-consolidation`, based on uploaded repository commit `586ed96`
**Build host:** portable Linux container
**Compilers:** GCC 14.2.0 and Clang 17.0.0
**CMake:** 3.31.6
**Ninja:** 1.12.1

## 1. Build configuration

All configurations deliberately disable the Qt desktop target and the native OpenCASCADE branch because those development SDKs are not installed in this environment.

Debug:

```bash
cmake -S . -B build-m0-debug -G Ninja \
  -DCFDWORKBENCH_BUILD_GUI=OFF \
  -DCFDWORKBENCH_ENABLE_OCCT=OFF \
  -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build-m0-debug --parallel 4
ctest --test-dir build-m0-debug --output-on-failure
```

Release:

```bash
cmake -S . -B build-m0-release -G Ninja \
  -DCFDWORKBENCH_BUILD_GUI=OFF \
  -DCFDWORKBENCH_ENABLE_OCCT=OFF \
  -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-m0-release --parallel 4
ctest --test-dir build-m0-release --output-on-failure --timeout 30
```

AddressSanitizer + UndefinedBehaviorSanitizer:

```bash
cmake -S . -B build-m0-asan -G Ninja \
  -DCFDWORKBENCH_BUILD_GUI=OFF \
  -DCFDWORKBENCH_ENABLE_OCCT=OFF \
  -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build-m0-asan --parallel 4
ctest --test-dir build-m0-asan --output-on-failure --timeout 15
```

Clang 17 Debug:

```bash
cmake -S . -B build-m0-clang -G Ninja \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DCFDWORKBENCH_BUILD_GUI=OFF \
  -DCFDWORKBENCH_ENABLE_OCCT=OFF \
  -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build-m0-clang --parallel 4
ctest --test-dir build-m0-clang --output-on-failure --timeout 15
```

## 2. Final portable verification results

| Configuration | Build | CTest result |
|---|---|---:|
| GCC 14.2 Debug | Pass | **21/21 passed** |
| GCC 14.2 Release | Pass | **21/21 passed** |
| GCC 14.2 ASan + UBSan Debug | Pass | **21/21 passed** |
| Clang 17 Debug | Pass | **21/21 passed** |

All four configurations included the recovered `solver_monitoring.cpp` and `visualization_case.cpp` in the core static library and built their dedicated C++ test executables. GUI-only source regression checks also verify the Light theme stylesheet remains callable, Detect WSL/OpenFOAM remains connected, stdout and stderr are not merged into the incremental monitoring parser, and background postProcessing scans remain single-flight.

### Direct C++ contract counts (GCC Release)

| Test executable | Checks |
|---|---:|
| Core / project / WSL / case generator | 104 passed |
| CAD geometry (OCCT explicitly disabled) | 8 passed |
| Mesh I/O | 35 passed |
| Physics configuration | 51 passed |
| Solver execution | 35 passed |
| Solver monitoring / postProcessing | 27 passed |
| Visualization-case inspection | 15 passed |
| **Total direct contract checks** | **275 passed** |

The Phase 4 Poiseuille comparator test also passed against the analytical reference CSV; that CSV remains analytical reference data, not output from a CFD solver run. The Linux fake-child process-control smoke test passed, covering PID validation, SIGTERM, SIGKILL escalation, child reaping and PID-marker cleanup.

## 3. Metadata-inspection microbenchmark

Command:

```bash
build-m0-release/cfdworkbench_visualization_case_benchmark 1000 40
```

Observed result on this container:

- 1,000 numeric time directories in the synthetic fixture.
- 40 inspection iterations; 40,000 time-directory entries discovered.
- 0.04505 seconds elapsed.
- **887.9 inspections/second**.
- Latest directory correctly identified as `999`; fields `p` and `U` discovered.

This is a filesystem metadata/time-directory discovery microbenchmark only. It is not a VTK rendering benchmark, solver throughput benchmark, mesh benchmark or physical CFD accuracy validation. Performance depends on filesystem and host caching.

## 4. What this does not validate

The portable builds used `CFDWORKBENCH_BUILD_GUI=OFF` and `CFDWORKBENCH_ENABLE_OCCT=OFF`. This host has no Qt 6, OpenCASCADE C++ development SDK, Qt-compatible VTK SDK, Windows/MSVC or WSL2 Foundation 14 runtime available for acceptance. Accordingly, this package does **not** validate:

- native Windows/MSVC 2022 compilation or Qt 6.12 linking;
- Qt GUI launch, interaction, dock arrangement, theme appearance or monitoring widget runtime behavior;
- OpenCASCADE-enabled native C++ build and STEP/IGES/BREP/STL import/display;
- Qt-compatible VTK compilation, CAD/mesh/results viewport integration or field rendering;
- WSL2 process integration from the user's Windows machine;
- OpenFOAM Foundation 14 `foamDictionary`, `checkMesh`, `foamRun` or an actual solver run;
- 3D CFD convergence, mass conservation, numerical accuracy or benchmark agreement.

The master handoff describes a separate Windows workspace and a Windows 1.0.0 build. That exact Windows workspace was not supplied as a complete independent source ZIP in this task. The uploaded repository here is based on Git `586ed96` / `v0.8.0-phase7`, with uncommitted additions; do not claim that every Windows-local edit has been recovered.

## 5. Acceptance classification

- **Source-present:** CAD, mesh, physics, execution, monitoring, visualization-inspector and separate VTK candidate sources exist.
- **Core-compiled:** portable core including monitoring and visualization-inspector compiled with GCC and Clang.
- **Unit/contract-tested:** four portable configurations each passed 21/21 CTest tests.
- **GUI-compiled / GUI-runtime-tested:** not demonstrated in this environment.
- **OCCT-enabled:** not compiled; CAD C++ runtime acceptance remains pending.
- **VTK-enabled:** not compiled; the current VTK viewport source is intentionally excluded due to API conflict with the CAD-aware viewport.
- **Backend-integration-tested / CFD-run / benchmark-validated:** not demonstrated for Foundation 14 or a 3D CFD case in this environment.

Milestone 0 is therefore a **portable-core consolidation checkpoint**, not a completed commercial-ready or end-to-end 3D CFD MVP.
