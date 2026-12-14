# Milestone 10 — End-to-end integration and engineering validation

**Application checkpoint:** 0.8.0  
**Date:** 2026-11-23  
**Status:** M10 implementation and portable validation complete; native Windows/WSL acceptance and live CFD benchmark runs remain required.

## 1. Objective

M10 consolidates the cumulative M0–M9 workbench into a verifiable engineering workflow. It does not replace the CAD, mesh, physics, OpenFOAM, monitoring, VTK visualization, or post-processing components. It adds reproducible benchmark cases, profile comparators, an OpenFOAM Foundation 14 execution harness, source-case preflight, run-artifact audit, split regression scripts, and a complete acceptance checklist.

The intended workflow remains:

```text
Create Project
  -> Import CAD
  -> Inspect Geometry
  -> Generate Mesh
  -> Set Up Engineering Model
  -> Generate OpenFOAM Case
  -> Convert Mesh
  -> Run checkMesh
  -> Configure / Run OpenFOAM
  -> Monitor Solver
  -> Visualize Results
  -> Post-process Results
  -> Export Data
```

## 2. Additive implementation and preservation rules

- The existing C++17 / Qt 6 Widgets / OpenCASCADE / Gmsh / WSL2 / OpenFOAM Foundation 14 architecture is unchanged.
- Existing M0–M9 source and workflows remain in the cumulative source tree.
- M10 does not change the numerical solver algorithms, M5 conversion implementation, M6 process-control implementation, M7 monitoring, M8 Results viewport, or M9 post-processing services.
- The previous Poiseuille reference case under `examples/PoiseuilleChannel` is used unchanged as the canonical M9 2D case. M10 only supplies a separate sampling dictionary and run copy.
- Every real benchmark runs against a copied case staged under Linux-native `/tmp`; original benchmark source folders are not edited.
- The optional DFG cylinder runner also stages its case in `/tmp` and uses Foundation 14 list-aware `foamDictionary` paths for polyBoundaryMesh patch updates.
- The application version remains `0.8.0`; M10 is a development checkpoint, not a public 1.0 release.

## 3. Benchmark suite

### 3.1 Mandatory 2D Poiseuille channel

Source: `examples/PoiseuilleChannel`  
Sampling dictionary: `benchmarks/M10/config/poiseuillePostProcessingDict`

| Parameter | Value |
|---|---:|
| Dimension | 2D, one `empty` extrusion cell |
| Mesh | 400 × 40 × 1 (16,000 cells) |
| Length × height | 2.0 m × 0.02 m |
| Extrusion depth | 0.001 m |
| Kinematic viscosity | 1.0e-5 m²/s |
| Kinematic pressure drop | 0.06 m²/s² over 2.0 m |
| Solver | Foundation 14 `incompressibleFluid`, PIMPLE |
| Analytical bulk speed | 0.100000 m/s |
| Analytical peak speed | 0.150000 m/s |
| Hydraulic-diameter Reynolds number | 400 |

The parabolic reference is

`u(y) = DeltaP/(2 nu L) * y * (H-y)`.

The automated screening limits are 5% for relative profile L2 error, bulk-velocity error, and peak-velocity error. The profile is sampled at the channel mid-length. This is an analytical comparator; a real CFD run must generate the sampled profile before the comparator can pass.

### 3.2 Mandatory 2D lid-driven cavity

Source: `benchmarks/M10/2D/LidDrivenCavity`

| Parameter | Value |
|---|---:|
| Dimension | 2D, one `empty` extrusion cell |
| Mesh | 128 × 128 × 1 (16,384 cells) |
| Domain | 1.0 m × 1.0 m |
| Extrusion depth | 0.001 m |
| Moving lid | 1.0 m/s in +X, its own `movingLid` patch |
| Other walls | No-slip, stationary |
| Kinematic viscosity | 0.01 m²/s |
| Reynolds number | 100 |
| Solver | Foundation 14 `incompressibleFluid`, steady SIMPLE |
| Sampling | Ux at x=0.5, Uy at y=0.5, 129 samples each |

The centreline profiles are compared with the Re=100 data of Ghia, Ghia & Shin (1982), `benchmarks/M10/reference/ghia_re100_u.csv` and `ghia_re100_v.csv`. Initial screening limits are RMS error <= 0.10 and maximum absolute error <= 0.20 when normalized by lid speed. These are screening limits, not mesh-independent acceptance limits. The moving-lid condition is present in this supplied case; a complete interactive moving-wall BC editor in the general GUI remains part of the known workflow backlog.

### 3.3 Mandatory 3D square duct

Source: `benchmarks/M10/3D/SquareDuct`

| Parameter | Value |
|---|---:|
| Dimension | True 3D volume mesh (no `empty` patch) |
| Mesh | 120 × 24 × 24 (69,120 cells) |
| Length | 2.0 m |
| Cross-section | 0.02 m × 0.02 m |
| Kinematic viscosity | 1.0e-5 m²/s |
| Kinematic pressure drop | 0.06 m²/s² |
| Solver | Foundation 14 `incompressibleFluid`, steady SIMPLE |
| Sample plane | x=1.0 m, z=0.01 m; 101 points across y |

The profile is compared with the fully developed rectangular-duct analytical Fourier-series solution. Initial screening limit is 10% relative profile L2 error. The x=1 m station is an initial validation station, not proof that the flow is fully developed: inspect pressure/velocity development at additional axial stations and perform a mesh refinement study before acceptance.

### 3.4 Optional 2D cylinder: DFG 2D-1, Re=20

Source: `benchmarks/M10/2D/DFGCylinderRe20`  
Runner: `scripts/run-milestone10-dfg-cylinder.sh`

| Parameter | Value |
|---|---:|
| Domain | `[0, 2.2] × [0, 0.41] m` minus cylinder |
| Cylinder centre / diameter | `(0.2, 0.2) m` / `0.1 m` |
| Mean inlet velocity | 0.2 m/s (parabolic profile, maximum 0.3 m/s) |
| Kinematic viscosity | 0.001 m²/s |
| Reynolds number | 20 |
| Mesh | Gmsh extrusion, one cell in z, ASCII MSH 2.2 |
| Outputs | Drag/lift coefficients and two pressure probes |

Published FeatFlow DFG stationary Re=20 comparison values included in the case are Cd=5.57953523384, Cl=0.010618948146 and delta-p=0.11752016697. Screening limits are 5% relative for Cd and delta-p, and 0.005 absolute for Cl. These are external reference values, not CFD results from this package. The optional case needs WSL Gmsh and `gmshToFoam`, so it is not part of the mandatory `--only all` runner.

## 4. Automated scripts

| File | Purpose |
|---|---|
| `scripts/validate_milestone10.py` | Source-case preflight and real-run audit; distinguishes source readiness from physical validation |
| `scripts/run-milestone10-foundation14.sh` | Stages/runs Poiseuille, cavity and 3D duct using Foundation 14; saves logs, profiles, comparison JSON/text and audit |
| `scripts/run-milestone10-dfg-cylinder.sh` | Optional Gmsh → MSH 2.2 → gmshToFoam → checkMesh → foamRun → foamPostProcess cylinder flow |
| `scripts/foam_sets_to_csv.py` | Strict converter for OpenFOAM sampledSets raw files; explicit component indexes; rejects duplicate/non-finite samples |
| `scripts/compare_ghia_cavity.py` | Re=100 cavity centreline comparison with Ghia reference data |
| `scripts/compare_rectangular_duct.py` | 3D duct Fourier-series profile comparison |
| `scripts/compare_dfg_cylinder.py` | DFG Re=20 force/probe comparison |
| `scripts/verify-milestone10.ps1` | Native Windows build, regression, Qt deployment, GUI self-test and optional WSL runs |
| `scripts/verify-milestone10.sh` | Portable Debug/Release build, split CTest batches, source preflight and syntax checks |

### Mandatory Foundation 14 run

From Ubuntu-24.04 / WSL2:

```bash
source /opt/openfoam14/etc/bashrc
cd /path/to/CFDWorkbench_M10_Integration_Validation
bash scripts/run-milestone10-foundation14.sh --only all
```

Artifacts are written under `validation-results/M10/run-*`. The runner captures `blockMesh`, full `checkMesh`, `foamRun`, and `foamPostProcess` logs for each benchmark; then extracts actual solver samples, compares them, and writes `openfoam-run-audit.json` plus `M10_RUN_SUMMARY.md`. A run is not accepted merely because `foamRun` exits zero: the audit also requires non-zero output time, mesh-check evidence, actual sample files, profile comparison reports and normal solver termination. Review every warning and convergence history.

Individual cases may be run with `--only poiseuille`, `--only cavity`, or `--only duct`. The optional cylinder is:

```bash
bash scripts/run-milestone10-dfg-cylinder.sh
```

It writes `validation-results/M10/dfg-cylinder-*`.

## 5. Verification performed in this development environment

### Portable C++ build and regression

- Toolchain: GCC 14.2, CMake 3.31.6, Ninja.
- Debug portable core build: all 44 build steps completed.
- Release portable core build: all 44 build steps completed.
- Debug CTest: first 36 tests passed in one run; the staged-runner mock passed as a separate direct Python integration test (1/1).
- Release CTest: first 36 tests passed in one run; the staged-runner mock test passed separately (1/1).
- `milestone10_benchmark_harness_test.py`: 12/12 unit/contract tests passed.
- `milestone10_runner_mock_integration_test.py`: passed. It exercises staging, fake Foundation command ordering, result copy-back, profile conversion, comparison, and audit using deterministic synthetic profiles. It is explicitly a mock integration test, **not** an OpenFOAM CFD run.
- M10 source preflight: Poiseuille, cavity, duct, and optional DFG source checks passed.
- Both runner scripts passed `bash -n`; all new Python tools/tests passed `py_compile`; `git diff --check` passed at the checkpoint before final documentation packaging.

The CTest mock integration test is run as a separate second batch because a single combined CTest invocation hung at that final test in this container even though the test itself passes directly and under isolated CTest. The verification scripts preserve this repeatable split. Do not reinterpret this as a physics test.

### Synthetic throughput measurements (not CFD performance)

- Solver-log parser: 400,000 synthetic log lines / 28.5 MB; Debug 28,631.07 lines/s and Release 87,437.26 lines/s.
- Visualization case metadata discovery: 1,000 synthetic time directories × 40 scans; Debug 438.03 scans/s and Release 1,217.05 scans/s.

These measure parser and directory-metadata throughput only. They are not solver speed, mesh generation performance, VTK rendering FPS, or engineering validation.

## 6. Validation not performed here — mandatory target-machine acceptance

This portable environment does not contain the user's Windows/MSVC/Qt/VTK/OCCT SDK stack, WSL2, OpenFOAM Foundation 14, Gmsh or ParaView. Therefore the following are **not** claimed as passed:

1. Native Windows MSVC 2022 Debug/Release Qt/VTK/OCCT application build.
2. Qt runtime deployment and actual GUI startup / interaction.
3. CAD import, Gmsh meshing, original MSH 4.1 retention, MSH conversion and real `checkMesh` in the current M10 copy.
4. A live `foamRun` on Poiseuille, lid-driven cavity or 3D duct.
5. Actual M8 loading/rendering of the resulting 2D/3D fields.
6. Actual M9 reading/plotting/exporting those result data from the GUI.
7. Numerical agreement, convergence, grid independence, mass balance or force accuracy for any benchmark.
8. DFG cylinder Gmsh generation, `gmshToFoam`, coded boundary compilation or force/probe output.

The native Windows script is supplied for the user's known machine. Real benchmark scripts are ready to execute under Foundation 14. Until those runs are completed and their logs reviewed, M10 is **portable-validated and acceptance-ready**, not target-machine CFD-validated.

## 7. Full workflow acceptance checklist

### Windows GUI / project / CAD / mesh

- [ ] Launch deployed Debug and Release application; no missing DLL, Qt plugin or VTK module.
- [ ] Create project, save, close, reopen; verify `.cfdw` persistence and project tree.
- [ ] Import STEP/IGES/BREP/STL; inspect bodies/faces/edges and confirm CAD viewport operations.
- [ ] Generate/import a 2D one-layer mesh and a 3D volume mesh; verify topology, dimensions, physical groups and mesh statistics.
- [ ] Verify original Gmsh MSH 4.1 source file remains unchanged after conversion.
- [ ] Check all `checkMesh` reports, including determinant/skewness/non-orthogonality warnings; do not suppress.
- [ ] Set up and save/reopen material, physics, zones and boundary assignments.

### OpenFOAM execution / monitoring / visualization / post-processing

- [ ] Generate the appropriate Foundation 14 case from the GUI.
- [ ] Convert the mesh and verify nested patch types/names and zones.
- [ ] Run preflight; confirm strict missing-patch/invalid-case rejection.
- [ ] Start a non-zero-flow case from the GUI; inspect stdout/stderr and persistent log.
- [ ] Test Stop; verify the process terminates. Restart from latest time without mutating the source case.
- [ ] Confirm non-zero time advances, residual/continuity history, mass imbalance and force monitoring.
- [ ] Open 2D and 3D actual results in the M8 Results tab; inspect pressure, velocity, vectors, streamlines and patch visibility.
- [ ] Run M9 post-processing functions; inspect probe/line/surface/volume tables and units.
- [ ] Compare times, export selected/all CSV, plot images and HTML engineering report; independently inspect exported values.

### Engineering benchmark acceptance

- [ ] Poiseuille: no fatal solver error; meaningful non-zero velocity; inspect mesh quality/convergence/mass balance; profile, bulk and peak errors within the documented 5% screening limits; repeat on refined mesh.
- [ ] Cavity: distinct moving lid is applied; no-slip other walls; compare both Ghia centreline profiles; meet 10% RMS / 20% maximum screening limits; repeat on refined mesh.
- [ ] 3D duct: confirm true 3D mesh (no `empty` patch); pressure-driven flow; axial development check; compare profile at multiple stations; Fourier-series profile within 10% L2 screening limit; repeat on refined 3D mesh.
- [ ] Optional cylinder: preserve physical patch names, pass checkMesh, confirm Re=20, compare Cd/Cl/delta-p to DFG reference values; report residual/force convergence and mesh sensitivity.
- [ ] Archive all raw logs, case dictionaries, mesh statistics, output fields, raw sampledSets, comparison JSON/text and exact source revision.

## 8. Known limitations retained for final improvement work

- A complete interactive geometry-face named-selection and boundary-condition editor remains a known gap. The current mesh patch selector is not equivalent to a full ANSYS-style face named-selection workflow.
- The full upstream 2D CAD → mesh → engineering model → OpenFOAM setup path is not yet complete. M8/M9 can visualize/post-process planar 2D OpenFOAM cases, and the supplied 2D benchmark cases are runnable through scripts.
- General GUI moving-wall assignment remains incomplete even though the cavity benchmark case supplies an explicit moving lid.
- Native Windows/WSL acceptance and actual physical benchmark runs remain pending.
- A prior user M5 `test4` mesh had 72 cells below determinant 0.001 in `checkMesh`; that known warning must remain visible, not hidden or suppressed.
- The earlier M6 user-machine run completed but produced a trivial zero-flow solution. It is execution-integration evidence, not non-zero-flow validation.

## 9. Next step

M10 is the final item in the original ten-milestone roadmap. After completing native Windows/WSL acceptance and actual benchmark runs, consolidate remaining GUI/engineering gaps into a separate final-improvement phase. Do not claim commercial readiness or numerical accuracy based solely on the current portable checks.
