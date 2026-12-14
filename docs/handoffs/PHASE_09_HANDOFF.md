# CFD Workbench — Phase 9 Handoff

**Application version:** `1.0.0`
**Phase:** 9 — Embedded Live Visualization
**Branch:** `phase9-live-visualization`
**Parent:** Phase 8 redo (`58673da`), based on corrected Phase 7 (`5777c36`)
**Next phase:** Phase 10 — Animation and Post-processing

## Starting checkpoint and preservation

This source tree is the Phase 9 implementation based on the corrected Phase 7 and Phase 8 redo checkpoints. Do not replace it with the older Phase 7 ZIP or prior Phase 8 archive. Preserve the existing history and tags, including `v0.8.0-phase7-windows-corrected` and `v0.9.0-phase8`.

The following user-confirmed Windows baseline corrections remain present: `this->openProject()` in the QAction connection; `set(CMAKE_AUTOMOC ON)` in the top-level CMake file; and the `QScrollArea` wrapper identified by `openFoamIntegrationScrollArea` in `src/ui/openfoam_panel.cpp`. The temporary `DEBUG: Help button clicked.` line is absent. Phase 8 monitoring remains in the source.

## Phase 9 implementation

- Optional VTK 9.2+ renderer integrated into the existing `ViewportPlaceholder` interface. VTK must be built for Qt 6 and the same MSVC/Qt kit as the app.
- OpenFOAM result reader for `p`, `p_rgh` and `U`; calculated `|U|`; surface, contours and wireframe; scalar legend; sampled velocity vectors; fixed minimum-X streamline seeds; camera presets.
- Manual and five-second refresh, with reads dispatched to `QThreadPool` and renderer changes queued to the GUI thread. Each reader update requests `SetRefresh()` to invalidate cached file information. Requests during a read coalesce into one follow-up, including the final refresh requested when a solver stops.
- Results menu actions: load a case and refresh current visualization.
- Qt-independent `inspectVisualizationCase()` checks controlDict, ASCII polyMesh presence, numeric time folders and supported field files. It is read-only.
- Original QPainter viewport remains the no-VTK fallback. Phase 9 does not alter solver numerics, case generation, WSL process launch or Phase 8 monitoring.

## Files added or extended

- `src/backends/openfoam/visualization_case.*` — portable case/time/field inspection.
- `src/ui/viewport_placeholder_vtk.cpp` — VTK UI implementation.
- `src/ui/viewport_placeholder.cpp` — preserved fallback, same public interface.
- `tests/visualization_case_tests.cpp` — case inspector contracts.
- `tests/phase9_embedded_visualization_structure_test.py` — source/UI structure and Phase 7 fix preservation checks.
- `tools/benchmark_visualization_case.cpp` — repeatable synthetic filesystem discovery benchmark.
- `scripts/verify-phase9.ps1` — Windows Qt6/VTK configure, Phase 0–8 regression chain, deployment and startup smoke.
- `docs/OPENFOAM_EMBEDDED_VISUALIZATION.md`, `docs/PHASE_09_REPORT.md`, `docs/PHASE_09_VERIFICATION.md`.

## Portable validation and benchmark

The non-GUI portable CTest suite has passed 18/18 in GCC 14.2 Debug, GCC 14.2 Release, GCC ASan+UBSan Debug and Clang 17 Debug. Direct contract checks: core 104, mesh 32, physics 51, solver execution 35, monitoring 27, visualization case 15.

The synthetic fixture benchmark uses 1,000 numeric time directories and 100 inspector calls per measured run. Three runs measured 1,329–1,403 case metadata scans/second (median 1,363). This is not a VTK rendering benchmark, OpenFOAM solver benchmark or CFD accuracy validation.

## Required Windows acceptance (not executed in the portable host)

This Linux validation host has no Qt6/VTK SDK, MSVC, Windows, PowerShell, WSL2 or Foundation 14. Consequently the VTK translation unit has not been compiled here, the Windows application has not been launched from this Phase 9 source, and no real OpenFOAM result has been rendered. Do not mark the native VTK feature as target-machine accepted until these steps pass.

From the Windows project root, with a VTK 9.2+ MSVC 2022 x64 build compiled against the same Qt6 kit:

```powershell
.\scripts\verify-phase9.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -VtkDir "C:\VTK\lib\cmake\vtk-9.4" `
  -VtkBin "C:\VTK\bin" `
  -Launch
```

After the verifier completes, load a real Foundation 14 case through **Results → Load OpenFOAM Results**. Check `p` or `p_rgh`, `|U|`, contours, vectors, streamlines, legend, camera, manual refresh, five-second refresh while running, and the final refresh after Stop. Confirm that imported mesh display returns when a result case is cleared or a new mesh/project is selected.

The GUI writes an empty `<case-name>.foam` marker when loading a case if the marker does not exist. This is the conventional VTK OpenFOAM reader entry point; it does not edit OpenFOAM dictionaries or field files. The portable inspector itself remains read-only.

## Phase 10 boundary

Phase 10 should add explicit time selection, play/pause/step, timeline and speed controls, and optional replay/video export on top of the Phase 9 reader. Preserve the VTK reader, thread-safety/generation handling, QPainter fallback and solver backend. Do not alter solver numerics for visualization.
