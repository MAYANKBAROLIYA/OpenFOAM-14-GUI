# Phase A handoff — velocity fields and VTK visualization

## Project identity and baseline

- Application: CFD Workbench 0.8.0.
- Uploaded source archive: `RELEASE_METADATA_M7_CANDIDATE.zip`.
- Its own metadata identifies it as a cumulative M0–M10 checkpoint despite the
  M7 candidate filename.
- User project root: `C:\CFDWorkbenchNEW`.
- Target toolchain: Windows 11, Visual Studio 2022 MSVC x64, Qt 6.12.0,
  VTK 9.4.2, OpenCASCADE 7.9.3, WSL2 Ubuntu 24.04, OpenFOAM Foundation 14.
- This overlay preserves the current source structure and existing modules.

## Phase A work completed in this overlay

1. Validate the OpenFOAM internal volume mesh before accepting a snapshot.
2. Validate `U`, `p`, and `p_rgh` component counts, tuple counts and finite
   values in the selected VTK result.
3. Compute and expose max |U| as a diagnostic.
4. Reject a malformed/non-finite snapshot instead of replacing a good displayed
   result with a blank/invalid dataset.
5. Keep the previous valid snapshot and restore its time selection when a later
   snapshot fails.
6. If the first/latest read fails before any snapshot has loaded, populate the
   time selector from the reader's numeric time list so the user can select an
   earlier time.
7. For 3D results, cut the internal volume through the mid-plane normal to the
   smallest non-zero bounding-box span. The supplied thin-extrusion case uses
   the Z normal.
8. Add `Mid-plane slice` and `Slice filled contours` display modes.
9. Explicitly select the active point scalar before banded contour generation;
   convert selected cell data to point data when needed and verify tuple counts.
10. Add a standalone reader/slice/contour diagnostic script and structural
    regression coverage.

## Files in the overlay

- `src/ui/results_viewport_vtk.cpp` — full modified replacement.
- `tests/milestone8_visualization_structure_test.py` — full modified test.
- `scripts/validate-vtk-openfoam-results.py` — new manual runtime diagnostic.
- `INSTALL_PHASE_A_VTK_RESULTS.txt` — extraction and Windows build steps.
- `CHANGE_REPORT_PHASE_A.md` — implementation and supplied-case analysis.
- `TEST_RESULTS_PHASE_A.txt` — reproducible test summary.
- This handoff file.

No solver, mesh-generation, physics, case dictionary, ParaView-launch, or
runtime-deployment source was intentionally rewritten in this phase.

## Exact supplied-case diagnosis

Case archive: `OpenFOAM14_3D.zip`.
Case: `flow_over_a_cyllinder`.
Mesh: 9,856 internal cells and 12,760 points. Bounding box approximately
2.0 × 1.0 × 0.1 m. The reader's mid-plane cut normal to Z contains 4,928 cells.

The solution diverges very rapidly:

- At 0.01 s, max |U| ≈ 7.24676 m/s and max Co ≈ 0.418.
- At 0.02 s, max |U| ≈ 220.833 m/s and max Co ≈ 22.018.
- At 0.03 s, max |U| ≈ 351,506 m/s and max Co ≈ 238.351.
- By 0.07 s, VTK still reports finite arrays but max |U| ≈ 2.65804e18 m/s.
- From 0.08 s, the VTK reader output has non-finite pressure values; velocity
  also becomes non-finite from 0.14 s onward in the VTK 9.6.2 runtime used for
  this investigation.
- At 0.35 s, max Courant number is approximately 1.776e102. The solver then
  terminates in a floating-point exception in `GAMGSolver::scale` (exit 136).

The case uses fixed `deltaT 0.01`, Crank–Nicolson time integration, unbounded
`linearUpwind` for `div(phi,U)`, two PIMPLE outer correctors, ten pressure
correctors and equation relaxation 1. The numerical cause requires a separate
solver/case investigation. This overlay does not modify those settings.

A mesh patch named `symmetry` is stored as type `wall`, and `0/U` sets `noSlip`.
Confirm whether this is intentionally a physical end wall or was intended to
be a symmetry plane. Do not silently change it. The cylinder patch is named
`cyllinder` in this imported mesh.

## Runtime test facts

The manual diagnostic uses Python VTK 9.6.2 in this environment. It reports:

- 0.01 s: U and p are complete cell arrays; the mid-plane slice and filled
  contour output are produced.
- 0.02 s: same pipeline output, but max speed has already reached 220.833 m/s.
- 0.03 s: same pipeline output, but max speed is 351,506 m/s and is physically
  unusable for this water/incompressible case.
- Full scan: latest snapshot with finite VTK `U` and `p` arrays is 0.07 s, but
  the computed velocity magnitude is about 2.658e18 m/s and must not be called
  a valid physical solution.

In this VTK runtime the reader exposes float arrays and overflows very large
field values. The supplied ASCII field files contain huge numeric values, but
this reader representation becomes non-finite at later times. The application
now rejects a snapshot when any discovered required field is non-finite. The
standalone diagnostic deliberately distinguishes a VTK-readable field from a
physically credible CFD result.

## Validation status

- Portable core CMake build: completed with GUI disabled.
- Portable CTest: 48/48 passed.
- Release core build: completed with GUI disabled.
- Release CTest: 48/48 passed.
- Phase A structural test: passed.
- Python validator syntax check: passed.
- VTK 9.6.2 actual reader, slice and contour pipeline: passed for 0.01, 0.02,
  and 0.03 s; late-time non-finite values reproduced.
- Native Windows MSVC GUI build: not run because this host lacks the Windows
  Qt/VTK SDK.
- Target VTK 9.4.2 compile/runtime: still required.
- Stable Foundation 14 cylinder run: still required.

Do not claim this phase is target-machine accepted or CFD validated until the
native Windows build and stable cylinder test succeed.

## Next work sequence

### A1 — target-machine integration check

1. Extract the overlay into `C:\\CFDWorkbenchNEW`.
2. Build the Release GUI using the exact commands in `INSTALL_PHASE_A_VTK_RESULTS.txt`.
3. Load the uploaded case. Confirm that a failed newest time leaves the full
   time list available. Select 0.01 s and inspect the mid-plane slice and
   filled contours.
4. Compare the same field/time with ParaView. Record VTK version, arrays,
   associations and ranges.
5. Test that selecting an invalid later time does not blank the last valid view.

### A2 — stable case needed for acceptance

Create a separate copy of the cylinder case and review `checkMesh`, BCs,
`deltaT`/Courant control, time scheme and convection scheme. Review the imported
`symmetry` end-face patch and wall treatment. Run a numerically stable short
case and inspect the wake at multiple written times. Do not alter the only
original case copy while debugging.

### B — live results and playback

Implement/verify a reliable asynchronous state machine: discover new times,
wait for complete fields, retain last valid frame, do not reread unchanged
folders, stop live-follow at solver end, and require explicit Play for
post-run animation. Live-follow and historical playback remain separate.

### C — force and drag/lift

Implement Foundation 14 `forces` and `forceCoeffs` function objects. Read actual
patch-integrated output and verify coefficient histories; do not estimate
surface forces from GUI pressure contours.

### D — project-level configuration

Introduce a persisted project configuration model so Physics, Solution and
Monitors can be configured before the OpenFOAM case exists. Generate Case
should serialize and validate the configuration rather than being the only
place to edit it.

### E — algorithm/time controls

Separate Steady/Transient mode, pressure-velocity coupling (SIMPLE/PISO/PIMPLE)
and time discretisation (Euler/backward/CrankNicolson). Expose only combinations
supported by the selected Foundation 14 solver module.

### F — GUI cleanup and complete acceptance

Fix startup floating controls and contextual properties routing; then run the
full Windows GUI/runtime, ParaView, live-results, stop, playback and benchmark
acceptance suite. Preserve all existing Gmsh, CAD, mesh, physics, dictionary,
solver, runtime deployment and regression functionality.
