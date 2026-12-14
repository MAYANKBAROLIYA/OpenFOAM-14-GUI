# Final Two-Archive Regression Analysis and Corrective Release

Date: 2026-12-07

## 1. Baselines used

This release is based on the user's `current.zip`, with the earlier `benchmarks(20261207-151050)(1).zip` used as the comparison baseline.

Input archive SHA-256 values:

- Previous comparison archive: `a8018d7a90d0ac3e4e0bb0a6a1c75c436ecdb007f95708bab764663b95d91228`
- Current archive: `299d6f8b0ce4d4b67ae21446081ff455b90dffda3cc9856eb84c07a3992b4a83`

The corrected source in this package starts from `current.zip`; it does not roll back the user's requested VOF and ShipMesher changes.

## 2. What actually changed between the two archives

The archive comparison identified the following production source changes:

- `src/backends/openfoam/eulerian_case_generator.cpp`
- `src/backends/openfoam/solver_execution.cpp`
- `src/backends/openfoam/three_d_case_generator.cpp`
- `src/backends/openfoam/three_d_case_generator.h`
- `src/backends/openfoam/vof_case_generator.cpp`
- `src/physics/engineering_model_setup.cpp`
- `src/physics/engineering_model_setup.h`
- `src/ui/engineering_model_setup_dialog.cpp`
- `tools/ShipMesher/ship_meshgen/config.py`
- `tools/ShipMesher/configs/current_ship.json`

Related tests and ShipMesher documentation were also changed.

### ShipMesher Python/configuration finding

The executable Python implementation in the ShipMesher package was not broadly rewritten between these two archives. The substantive generator configuration change is in `ship_meshgen/config.py` and `configs/current_ship.json`:

- `side`: OpenFOAM patch type changed from `patch` to `wall`.
- `top`: OpenFOAM patch type changed from `patch` to `wall`.
- `bottom`: remains `wall`.
- `symmetry`: remains `symmetryPlane`.

This is consistent with the requested field-level intent: `top` and `bottom` are geometric wall patches whose velocity condition is slip; `side` and `hull` are geometric wall patches whose velocity condition is no-slip. A wall polyPatch type and a velocity-field boundary condition are different layers; setting `type wall` does not itself mean `U noSlip`.

### The WSL copy-back comparison

`src/backends/openfoam/wsl_utils.cpp` is byte-for-byte identical in the two uploaded archives (SHA-256 in both: `179868295164f2b4a6e32bc077a05f0816e42eddb24afc1fc7d1f7fa9ea17afb`). `wsl_process_runner.cpp` is also identical.

Therefore, the exact archive diff does **not** support a claim that a new edit to the WSL copy-back routine caused this regression. The previous response should not have asserted that without comparing the archives. The failure reported by the user is nevertheless a real weakness in the unchanged copy-back implementation: on a Windows-mounted WSL path, it treated the final directory rename as mandatory. The user's error is from that specific operation:

`mv .polyMesh.cfdw-new.* -> constant/polyMesh: Permission denied`

The uploaded source pair alone cannot establish which external Windows/OneDrive/file-handle condition made that operation fail in the current run but not the earlier run. The correction below addresses the observed failure mode rather than inventing a cause.

## 3. Corrective WSL mesh synchronization

Updated `src/backends/openfoam/wsl_utils.cpp` in the current baseline.

The revised commit procedure:

1. Builds a unique candidate directory beside the final destination; it no longer removes a potentially recoverable previous candidate/backup based only on a reused process ID.
2. Copies the complete mesh while preserving directory permissions and metadata.
3. Records a manifest of the candidate before deployment.
4. Moves the prior mesh to a unique backup and keeps that backup until the new destination is verified.
5. Uses the fast directory rename on ordinary WSL Linux filesystems.
6. Detects Windows-mounted filesystems and first attempts the rename, but if Windows denies that final rename it falls back to creating the destination directory and copying the candidate contents.
7. Compares the destination manifest against the staged manifest before declaring success.
8. If deployment or verification fails, restores the previous mesh and retains the generated candidate for recovery. It does not blindly merge into a non-empty destination that appeared during the operation.

This specifically addresses the reported `mv` denial while keeping the atomic rename path on native WSL filesystems.

## 4. VOF and ShipMesher behavior retained

The release retains the current baseline's native-polyMesh behavior:

- Native ShipMesher/snappyHexMesh projects are identified separately from Gmsh-converted projects.
- Native single-fluid VOF meshes are not required to contain Gmsh physical-volume-derived `cellZones` when the Engineering Model does not configure cell zones.
- Configured native cell zones are still checked.
- Gmsh-converted meshes retain their physical-volume/cell-zone contract; missing required zones are not silently accepted.
- VOF and Eulerian solver preflight both use the native mesh-origin marker.
- The `top` and `bottom` patches retain slip velocity defaults.
- The `side` and `hull` patches retain no-slip velocity defaults.
- The requested OpenFOAM patch types remain `wall` for top, bottom, side, and hull (with symmetry retaining its symmetry type).
- The prior MSVC path-to-string correction using `.generic_string()` remains present in the VOF and Eulerian generators.

The code continues to distinguish `polyPatch` type from field boundary condition. This is intentional: `type wall` on a mesh patch is compatible with `U slip` or `U noSlip` depending on the engineering boundary condition.

## 5. Added regression coverage

Added `tests/milestone14_mesh_utility_copyback_integration_test.py`. It extracts and runs the production shell wrapper from `wsl_utils.cpp` against a fake `snappyHexMesh` executable. This is an execution-level test of the same wrapper logic, rather than a text-only assertion.

The test exercises three paths:

1. Simulated Windows-mounted (`9p`/DrvFS) final rename denial: verified contents-copy fallback succeeds and retains the new mesh's directory permissions.
2. Simulated native WSL filesystem: fast atomic directory rename remains in use.
3. Simulated copy fallback failure: command returns synchronization exit code 76, restores the old mesh, and retains the new candidate.

All three scenarios passed.

## 6. Build and test results

Validation performed in this Linux environment:

- CMake configure: passed (`CFDWORKBENCH_BUILD_GUI=OFF`, Release, tests enabled).
- Portable C++ core and all portable test targets: built successfully to 100%.
- CTest: **73/73 passed**.
- ShipMesher Python tests: **9/9 passed**.
- Copy-back integration scenarios: **3/3 passed**.
- Release ZIP integrity: checked after packaging.

### Microbenchmarks

These are supporting component benchmarks, not full CFD solver benchmarks:

- Synthetic solver log parser: 400,000 lines / 28.5 MB; 4.773 s; 83,798.89 lines/s; 5.97 MB/s; 100,000 retained samples / observed time updates.
- Visualization case-inspection metadata benchmark: 1,000 time directories, 100 scans, 100,000 discovered entries; 0.0835337 s; 1,197.12 scans/s. It checks filesystem time-directory discovery only, not VTK rendering or flow-solver performance.

## 7. Explicit validation limits

The following were **not** run in this environment and are not claimed as passed:

- Windows MSVC + Qt 6.12 + VTK 9.4 GUI build.
- Real WSL `/mnt/c` + OneDrive filesystem integration on the user's Windows machine. The copy-back test simulates the same rename denial and runs the production wrapper, but it is not a live test against the user's NTFS/OneDrive mount.
- OpenFOAM Foundation 14 `snappyHexMesh` runtime on the user's ship case.
- Full ship VOF simulation and numerical validation.
- OpenCASCADE native CAD GUI/runtime validation.

## 8. Windows validation command

Extract this release into a new directory, then run from that directory:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-test-windows.ps1 -Parallel 2
```

For the first validation, do not overwrite the existing working installation or delete the existing mesh. Run the rebuilt application against a copy of the case so the original `constant/polyMesh` remains available for rollback.

---

## Release conclusion

This is a corrective release based on the uploaded `current.zip`. It preserves the requested ShipMesher boundary and native-VOF behavior, and changes WSL mesh deployment so a denied Windows-mounted directory rename can use a verified copy-back path with backup/rollback protection. Portable build, regression tests, ShipMesher tests, and component benchmarks passed. Live Windows/OneDrive and OpenFOAM Foundation 14 validation still require the target machine.
