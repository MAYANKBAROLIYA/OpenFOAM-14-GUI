# Milestone 7 verification record

## Environment

- Linux x86_64 portable validation host
- GCC 14.2.0
- CMake presets: `linux-core-validation` (Debug) and `linux-core-release` (Release)
- `CFDWORKBENCH_BUILD_GUI=OFF`
- OpenCASCADE C++ SDK not present; CMake reports native CAD import disabled

## Commands and results

### Debug

```bash
cmake --preset linux-core-validation
cmake --build --preset linux-core-validation --parallel 4
ctest --preset linux-core-validation --output-on-failure
./build/linux-core-validation/cfdworkbench_solver_monitoring_benchmark
```

Result: build passed; **33/33 CTest passed**.

Synthetic parser benchmark:

- Input: 400,000 lines, 28,500,000 bytes
- Elapsed: 18.467 s
- Throughput: 21,660.74 lines/s, 1.54 MB/s
- Retained samples: 100,000
- Observed time updates: 100,000

### Release

```bash
cmake --preset linux-core-release
cmake --build --preset linux-core-release --parallel 4
ctest --preset linux-core-release --output-on-failure
./build/linux-core-release/cfdworkbench_solver_monitoring_benchmark
```

Result: build passed; **33/33 CTest passed**.

Synthetic parser benchmark:

- Input: 400,000 lines, 28,500,000 bytes
- Elapsed: 5.138 s
- Throughput: 77,854.32 lines/s, 5.55 MB/s
- Retained samples: 100,000
- Observed time updates: 100,000

The benchmark consumes synthetic OpenFOAM-like text, not a numerical CFD workload. Its result is not a solver performance or accuracy claim.

### Additional checks

```bash
python3 tests/milestone5_conversion_script_mock_test.py
python3 tests/milestone7_solver_monitoring_structure_test.py
python3 -m py_compile tests/milestone5_conversion_script_mock_test.py tests/milestone7_solver_monitoring_structure_test.py
git diff --check
```

All passed. The conversion shell mock tests nested boundary patch edits, readback validation, patch/cell-zone preservation and transactional rollback. The test is a mock, not a Foundation 14 process invocation.

## CTest coverage inventory

The 33 CTest tests include existing core, geometry, mesh, physics, M0–M6, solver execution/process-control, M5 3D generation/conversion/checkMesh and monitoring tests, plus `milestone7_solver_monitoring_structure`. All passed in both Debug and Release.

## Target-machine acceptance still required

1. Extract the drop-in source over a copy of the user's current Windows project (retain a backup).
2. Build with Windows MSVC 2022, Qt 6.12 and the existing OpenCASCADE 7.9.3 SDK.
3. Launch the GUI; confirm Residuals, Force Monitoring, Mass Balance and Simulation Progress docks appear and update without blocking the GUI.
4. Regenerate a disposable M5 3D case using the corrected converter. Inspect `constant/polyMesh/boundary` and confirm each configured patch's `type` and `physicalType` are nested in the named patch entry, with no stray `<patch>.type` top-level keyword.
5. Run M6 from a case path containing spaces. Confirm strict preflight, WSL `/tmp` staging and copy-back still work.
6. Use a non-zero inlet-flow case. Confirm the `Time = 0.001s` log line updates the displayed simulation time and time-update counter; confirm residual/continuity values update from actual solver output.
7. To exercise force monitoring, ensure the case writes a compatible `forceCoeffs` coefficient table with `Cd` and `Cl`; to exercise flux balance, ensure named inlet and outlet flow output is written at synchronized times. These function objects are not injected by the Workbench.
8. Check process completion, error handling, Stop and latest-time restart after the UI build. No solver algorithm or case dictionary should be changed by monitoring.

The user's prior `test4` M6 run validated successful execution with zero residual/zero iterations after a temporary manual patch-type correction. It must not be counted as a non-zero-flow monitoring benchmark.

## Known mesh warning

For the user's test4 mesh, `checkMesh` reported 72 cells with a determinant below 0.001 while returning process exit status 0. The application correctly displays this as a quality warning. M7 does not modify or suppress that diagnostic.
