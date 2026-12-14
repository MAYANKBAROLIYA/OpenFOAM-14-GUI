# CFD Workbench 0.8.0 — Phase 2 Live Simulation Visualization

**Baseline:** Phase 1 full-source release `CFDWorkbench_Phase1_GeometryMesh_Full_Source.zip`  
**Phase:** 2 — Live Results Visualization  
**Date:** 29 November 2026  
**Scope:** Extend the Phase 1 CAD/mesh viewport and existing OpenFOAM Results subsystem. Phase 1 display modes, CAD style, mesh surface preparation, GPU caching and source mesh immutability are retained.

## Phase 2 requirements and implementation status

| Phase 2 requirement | Implementation | Status |
|---|---|---|
| Live result discovery while solver runs | Main-window discovery timer dispatches case inspection through a low-priority `QRunnable`; no full case/time-directory inspection on the GUI thread | Implemented |
| Attach when the first complete result appears | Background inspector waits for complete velocity and pressure (`p` or `p_rgh`) fields; successful result attaches from the already-computed inspection record | Implemented |
| Final result scan after solver exits | If no snapshot attached before exit, one final background inspection runs after solver completion to catch a final completed time directory | Implemented |
| Asynchronous OpenFOAM result reads | `vtkOpenFOAMReader` and related data preparation run in a worker; GUI thread attaches prepared datasets and updates controls | Implemented in VTK source; target compile pending |
| Do not block the solver on visualization | Solver execution/process control is separate; live follow is a reader/view timer only | Implemented |
| Pause visualization without stopping solver | `Live follow` toggle disables polling only; solver run/stop controls are unchanged | Implemented |
| Resume live follow | Re-enables the reader timer when a case is attached | Implemented |
| Configurable update cadence | 0.25, 0.5, 1, 2 and 5 second intervals; interval is shared with first-result discovery | Implemented |
| Latest-frame-wins behavior | One pending request slot coalesces timer ticks; newest request overwrites previous pending request; stale frames are dropped if a newer completed time appears during read | Implemented |
| Avoid re-reading unchanged frames | Completed time is inspected and compared with the last loaded time before VTK read | Implemented |
| Preserve last valid frame on failed/incomplete read | Invalid or partial snapshot does not replace the previous displayed snapshot | Implemented |
| Field selection for live output | Discovers common scalar/vector fields including `p`, `p_rgh`, `U`, `k`, `epsilon`, `omega`, `nut`, `nuTilda`, `rho`, `T`, `alpha.<phase>`, `U.<phase>`, `e.<phase>` and phase-qualified turbulence fields | Implemented |
| Preserve manual time selection | Selecting a historical time disables live follow so polling does not override the selected frame | Implemented |
| Live time list update | Refreshed snapshot contains discovered times; time selector is updated without blocking the GUI | Implemented |
| Configurable visualization quality | Performance / Balanced / High detail presets tune VTK LOD point counts and interaction/still update targets | Implemented in VTK source; target compile pending |
| Keep surface result rendering efficient | Reader-side cell-to-point conversion is disabled; exterior-surface extraction and point-field preparation are performed in the read worker | Implemented in VTK source; target compile pending |
| Mid-plane slice preparation | For 3D cases, worker prepares a mid-plane slice normal to the smallest bounding-box span and attaches prepared point fields | Implemented in VTK source; target compile pending |
| Full internal-volume field representation | Full volume cell-to-point conversion is requested asynchronously only when surface-only is disabled or streamlines need it | Implemented in VTK source; target compile pending |
| Scalar min/max and vector range calculation | Ranges are collected in the background from prepared display datasets and reused by field selection and vector scaling | Implemented in VTK source; target compile pending |
| Do not queue obsolete result frames | Single pending slot prevents unbounded reads/render jobs; worker re-inspects case and discards stale result if a newer completed time appears | Implemented |
| Preserve camera when new results arrive | Pipeline is rebuilt without resetting camera after initial load | Implemented |
| Keep Results and ParaView workflows | Existing result selector, workspace tabs, post-processing and external ParaView action remain in place | Preserved |
| Preserve Phase 1 CAD/mesh display | Phase 1 renderer and geometry pipeline source is retained; Phase 2 changes only Results and live integration code | Preserved by source diff and Phase 1 contracts |
| No-VTK build parity | Stub implements the interval API; application explicitly reports that embedded live visualization requires a Qt 6-enabled VTK build and avoids useless discovery polling | Implemented |

## Implementation notes

### Background discovery and snapshot processing

- The main window no longer performs first-result case inspection synchronously when a solver starts.
- First-result discovery and the final post-exit scan use `QThreadPool` low-priority workers, with generation checks and a pending flag to avoid overlapping inspections.
- The Results viewport performs manual case inspection and VTK snapshot reads asynchronously.
- Live polling has a single pending slot. Repeated timer events replace the pending request instead of building an unbounded queue.
- The reader inspects the latest complete time, loads it, and inspects again after data preparation. If a newer completed time appeared during the read, the stale frame is discarded and the latest one is requested.
- A failed or incomplete read leaves the previous valid frame displayed.

### Large-result preparation

- `vtkOpenFOAMReader::SetCreateCellToPoint(false)` avoids a duplicate full-volume cell-to-point conversion during read.
- The result multiblock is attached by `ShallowCopy`; expensive exterior geometry, surface point-data preparation, slice generation and scalar statistics are performed by the worker.
- The full internal-volume point representation is built only when required by display mode or streamlines, and that conversion also runs in a worker.
- The GUI thread receives prepared datasets and statistics; scalar/vector range changes do not scan millions of tuples on the GUI thread.
- Quality controls use VTK LOD actors; they adjust representation density and requested interaction/still update rates.

### Controls

The Results viewport exposes:
- **Live follow** — follow newly completed OpenFOAM times; disabling it does not stop the solver.
- **Update** — 0.25 s / 0.5 s / 1 s / 2 s / 5 s.
- **Quality** — Performance / Balanced / High detail.
- Existing field, time, camera, representation, colour-map, scalar range, vector and streamline controls remain available.

## Portable build and regression validation actually executed

Environment: GCC 14.2, CMake/Ninja, Release configuration, GUI disabled, VTK disabled.

```bash
cmake --build build-phase2 --parallel 6
```

Result: **PASS** (`ninja: no work to do` on the final incremental verification; the Release core build had already completed successfully after configuration).

CTest was run in bounded batches to avoid the test harness's per-command execution limit:

| CTest IDs | Result |
|---|---:|
| 1–20 | 20/20 passed |
| 21–40 | 20/20 passed |
| 41–64 | 24/24 passed |
| Test 65 `milestone10_runner_mock_integration` | Passed separately; the fake Foundation runner generated and audited all expected artifacts |
| **Total** | **65/65 passed** |

The Phase 2 source contract was also run directly and passed. Existing Phase 1 geometry/mesh, CAD architecture, mesh integration, project, solver, post-processing, multiphase and visualization regression tests passed within the grouped suite.

The mock Foundation runner is a deterministic integration mock; it is not an OpenFOAM CFD run.

## Explicit target-machine validation limits

This host does not contain the user's Windows MSVC 2022 / Qt 6.12 / VTK 9.4 C++ development toolchain. The portable Release build therefore used:

- `CFDWORKBENCH_BUILD_GUI=OFF`
- `CFDWORKBENCH_ENABLE_VTK=OFF`
- `CFDWORKBENCH_REQUIRE_VTK=OFF`

Consequently, this host did **not** compile or launch the modified Qt `MainWindow` or the VTK `ResultsViewport` translation unit. The following remain target-machine acceptance checks, not completed claims:

1. Windows MSVC 2022 / Qt 6.12 / VTK 9.4 GUI build and launch.
2. Embedded VTK live result loading against a real WSL2 Foundation 14 case.
3. Live pause/resume while a real `foamRun` is active.
4. Measured FPS, peak RAM and GPU memory on the user's 7.5-million-cell mesh.
5. Full performance verification when displaying a full internal-volume representation; the default surface-only path is the intended low-cost mode.

No OpenFOAM solver runtime, real ship CFD simulation, or 7.5-million-cell interactive performance benchmark was run in this host. The 65/65 result verifies portable core contracts, structure and mocked workflows, not those target-machine runtime properties.

## Windows target-machine build and acceptance

From `C:\CFDWorkbench_Multiphase` in Visual Studio 2022 Developer PowerShell, keep the already verified Qt and VTK SDK paths in the local CMake cache and rebuild all targets:

```powershell
cmake --build .\build\windows-msvc2022 --config Release --parallel 2
ctest --test-dir .\build\windows-msvc2022 -C Release --output-on-failure
.\build\windows-msvc2022\Release\CFDWorkbench.exe
```

Confirm that CMake reports Qt 6 enabled with VTK 9.4 and that `results_viewport_vtk.cpp` is compiled. Then use a running transient OpenFOAM case and verify: first result attaches asynchronously; Live follow can be paused and resumed without stopping `foamRun`; the chosen update interval is respected; the time list advances; manual time selection disables follow; field switches update the displayed frame; and the camera remains fixed as new times arrive.

For the 7.5-million-cell case, record the mesh/case dimensions, time to first frame, sustained frame rate, CPU RAM, GPU memory, and whether Performance/Balanced/High detail presets change interaction latency as intended. These measurements are required before claiming target performance certification.
