# CFD Workbench — ShipMesher VOF and Boundary Defaults Fix

**Date:** 2026-12-07  
**Baseline:** `benchmarks(20261207-151050).zip` (user-provided)  
**Package:** Complete source tree; no solver rewrite

## Summary

This release fixes the native ShipMesher/snappyHexMesh to VOF preflight mismatch and updates ShipMesher boundary defaults requested by the user.

The native OpenFOAM path no longer requires Gmsh physical-volume groups to be reconstructed as `cellZones` when the Engineering Model has no configured cell zones. The Gmsh conversion path remains strict. ShipMesher's top, bottom, and side blockMesh boundary patches are now written as OpenFOAM `wall` polyPatches. The Engineering Model assigns slip velocity to `top` and `bottom`, and no-slip velocity to `side` and `hull` by default.

## 1. VOF/Eulerian native mesh contract

### Root cause

The `ThreeDCaseGenerator::validateConvertedMesh()` validator checked for `constant/polyMesh/cellZones` unconditionally. That is appropriate for a Gmsh conversion when the mesh's physical volume groups must be reconstructed as OpenFOAM cell zones, but it is not a universal requirement for a native ShipMesher/snappyHexMesh polyMesh.

The VOF and Eulerian generation markers already preserve mesh origin as either `Gmsh` or `OpenFOAMPolyMesh`. The solver preflight now reads that marker and passes the correct policy into converted-mesh validation.

### Implemented behavior

- Gmsh-origin cases continue to require `constant/polyMesh/cellZones`.
- Native ShipMesher/OpenFOAM cases may omit `cellZones` when no cell-zone assignments are saved in the Engineering Model.
- If the Engineering Model contains configured cell zones, the `cellZones` file is still required and each configured zone name is checked.
- If a native mesh already has a `cellZones` file, configured zones are still checked against it.
- Boundary patch names, geometric polyPatch types, and face counts continue to be validated.
- Runtime diagnostics no longer tell ShipMesher users to rerun Gmsh conversion. They now refer to the selected mesh-generation route.

This supports conventional single-domain ship VOF meshes in which air and water are represented by the phase-fraction field (for example, `alpha.water`) rather than requiring separate Gmsh physical-volume groups. It does not disable cell-zone validation for workflows that actually configure cell zones.

## 2. ShipMesher patch defaults

Updated:

- `tools/ShipMesher/ship_meshgen/config.py`
- `tools/ShipMesher/configs/current_ship.json`

Default geometric patch types written to `blockMeshDict`:

| Patch | OpenFOAM polyPatch type |
|---|---|
| `side` | `wall` |
| `bottom` | `wall` |
| `top` | `wall` |
| `hull` | `wall` (existing snappyHexMesh patchInfo retained) |

The distinction between geometric polyPatch type and field boundary condition is important. A slip wall is still represented by a `wall` polyPatch; slip is applied to the velocity field.

## 3. Engineering Model defaults

Added `BoundaryConditionType::SlipWall` and persisted it using the `slipWall` token. The default native OpenFOAM mapping is:

| Patch | polyMesh type | Velocity `U` | Pressure `p` / `p_rgh` |
|---|---|---|---|
| `top` | `wall` | `slip` | `fixedFluxPressure` |
| `bottom` | `wall` | `slip` | `fixedFluxPressure` |
| `side` | `wall` | `noSlip` | `fixedFluxPressure` |
| `hull` | `wall` | `noSlip` | `fixedFluxPressure` |

Names are matched case-insensitively for the top/bottom defaults. Users can still change these settings in the Engineering Model.

The existing no-slip defaults and legacy project migration behavior are retained for other patch names and older saved projects.

## 4. Tests added or updated

- Engineering Model regression checks for native ShipMesher boundary patches with `physicalTag = 0`, including save/restore.
- Default-condition regression checks for `top`, `bottom`, `side`, and `hull`.
- Native polyMesh validator test confirms a native case with no `cellZones` is accepted when no zones are configured.
- Gmsh contract test confirms missing required physical cell zones are still rejected.
- VOF integration regression generates a VOF case from a native OpenFOAM polyMesh fixture with no `cellZones`, then executes solver preflight; the case is accepted as a native VOF case.
- ShipMesher Python generator test verifies `side`, `bottom`, and `top` are written as `wall` polyPatches.
- Runtime error messages are mesh-origin-neutral.

## 5. Validation results

| Validation | Result |
|---|---:|
| Portable C++ core build (GUI disabled) | Passed |
| CTest | **72 / 72 passed** |
| ShipMesher Python tests | **9 / 9 passed** |
| ShipMesher Python `py_compile` | Passed |
| Native VOF no-`cellZones` solver-preflight regression | Passed |
| Gmsh missing-cell-zone strictness regression | Passed |
| ZIP integrity test | Passed |

CMake configuration/build was run with `CFDWORKBENCH_BUILD_GUI=OFF`, `BUILD_TESTING=ON`, Release configuration. OpenCASCADE was not available in this Linux environment, so CAD runtime was not tested here.

## 6. Validation not performed here

This environment does not have the user's Windows MSVC + Qt 6.12 + VTK 9.4 toolchain or OpenFOAM Foundation 14 runtime. Therefore:

- A Windows GUI build has not been claimed as passed.
- A real ShipMesher snappyHexMesh run has not been executed here.
- OpenFOAM Foundation 14 dictionary parsing and a real ship VOF simulation have not been run here.

The user should run the Windows build script and then repeat the ShipMesher → snappyHexMesh → VOF generation workflow on their target machine.

## 7. Windows build command

From the extracted source root:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-test-windows.ps1 -Parallel 2
```

After a successful build, regenerate or reopen the ShipMesher case and regenerate the Engineering Model so the updated wall/slip defaults are applied. Then generate the VOF case and confirm the native mesh preflight accepts a single-domain mesh without Gmsh `cellZones`.
