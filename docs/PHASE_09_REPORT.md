# CFD Workbench — Phase 9 Implementation Report

**Release:** `1.0.0`
**Checkpoint:** `v1.0.0-phase9`
**Phase:** Embedded Live Visualization
**Parent:** Phase 8 redo on the corrected Phase 7 baseline (`58673da`)

## Objective

Embed OpenFOAM result-field visualization inside the existing Qt 6 viewport using VTK, while preserving the current project, mesh, solver-execution and Phase 8 monitoring architecture. The existing mesh viewport must remain usable when VTK is not installed.

## Implemented changes

### 1. Optional Qt6/VTK application target

- Project version advanced from `0.9.0` to `1.0.0`.
- Added optional VTK 9.2+ detection with the required OpenFOAM reader, Qt integration, filter and rendering components.
- Added strict Qt-major compatibility gating: the discovered VTK package must declare `VTK_QT_VERSION=6` and expose `VTK::GUISupportQt`.
- Added `CFDWORKBENCH_REQUIRE_VTK` for target-machine verification. Normal configuration can still fall back to the preserved QPainter viewport when VTK is absent.
- Added `Qt6::OpenGLWidgets`, VTK imported libraries and `vtk_module_autoinit` to the VTK-enabled desktop target.
- Sets the VTK-compatible default `QSurfaceFormat` before `QApplication` is constructed.

### 2. Portable OpenFOAM case/time discovery

Added `src/backends/openfoam/visualization_case.*`, a Qt-independent inspector that checks the case dictionary and standard polyMesh files, enumerates numeric time directories, chooses the numerically latest time and discovers supported fields `p`, `p_rgh`, `U`. It does not write any case files.

### 3. Embedded VTK result viewport

Added `src/ui/viewport_placeholder_vtk.cpp` while retaining `src/ui/viewport_placeholder.cpp` as the QPainter fallback. The public `ViewportPlaceholder` interface and existing MainWindow wiring remain in place.

The VTK viewport implements:

- `vtkOpenFOAMReader` result loading through a conventional empty `.foam` marker file;
- pressure (`p`), modified pressure (`p_rgh`) and calculated velocity magnitude (`|U|`) selection;
- shaded surface, scalar contours and wireframe modes;
- scalar bar/legend with field title and current scalar range;
- velocity arrow glyphs capped at 1,200 sample points;
- Runge–Kutta 4/5 streamlines from a fixed minimum-X inlet seed line;
- isometric, ±X, ±Y, top and bottom camera presets;
- manual and five-second auto-refresh;
- asynchronous VTK reading via `QThreadPool`, with data/actor updates on the GUI thread and stale-request generation guards;
- cleanup on project/mesh replacement and restoration of the imported mesh view.

### 4. MainWindow wiring

Added **Results → Load OpenFOAM Results** and **Refresh Visualization** actions. On solver run, the viewport attempts to load the case and enables automatic refresh when a valid result case is present. When a project/mesh replaces the current one, the previous result actors and timer are cleared.

### 5. Tests, benchmark and target-machine verifier

- Added 15 direct visualization-case inspection checks and a CTest contract.
- Added a source/UI integration structure test for Phase 9 and preservation of corrected Phase 7 fixes.
- Added `tools/benchmark_visualization_case.cpp`, a repeatable synthetic time-directory discovery benchmark.
- Added `scripts/verify-phase9.ps1`. It requires Qt6-enabled VTK, then delegates through the existing Phase 0–8 Windows verifier chain, copies VTK runtime DLLs into Debug/Release deployments and runs both GUI startup self-tests.
- Updated README, roadmap and current handoff; Phase 10 remains animation/post-processing.

## Regression preservation

The implementation is additive. It does not change OpenFOAM solver numerics, case dictionary generation, WSL argv construction, process supervision or Phase 8 monitoring data formats. It preserves the corrected `this->openProject()` action, global `CMAKE_AUTOMOC ON`, and the scrollable OpenFOAM Integration panel. A separate QPainter viewport source remains the no-VTK fallback.

## Known limitations

- The available execution host has no Qt or VTK SDK. The VTK-only GUI translation unit has not been natively compiled or launched in this session.
- No real OpenFOAM case was loaded into VTK during this session. Actual pressure/velocity rendering and automatic refresh against `foamRun` output require the Windows target acceptance.
- GUI result loading creates an empty `<case-name>.foam` marker if absent. The portable inspector does not create it.
- Streamline seeds are fixed near the minimum-X plane, and thus are best suited to predominantly +X inlet flow. Arbitrary inlet directions need a seed editor in a later iteration.
- Glyph count is limited to 1,200 sampled points; this is a display/performance bound, not a solver mesh limit.
- Animation, transient time slider and video export are Phase 10.
- The synthetic benchmark measures case/time-directory discovery only. It is not VTK rendering performance, OpenFOAM solver throughput or CFD numerical validation.

See `docs/PHASE_09_VERIFICATION.md` for the precise test/benchmark evidence and remaining acceptance steps.
