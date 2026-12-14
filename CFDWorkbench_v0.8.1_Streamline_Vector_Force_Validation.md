# CFD Workbench 0.8.1 — Streamline, Vector and Resultant Force Fix

**Package type:** Full source hotfix archive  
**Application baseline:** 0.8.0  
**Package label:** 0.8.1 Streamline / Vector / Force Fix  
**Source baseline:** `benchmarks(20261130-115358).zip` supplied for this update

## Change summary

### 1. Vector-field rendering

- Vector glyph sampling now uses the asynchronously prepared **internal-volume point data**, not the extracted exterior surface. This avoids sampling mostly no-slip wall points and rendering arrows that appear missing or near-zero.
- The vector mask and glyph input use the same prepared internal dataset as the selected velocity vector array.
- Glyph scaling uses the worker-computed internal velocity-magnitude statistics instead of scanning surface statistics.
- The base mesh is rendered translucent while vectors/streamlines are active so interior glyphs are not hidden behind the opaque exterior skin; scalar views restore the original opaque appearance.
- Selecting the vector workspace now requests full internal data even when the result viewer was initially displaying surface-only data.
- If the viewer is in **Boundary patches only** mode, selecting vectors first switches back to the normal Surface result representation. A boundary-only snapshot intentionally does not contain the volume mesh required for interior vectors.

### 2. Streamline rendering

- Streamline tracing now uses the same prepared internal-volume point data as the vector glyph pipeline.
- Selecting the streamline workspace requests internal-volume preparation asynchronously; it no longer relies on boundary-surface interpolation.
- The selected velocity vector is checked for a valid three-component point array before either visualization proceeds.
- Streamline seed controls are null-checked before use, avoiding dereferences when controls or actors are not yet initialized.
- Existing generation guards, background preparation, live snapshot flow, and camera-preservation behavior remain in place.

### 3. Actual resultant force calculation

- Added `calculateResultantForces()` for actual `forces.dat` tables.
- For each function-object table and time sample, the dimensional Cartesian resultant is calculated component-wise:

  `F_total = F_pressure + F_viscous + F_porous`

  The porous vector is included when a complete porous XYZ triplet exists; otherwise it contributes zero.
- The monitor now plots `Total Fx`, `Total Fy`, `Total Fz`, and resultant magnitude `|F|`, alongside the existing pressure, viscous and porous component histories.
- The monitor summary reports the latest actual resultant and its time.
- `forceCoeffs` tables containing only `Cd`/`Cl` are **not** converted into invented dimensional forces. A clear unavailable message is shown unless complete pressure and viscous XYZ force vectors are available.
- Resultants are kept separate per force function object / patch group; separate force tables are not silently combined.

## Targeted regression coverage

The post-processing unit tests now verify:

- Foundation 14 `forces.dat` pressure + viscous XYZ addition.
- Porous XYZ contributions when present.
- Correct vector magnitude calculation.
- Multiple force-output records and time samples.
- Coefficient-only `forceCoeffs` data is excluded from dimensional force calculation.

The Phase 2 visualization source-contract test now guards:

- Internal-volume rather than exterior-surface vector sampling.
- A shared prepared internal dataset for vectors and streamlines.
- Worker-precomputed internal velocity statistics for glyph scaling.
- On-demand internal-volume preparation from both workspaces.
- Recovery from a boundary-patches-only snapshot before entering vector/streamline mode.

## Build and regression validation performed in this environment

Environment: Linux, GCC 14.2.0, CMake 3.31.6, Ninja 1.12.1.

| Configuration | Build | CTest | Result |
|---|---:|---:|---|
| Debug portable core | PASS | 66 / 66 PASS | PASS |
| Release portable core | PASS | 66 / 66 PASS | PASS |

The full CTest suite was run in bounded batches because the WSL live-sync mock has a longer execution time. Test 59 was run separately; the other ranges were run independently. The post-final-edit vector/streamline contract and force/post-processing tests were rerun in both Debug and Release configurations and passed.

The build emits existing `BoundaryPatch::entity_tags` missing-initializer warnings in `engineering_model_setup_tests.cpp`. CMake also reports that OpenCASCADE is absent in this host, so native CAD import is disabled in these portable-core builds.

## Available Release-mode benchmarks

These are the project's existing monitoring and result-discovery microbenchmarks. They are **not** CFD-solver accuracy benchmarks or VTK rendering frame-rate measurements.

| Benchmark | Workload | Result |
|---|---|---:|
| Solver log parser | 400,000 synthetic log lines / 28.5 MB / 10 passes | 5.096 s; 78,485.50 lines/s; 5.59 MB/s |
| Visualization case inspector | 1,000 time directories / 40 inspections | 0.035562 s; 1,124.79 inspections/s |

Both benchmark executables validate their expected sample counts / latest-time discovery before reporting results.

## Validation not possible in this host

The changes to `results_viewport_vtk.cpp` and `solver_monitoring_widgets.cpp` are Qt/VTK GUI code. This Linux validation host does not contain Qt 6.12 or VTK, and the project only enables the desktop GUI build on Windows. Therefore this package has **not** been compiled or launched as a native Windows GUI here. In particular, live VTK glyph/streamline appearance and interactive force-panel presentation still require target-machine acceptance.

No real OpenFOAM solver run, ship resistance case, drag/lift reference comparison, grid/time-step convergence study, or CFD accuracy benchmark was run for this hotfix. The recorded benchmarks cover parser throughput and filesystem result-time discovery only.

### Required Windows acceptance

On the Windows development machine with the project's Qt 6.12 MSVC kit, Qt-enabled VTK 9.2+, and OpenCASCADE installation, run from PowerShell:

```powershell
powershell -ExecutionPolicy Bypass -File scripts/build-test-windows.ps1 -Parallel 2
```

Then open a real OpenFOAM result case and verify:

1. Select **Results → Vectors**, enable **Show**, and confirm arrows appear inside the flow domain rather than only on the wall surface. Vary Samples and Scale.
2. Select **Results → Streamlines**, enable **Show**, and check Forward / Backward / Both, seed position/span, and integration length.
3. Repeat from **Boundary patches only** mode; vector/streamline selection should return to a volume-capable result representation and prepare internal fields.
4. Open the force-component monitor for a case with `forces.dat`; verify the Cartesian totals and magnitude against the same-time pressure, viscous and optional porous XYZ components in that file.
5. Confirm that coefficient-only `forceCoeffs` results remain in the coefficient monitor and are not labelled as Newtons.

## Release status

The portable C++ core is built and regression-tested in Debug and Release, and the available microbenchmarks passed their self-checks. The force resultant algorithm is covered by numeric unit tests. The VTK/Qt rendering changes have source-contract regression coverage but still need a native Windows Qt/VTK build and visual acceptance. This is a **full source hotfix package**, not a prebuilt Windows executable or installer.
