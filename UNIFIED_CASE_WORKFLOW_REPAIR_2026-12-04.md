# CFDWorkbench — Unified Case Workflow Repair

**Source baseline:** `benchmarks(20261204-154438).zip`  
**Workbench version in source:** M17.3 / 0.8.0  
**Prepared:** 4 December 2026  
**Delivery type:** corrected source package / portable Release validation candidate

## 1. Release status

The December 4 source archive registered `case_flow_architecture_structure` in CMake but did not contain `tests/case_flow_architecture_structure_test.py`. CTest therefore invoked a non-existent test file. This delivery restores that test as a meaningful source-architecture regression guard; it does not remove the test or weaken its assertions.

The case-based Physics dialog also placed the ship-specific scheme profiles on the separate `fvSchemes` task page. Normal Simulation Tree routing opens a focused task and hides the tab strip, so opening the `Models` task did not expose those ship profiles. This delivery adds the four explicit ship-CFD combinations to the visible Models task and wires each selection to the matching turbulence model, wall treatment, and existing ship numerical-scheme profile.

**This is a portable Release-validated source candidate, not yet a Windows-accepted GUI release.** The Linux environment used for this build has no Qt 6 desktop SDK, MSVC 2022, Windows runtime, or OpenFOAM Foundation 14 installation. The Windows `qt_widgets_startup_smoke` failure and interactive Physics/BC workflow therefore remain target-machine acceptance gates. No claim is made that the reported silent Windows exit has been reproduced or fixed.

## 2. Changes in this delivery

### `tests/case_flow_architecture_structure_test.py` — added

Restores the missing CTest source and checks the architecture contracts that matter to the repair:

- Case identity remains independent of mesh-bound engineering metadata.
- A loaded Gmsh mesh retains a valid active OpenFOAM case reference.
- ShipMesher/snappy case creation initializes and registers the case and synchronizes the project solution settings.
- A validated blank scaffold can be promoted in place for the supported 3D single-phase Gmsh workflow, while VOF/Eulerian case generation remains on dedicated paths.
- Physics pages resolve the active case and use the common `PhysicsConfigurationService` with task-specific scopes.
- Cell-zone editing remains owned by the mesh/engineering-model workflow.
- Native writes retain scoped file ownership, backup/atomic-write behavior, and dictionary bootstrap through the existing project-settings service.
- Ship-CFD presets are available on the Models task page.

### `src/ui/physics_setup_dialog.h` — modified

Adds the `m_shipCfdProfile` control member for the Models page.

### `src/ui/physics_setup_dialog.cpp` — modified

Adds four explicit ship presets:

1. k-ω SST + standard wall functions
2. k-ω SST + continuous Spalding wall treatment
3. k-ε + standard wall functions
4. k-ε + continuous Spalding wall treatment

Choosing a preset synchronizes the turbulence model, `nut` wall treatment and the existing ship numerical-scheme preset (`shipSst` or `shipKEpsilon`). The scheme selector is updated programmatically even though the scheme task page is hidden while the Models task is open. The selected configuration is still passed through the existing case-scoped writer; there is no second dictionary writer.

The default remains **Custom**, so opening an existing case does not silently replace its current model or numerical settings. The user must deliberately select a ship preset.

## 3. Architecture retained

This patch did not replace the existing architecture. The supplied source already contains the unified active-case route and the December 2 corrective case changes. The following code paths remain the source of truth:

`Project → Active OpenFOAM Case → Mesh → scoped Physics/Solution configuration → native OpenFOAM files → execution/monitoring → results/post-processing`

CAD/ShipMesher/snappy and blank-case/Gmsh workflows continue to register or promote a case into that shared active-case context. Physics, materials, models, boundary conditions and initialization continue to use the same `PhysicsConfigurationService`, with a defined scope per task. Native dictionary editing and existing project settings services remain intact.

No renderer, CAD kernel, mesh-generation, conversion, solver-numerics, monitoring, results or post-processing implementation was modified.

## 4. Validation evidence

### Build

Command:

```bash
cmake --preset linux-core-release
cmake --build --preset linux-core-release --parallel 8
```

Result: **portable C++ Release core build passed**.

Build configuration:

- `CMAKE_BUILD_TYPE=Release`
- `CFDWORKBENCH_BUILD_GUI=OFF`
- `CFDWORKBENCH_ENABLE_VTK=ON`
- `CFDWORKBENCH_REQUIRE_VTK=OFF`

The GUI target was not built because Qt 6 is unavailable in this environment. The presence of VTK enabled in the cache does not mean the Qt/VTK GUI was compiled.

### Tests

Command:

```bash
ctest --test-dir build/linux-core-release --output-on-failure -j 4
```

Result: **70/70 tests passed**.

This includes the restored `case_flow_architecture_structure` test; physics configuration, project settings, mesh/case generation, VOF/Eulerian, solver execution, monitoring, visualization, post-processing, and mock-runner integration tests; and the analytic Poiseuille reference check.

The `qt_widgets_startup_smoke` test is registered only for GUI builds and was not part of this 70-test portable-core configuration.

### Benchmarks

`cfdworkbench_solver_monitoring_benchmark`:

- Synthetic input: 400,000 lines / 28,500,000 bytes.
- Elapsed: 5.610 s.
- Throughput: approximately 71,304 lines/s and 5.08 MB/s.
- This measures synthetic solver-log parsing only, not CFD solver throughput.

`cfdworkbench_visualization_case_benchmark 1000 40`:

- 1,000 synthetic time directories.
- 40 inspection iterations / 40,000 discovered directory entries.
- Elapsed: 0.0446 s.
- Throughput: approximately 896.5 case-inspection scans/s.
- This measures filesystem/time-directory discovery only, not VTK rendering or viewport FPS.

## 5. Target-machine acceptance still required

The following have **not** been verified by this delivery:

- Native Windows MSVC 2022 + Qt 6.12 + VTK 9.4 GUI compilation and launch.
- `qt_widgets_startup_smoke` on Windows.
- Interactive CAD import and snappyHexMesh workflow on Windows.
- Interactive Models preset selection, boundary-condition Apply, GUI responsiveness and native directory/file inspection on Windows.
- Direct native-dictionary edit followed by GUI reload/reopen behavior on Windows.
- OpenFOAM Foundation 14 `foamDictionary`, `checkMesh` and real solver execution.
- Real ship CFD resistance benchmarks or VTK rendering-performance measurements.

For the prior Windows smoke failure, run from the extracted source root:

```powershell
.\scripts\diagnose-qt-smoke.ps1 -Configuration Release
```

Attach `qt_widgets_startup_smoke_Release.log` and `build\windows-msvc2022\Testing\Temporary\LastTest.log`. Keep `qt_widgets_startup_smoke` enabled. The faulting module/exception or failed UI-contract line is needed before making a targeted fix; changing timeout or disabling the test without evidence would only hide the failure.

After the Windows smoke passes, exercise both complete case routes (CAD → ShipMesher/snappy and blank case → Gmsh import) through Apply, Run, results and rerun before marking the release accepted.

## 6. Modified-file summary

- Added: `tests/case_flow_architecture_structure_test.py`
- Modified: `src/ui/physics_setup_dialog.h`
- Modified: `src/ui/physics_setup_dialog.cpp`
- Added: `UNIFIED_CASE_WORKFLOW_REPAIR_2026-12-04.md`

All other project modules are retained from the supplied December 4 source archive.
