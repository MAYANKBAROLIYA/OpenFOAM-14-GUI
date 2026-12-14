# M10 benchmark — 2D lid-driven cavity, Re = 100

A 1.0 m × 1.0 m square cavity with a 1.0 m/s moving top lid, stationary no-slip side/bottom walls, and a 0.001 m one-cell extrusion with `frontAndBack` set to `empty`. Kinematic viscosity is 0.01 m²/s, giving Re = U L / nu = 100. The mesh is 128 × 128 × 1 hexahedral cells.

The case is steady-state SIMPLE using bounded linear-upwind momentum convection. `movingLid` is a distinct wall patch with a prescribed tangential velocity. `stationaryWalls` contains the left, right and bottom walls. Pressure is kinematic pressure, with a reference cell/value in `SIMPLE`.

Run via `../../../../scripts/run-milestone10-foundation14.sh --only cavity` from the repository root, after sourcing OpenFOAM Foundation 14. Do not treat `foamRun` exit code alone as convergence or validation. Inspect the `checkMesh` and `foamRun` logs and compare both centreline profiles against `benchmarks/M10/reference/ghia_re100_u.csv` and `ghia_re100_v.csv` using `scripts/compare_ghia_cavity.py`.

The reference data are Ghia, Ghia & Shin (1982), Re=100. Data transcription and attribution are recorded in the M10 benchmark README and validation report. The threshold is a screening criterion, not a universal guarantee of discretisation independence.
