CFD WORKBENCH 0.8.0 — PHASE 2 LIVE RESULTS VISUALIZATION

This source continues the Phase 1 Geometry/Mesh viewport release. Phase 2 adds
background live-result discovery and VTK snapshot preparation, first-result
attachment, final post-exit scan, pause/resume without solver interruption,
configurable refresh intervals and visualization quality, latest-frame coalescing,
stale frame rejection, preservation of the previous valid frame and camera,
expanded flow/turbulence field discovery, and background scalar/vector statistics.

Recommended install: extract CFDWorkbench_Phase2_Live_Results_Overlay.zip directly
over the existing Phase 1 project source folder.

Portable validation: GCC 14.2 Release core build passed and CTest 65/65 passed
in bounded batches. The host had GUI and VTK disabled. Windows MSVC/Qt/VTK GUI
compile, real WSL OpenFOAM live-result runtime and measured 7.5-million-cell
performance are still target-machine acceptance items.

See START_HERE_PHASE2_LIVE_RESULTS.txt and docs/PHASE2_LIVE_RESULTS_VALIDATION.md.
