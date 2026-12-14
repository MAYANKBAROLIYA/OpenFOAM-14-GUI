# CFD Workbench 0.8.0 — Phase A VTK results fix

## Scope

This is a focused replacement overlay for the supplied 0.8.0 cumulative source
checkpoint. It addresses the first priority in the handoff: inspect the actual
OpenFOAM fields, prevent invalid snapshots from reaching the display pipeline,
and expose the internal flow field of a 3D mesh using a mid-plane slice.

It is **not** a complete implementation of the other pending milestones and is
not a prebuilt Windows application.

## Source changes

### `src/ui/results_viewport_vtk.cpp` — full replacement

- Marks the OpenFOAM reader modified after changing the selected time, so cached
  reader execution does not silently keep an older snapshot.
- Locates the internal volume mesh separately from its boundary patch datasets.
- Validates `U`, `p`, and `p_rgh` arrays for the expected component count,
  association tuple count, and finite numeric values before accepting a result.
- Computes the maximum velocity magnitude using `std::hypot` to avoid the
  avoidable overflow caused by manually squaring large vector components.
- Rejects an invalid field snapshot before replacing the displayed dataset.
  When a previous snapshot exists, the existing asynchronous failure path
  retains that frame and restores its time selection.
- When the very first/latest requested time cannot be loaded, still populates
  the time selector from the reader's discovered time list. This gives the user
  a way to select an earlier readable time instead of being left with an empty
  timeline.
- Adds a 3D mid-plane cut through the internal volume mesh. The cut normal is
  selected from the smallest non-zero bounding-box span, which selects Z for
  the supplied thin-extrusion cylinder case.
- Adds `Mid-plane slice` and `Slice filled contours` display modes. For a 3D
  result with a valid slice, the mid-plane slice is initially selected so the
  internal wake is not hidden behind only the outer domain surfaces.
- Converts selected cell fields to point data where required by the filled
  contour filter, explicitly activates the intended point scalar, and checks
  tuple counts before invoking the banded contour filter.
- Reports the maximum |U| in the viewport status and warns above 10,000 m/s.
  This is a diagnostic warning only; no scalar clipping or fabricated data is
  introduced.
- Removes a duplicate request-generation increment during case clearing.

### `tests/milestone8_visualization_structure_test.py` — full replacement

- Adds structural checks for internal-mesh field validation, 3D plane cutting,
  the new slice modes, active scalar selection, last-valid-frame reporting, and
  the ability to access a discovered timeline after an initial read failure.
- Verifies that the manual VTK/OpenFOAM diagnostic script remains present.

### `scripts/validate-vtk-openfoam-results.py` — new file

- Loads an OpenFOAM case using `vtkOpenFOAMReader`.
- Checks the internal mesh, cell/point field associations and finite values.
- Generates a mid-plane cut, converts cell data to point data, derives |U|,
  and executes a banded filled-contour filter.
- Supports selected times or `--all-times`.
- Reports extreme speeds and the latest VTK-readable time without claiming
  that a finite/contourable snapshot is a physically valid CFD result.

## Case diagnosis from the uploaded `OpenFOAM14_3D.zip`

The uploaded case is `flow_over_a_cyllinder`, OpenFOAM Foundation 14, using
`incompressibleFluid`. Its internal mesh contains 9,856 cells and 12,760 points.
Its bounding-box spans are approximately 2.0 m in X, 1.0 m in Y, and 0.1 m in Z;
the diagnostic mid-plane is therefore normal to Z and contains 4,928 slice
cells at the tested time steps.

The case is already numerically divergent. The actual solver log records:

| Time | Maximum Courant number | VTK-reported maximum |U| |
|---:|---:|---:|
| 0.01 s | 0.418 | 7.24676 m/s |
| 0.02 s | 22.018 | 220.833 m/s |
| 0.03 s | 238.351 | 351,506 m/s |
| 0.35 s | 1.776 × 10^102 | non-finite in VTK output |

The all-time VTK diagnostic found the latest snapshot with finite `U` and `p`
arrays at 0.07 s, but its maximum speed is already approximately
2.65804 × 10^18 m/s. It is finite as a VTK value, not physically credible.

In the VTK 9.6.2 runtime used for this investigation, the OpenFOAM reader
produced `vtkFloatArray` field arrays. Pressure overflows the reader's numeric
array representation from 0.08 s onward; velocity also overflows at 0.14 s.
The solver later terminates with a floating-point exception in
`GAMGSolver::scale` (exit code 136). The late-time arrays must not be used as a
physical wake result.

The case uses `deltaT 0.01`, `CrankNicolson 1`, and
`div(phi,U) Gauss linearUpwind grad(U)`. `fvSolution` uses PIMPLE with two outer
correctors and ten pressure correctors, with equation relaxation set to 1.
These settings require a separate numerical-stability review; this overlay does
not modify the CFD solver or case dictionaries.

A patch named `symmetry` is stored as a `wall` patch and has `noSlip` in `0/U`.
That may be intentional for finite-span end walls, but if it is intended to be a
symmetry plane it is a boundary-condition mismatch and must be reviewed before
a new physical validation run. The `top` and `wall` patches are also `noSlip`.
No boundary condition was silently changed in this package.

## Validation performed in this environment

- Portable core CMake build with GUI disabled: completed.
- Portable core CTest: 48/48 passed.
- Release core CMake build with GUI disabled: completed.
- Release CTest: 48/48 passed.
- Updated M8 VTK structural test: passed.
- Python syntax check for the added validator and structure test: passed.
- VTK 9.6.2 runtime: the reader + mid-plane slice + filled-contour pipeline
  completed for 0.01, 0.02, and 0.03 s. The late-time failures were reproduced
  as non-finite VTK arrays at 0.08 s and later; the all-time scan identified
  0.07 s as the latest finite-array snapshot.

The host does not contain the Windows MSVC/Qt/VTK SDK. Therefore the modified
Qt/VTK C++ source has **not** been compiled or launched against the target
Windows Qt 6.12 / VTK 9.4.2 installation. The native Windows build and GUI
runtime test remain mandatory acceptance checks.

## Not included in this phase

- No CFD numerical solver change or new claim of a stable cylinder simulation.
- No live-monitoring/animation lifecycle redesign beyond protecting the result
  reader's accepted snapshot and exposing times after an initial read failure.
- No `forces` / `forceCoeffs` drag/lift implementation.
- No project-level pre-case configuration architecture redesign.
- No SIMPLE/PISO/PIMPLE and time-discretisation UI redesign.
- No broad startup/workspace cleanup.

See `docs/handoffs/PHASE_A_VTK_RESULTS_HANDOFF.md` for the next steps.
