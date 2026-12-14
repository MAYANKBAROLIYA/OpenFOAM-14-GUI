# Unified OpenFOAM Case Workspace Architecture

**Source baseline:** CFD Workbench M17.3 / application version 0.8.0  
**Update:** 2026-12-04  
**Scope:** Case creation, native dictionary initialization, case identity convergence, Physics persistence and modal-safe UI refresh.

## Objective

The application must use one active OpenFOAM case workspace regardless of whether the workflow begins with CAD or with an imported mesh. Case creation must establish the standard directory and dictionary scaffold up front. Later Physics and Solution edits must update that same case in place, without recreating it or overwriting unrelated native settings.

The common lifecycle is:

```text
Project
  -> Active OpenFOAM Case
  -> Standard Case Workspace
  -> Mesh Generation / Import / Conversion
  -> Physics and Solution Configuration
  -> Native OpenFOAM Dictionary Updates
  -> Preflight / Run / Monitoring
  -> Results and Post-processing
```

The mesh-bound engineering model remains separate metadata. It can be invalidated when the mesh changes without discarding the active case identity.

## Workflow convergence

### CAD-first / ShipMesher

1. Import CAD geometry.
2. Generate the ShipMesher OpenFOAM case.
3. `initializeExistingMeshCase()` routes the generated output through the shared workspace initializer.
4. Existing `blockMeshDict`, `snappyHexMeshDict`, geometry and other mesher-owned files are preserved.
5. Project Solution settings are merged into the existing `controlDict`, `fvSchemes` and `fvSolution` through `OpenFoamProjectSettingsService`.
6. The project stores the same reference in `active_case` and `physics_case`, and the GUI stores the same path as `m_physicsConfigurationCase`.
7. The user runs `blockMesh` / `snappyHexMesh` and configures Physics against that case.

### Mesh-first / Gmsh

1. Import or generate a Gmsh mesh.
2. Generate the 2D-extruded or 3D OpenFOAM case using the existing dedicated single-phase, VOF or Eulerian generator.
3. The generated case is passed through `ensureStandardCaseWorkspace()`. Existing model-specific dictionaries and fields are retained; only missing common files are created.
4. The project stores the same reference in `active_case` and `physics_case`, matching the CAD-first workflow.
5. The user converts the mesh to OpenFOAM `polyMesh`, runs `checkMesh`, and configures Physics against the same case.

### Blank scaffold and later promotion

A blank scaffold now contains the same standard workspace. The existing in-place promotion path for supported 3D single-phase Gmsh meshes remains in place; the promoted generated case is normalized through the common initializer. Dedicated VOF and Eulerian generators remain the required paths for multiphase cases.

## Standard workspace initializer

New API:

```cpp
OpenFoamCaseScaffoldGenerator::ensureStandardCaseWorkspace(caseDirectory)
```

The operation is idempotent. It creates missing directories:

- `0/`
- `constant/`
- `constant/polyMesh/`
- `constant/triSurface/`
- `system/`
- `system/functions/`
- `system/include/`

It creates only missing common Foundation 14 baseline dictionaries:

- `system/controlDict`
- `system/fvSchemes`
- `system/fvSolution`
- `system/decomposeParDict`

Existing files are not rewritten by initialization. Existing mesher output, native user edits and generated solver dictionaries take precedence over the generic defaults.

The generic `fvSchemes` / `fvSolution` entries are bootstrap values for the Physics and Solution editors to edit in place. They are not a declaration that every case is ready to run. The scaffold deliberately does not invent solver-specific field files such as `0/U`, `0/p` or `0/p_rgh`, nor material/turbulence model files such as `constant/physicalProperties` or `constant/momentumTransport`. Those remain tied to the actual selected physics/model and are written by the existing Physics service or the selected case generator.

`initializeExistingMeshCase()` remains the external-mesh entry point. It requires an existing generated case directory, adds the standard workspace and external-case marker, and preserves mesher-generated geometry and dictionaries.

## Settings persistence

Both `PhysicsConfigurationService::apply()` and `OpenFoamProjectSettingsService::apply()` call the shared initializer before reading dictionaries that may be absent in older or externally generated cases. Their existing scoped update and backup/transaction behaviour remains the writer of record:

- Materials updates material properties.
- Fluid Models updates the selected momentum/turbulence model and corresponding model fields.
- Numerical Schemes updates `system/fvSchemes`.
- Boundary Conditions updates the relevant `0/` boundary fields.
- Initialization updates the selected initial field values.
- Project Solution settings merge time controls, schemes, solution controls and optional decomposition settings.

The initializer itself does not overwrite existing dictionaries. The settings services continue to own the actual requested edits and backups.

## UI save stability adjustment

The Physics dialog's Apply handler previously refreshed the Simulation Tree and Properties panel while the modal Physics dialog was still running. The autosave path also called the full `updateProjectUi()` routine, which rebuilds the tree. These refreshes have been deferred:

- Autosave persists the recovery snapshot without rebuilding the Simulation Tree.
- `markProjectWorkspaceDirty()` avoids a tree refresh while a modal dialog is active and updates the modified indicator instead.
- The Physics dialog refreshes the tree and Properties panel after `dialog.exec()` returns.
- The Physics Apply callback now also catches unexpected non-standard exceptions and reports them rather than allowing them to escape the UI callback.

This removes an unsafe re-entrant UI refresh pattern. The Windows crash was not reproduced in this Linux core-only environment, so this is a targeted stability correction, not a verified diagnosis of the user's crash.

## Preservation boundary

No changes were made to:

- CFD numerical solver algorithms or solver dispatch logic.
- VOF or Eulerian governing equations, field transport or model generators.
- CAD import/kernel logic, topology selection or viewport rendering.
- Gmsh generation/import or mesh conversion algorithms.
- ShipMesher geometry generation, `blockMesh` or `snappyHexMesh` generation logic.
- Solver monitoring, post-processing, result loading or visualization algorithms.

The change is limited to shared case initialization, case-reference consistency, settings-service preconditions, modal-safe refresh behaviour and regression tests.

## Validation performed

- Linux core Release CMake build: completed successfully.
- CTest: **70/70 passed** (`--parallel 4 --timeout 60`).
- New/updated scaffold contract test: verifies common files, idempotency, no creation of solver-specific fields, and preservation of existing ShipMesher/user dictionaries.
- Unified case architecture test: verifies common workspace initialization and shared Physics routing.
- Existing single-phase, VOF, Eulerian, solver-execution, monitoring, visualization and post-processing regression tests: all passed as part of the 70-test suite.

## Validation not available in this environment

The configured preset has `CFDWORKBENCH_BUILD_GUI=OFF`; OpenCASCADE was also not found. The Qt 6 / VTK 9.4 Windows GUI target therefore was not compiled or launched here. No Windows MSVC GUI smoke test, interactive Physics-dialog test, or actual OpenFOAM Foundation 14 `blockMesh`, `snappyHexMesh`, `gmshToFoam`, `checkMesh` or `foamRun` execution was performed.

Run the Windows validation script on the target machine:

```powershell
Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass
.\scripts\build-test-windows.ps1 -Parallel 2
```

After a successful build/test, launch with:

```powershell
.\scripts\build-test-windows.ps1 -Parallel 2 -Launch
```

Then manually test both CAD-first and mesh-first flows: generate the case, generate/convert the mesh, apply a Physics setting, close and reopen the project, confirm that the setting and native dictionary remain, change a boundary condition, apply again, and run case preflight. The Windows interactive test remains the acceptance gate for confirming that the reported GUI closure no longer occurs.

## Reproducible portable validation commands

From the source root on a Linux build host with the required CMake/compiler dependencies:

```bash
cmake --build --preset linux-core-release --parallel 8
python3 tests/case_flow_architecture_structure_test.py
python3 tests/phase6_shared_workflow_regression_test.py
ctest --test-dir build/linux-core-release --output-on-failure --parallel 4 --timeout 60
```

The final run on 2026-12-04 completed with **100% tests passed, 0 tests failed out of 70** (21.79 seconds). The two explicit Python architecture/regression checks also passed. These are portable core and source-contract checks; they do not substitute for the Windows GUI and Foundation 14 runtime acceptance tests described above.
