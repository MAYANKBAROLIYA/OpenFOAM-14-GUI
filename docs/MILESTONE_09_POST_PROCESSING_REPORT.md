# Milestone 9 — Quantitative Post-processing Report

**Date:** 23 November 2026  
**Application checkpoint:** 0.8.0 (development milestone M9)  
**Parent checkpoint:** M8 embedded 2D/3D visualization  
**Next milestone:** M10 end-to-end integration and engineering validation

## 1. Objective

Add quantitative engineering post-processing to the existing CFD Workbench. M9 is additive: it uses the M8 Results viewport for transient time navigation and adds a separate Post-processing workspace. It does not replace the CAD/mesh viewport, the M8 Results tab, the M7 monitoring panels, the M6 process runner or the OpenFOAM solver.

The source of measurements is actual OpenFOAM `postProcessing/` output and the existing case-local `.cfdworkbench/foamRun.log`. The implementation does not synthesize CFD field values or pretend that the analytical reference profile is simulation output.

## 2. Delivered capabilities

### 2.1 Data ingestion

The Qt-independent core reads function-object tables below `<case>/postProcessing/` and the Workbench's Foundation 14 solver log. It supports the common OpenFOAM ASCII time-table layout used for:

- point probes;
- line sampling / sampled profiles;
- surface and volume function-object tables;
- forces and force coefficients;
- patch flow histories;
- residual and continuity histories parsed from the actual M6 log format.

Vector columns are expanded into named components (for example `Ux`, `Uy`, `Uz`) rather than treating a vector as an opaque scalar. `forceCoeffs` tables preserve their distinct force and moment coefficient labels. Data-type filters include an `Other histories` category for generic valid history tables.

The reader is bounded: at most 512 files, 8 MiB per file, 64 MiB aggregate input, 200,000 data rows per file and depth 12 by default. It skips symbolic links, unreadable files and non-finite samples, and reports truncation/warnings rather than silently claiming a complete dataset.

### 2.2 Plots and statistics

The workspace provides:

- residual versus sample order, cumulative inner linear-solver iterations or simulation time;
- continuity history versus simulation time;
- pressure and velocity component/magnitude versus sampled position;
- force, drag, lift and moment coefficient histories when corresponding function-object data exists;
- boundary flux and inlet/outlet balance histories;
- pressure-drop history from paired inlet/outlet pressure measurements;
- selectable X and Y columns, with selection retained when the table refreshes;
- minimum, maximum, arithmetic mean, RMS and trapezoidal integral against the selected X coordinate.

The M6 log records individual linear-solver `No Iterations` values but does not provide SIMPLE outer-iteration identifiers. The UI therefore exposes cumulative **linear-solver iterations**, not a fabricated SIMPLE iteration count.

### 2.3 Engineering-derived quantities

- **Pressure drop:** inlet area-average pressure minus outlet area-average pressure. Only matching actual simulation times are retained.
- **Flow balance:** paired inlet/outlet oriented fluxes are combined into net flux and relative imbalance. Only matching actual time samples are used; no ungrounded interpolation is applied.
- **Velocity-based flow:** the generated `U` option integrates normal velocity over the patch. `phi` / `rhoPhi` use the actual solver face-flux field and preserve the field's own dimensions.
- **Forces:** `forces` and `forceCoeffs` output remains distinct. Coefficient reference density, velocity, length, area, directions and centre of rotation must be checked for the actual case before generating the setup.

For the existing M5 incompressible setup, `p` is kinematic pressure. M9 reports values in the dimensions carried by the OpenFOAM field; it does not relabel kinematic pressure as Pa or silently multiply by density.

For 2D cases represented by a one-cell-thick extrusion with `empty` front/back patches, area/volume/flux integrations use the mesh's real extrusion depth. M9 does not silently normalize results to unit depth. Document the modeled thickness when comparing a planar per-depth reference.

### 2.4 Foundation 14 setup and execution

Foundation 14 dictionary contract: when this file is passed directly to `foamPostProcess -dict`, each selected function-object entry (probes, sets, forces, etc.) is written at the dictionary root. Do not add a second `functions { ... }` wrapper. Foundation 14 `foamPostProcess` resolves and reads the fields required by each selected function object; adding a standalone `readFields` function object is not supported by this utility and causes an `Unknown function type readFields` fatal error. A `functions { ... }` block inside `controlDict` is a different context.

M9 can create a separate `system/cfdworkbenchPostProcessingDict` containing requested function objects for:
- point `probes`;
- line `sets`;
- `volFieldValue` averages/integrals;
- `surfaceFieldValue` averages/integrals;
- oriented patch flow histories;
- inlet/outlet pressure histories;
- `forces` and `forceCoeffs`.

It also creates `system/cfdw-postprocess.sh`. The helper requires an active OpenFOAM environment, stages the case under Linux-native `/tmp`, executes `foamPostProcess -dict`, and copies back only M9-owned `cfdw*` output directories. It does not rewrite `system/controlDict`, solver dictionaries or the user's existing `functions` entries, and does not erase previous post-processing output. If the setup file already exists, generation refuses to overwrite it.

Foundation 14 documentation describes `foamPostProcess` dictionary, time and latest-time selection; `volFieldValue` includes volume average/integral operations; `surfaceFieldValue` includes area average/integral and oriented flux operations. The generated setup uses these Foundation-family concepts, but actual execution must still be verified with the user's installed Foundation 14 build and chosen case patches/fields.

### 2.5 Time-dependent analysis and export

- Select all available samples, latest time or a time selector passed to `foamPostProcess`.
- Compare a measured quantity at two exact time samples; the function rejects absent/nonmatching times instead of inventing interpolated values.
- Use the M8 Results viewport's time steps for transient field navigation/playback.
- Export one table or the full loaded dataset to CSV.
- Export the current plot image.
- Export an HTML engineering report with data source, warnings, table metadata and numeric statistics.

The report and exported tables are based on loaded files; a scan-limit warning is preserved if the bounded reader had to stop early.

## 3. User interface integration

M9 adds a dedicated Post-processing dock/workspace to the existing MainWindow. The workspace includes case selection/refresh, data-type and table selection, generated setup controls, run controls, field/patch/reference inputs, time scope, X/Y quantity selectors, plot, statistics, numerical samples, time comparison, transient navigation and exports.

The existing M8 Results viewport object is passed into the M9 workspace. No second unrelated result viewer is introduced. The Geometry/Mesh viewport and Simulation Tree remain owned by their existing components.

## 4. Preservation and non-goals

The following are not changed/replaced by M9:

- existing CAD import and CAD-aware Geometry/Mesh viewport;
- Gmsh mesh generation/import and MSH 4.1 model data;
- M4 engineering-model serialization and boundary-condition data;
- M5 case generation, MSH 4.1-to-2.2 conversion, WSL `/tmp` path fix and `checkMesh` path;
- M6 OpenFOAM process start/stop/restart, stdout capture and `foamRun.log`;
- M7 residual, mass balance, force and simulation-progress monitoring;
- M8 VTK Results viewport, field rendering, camera and patch controls;
- numerical algorithms inside OpenFOAM.

M9 is not the final full CAD-to-solver 2D workflow. It post-processes real 2D and 3D OpenFOAM cases; full 2D geometry creation, mesh generation, named boundary selection and BC editor remain in the known improvement backlog. M9 does not add a new CFD solver or claim numerical convergence/accuracy.

## 5. Verification

> **Historical checkpoint note:** The M9-only test counts below describe the original M9 checkpoint and are retained for milestone history. They are superseded for the cumulative source tree by the integrated Phase B–F verification: GCC 14.2 Debug **49/49** and Release **49/49**. The current report and target-machine acceptance gates are in `docs/handoffs/PHASE_B_TO_F_FINAL_HANDOFF.md`.


### Portable C++ build and regression

- GCC 14.2 Debug configure/build: passed.
- Full Debug CTest suite: **35/35 passed**.
- GCC 14.2 Release configure/build: passed.
- Release CTest coverage: **35/35 passed**, executed as two bounded batches (tests 1–22 and 23–35); the two boundary tests were also rerun individually.
- Added `post_processing_contract` coverage for actual-format table parsing, vector columns, force coefficients, pressure-drop/flow-balance derivation, stats, exact-time comparison, CSV/report output, function-object setup and preservation of prior dictionaries.
- Added `milestone9_post_processing_structure` to protect GUI wiring and M0–M8 integration contracts. It also runs the generated Bash helper against a fake `foamPostProcess` to test whitespace-safe `/tmp` staging and selective output copy-back; this does not execute OpenFOAM.
- Existing M0–M8 tests remain in the CTest suite.

### Not run in this environment

This Linux environment did not contain the user's Windows/MSVC toolchain, Qt 6.12 MSVC SDK, Qt-enabled VTK or OpenCASCADE C++ SDK. It also did not contain WSL2 or OpenFOAM Foundation 14 executables. Consequently, this report does **not** claim:

- native Windows Qt/MSVC/VTK compile or application startup;
- Qt dock/dialog interaction on the user's Windows machine;
- Foundation 14 runtime acceptance of every generated function-object dictionary;
- execution of `foamPostProcess` against a real solved case;
- physical accuracy of derived pressure/flow/force values from a real CFD case;
- a new solver run or numerical benchmark.

The generated runner's Bash syntax was checked in the portable Linux environment. The M9 dictionary, parser and integration behavior are covered by unit/structural tests, but target-machine runtime validation remains required.

## 6. Target-machine acceptance gates

1. Use the M9 package in a fresh Windows folder; never overwrite the user's M5/M7/M8 working folders.
2. Run `scripts/verify-milestone9.ps1` from Visual Studio 2022 x64 Developer PowerShell with Qt 6, Qt-enabled VTK and the existing OpenCASCADE installation.
3. Open the application and verify the original Geometry/Mesh viewport, M8 Results tab and M7 monitoring panels remain functional; open the M9 Post-processing dock.
4. In a solved 2D Poiseuille case, generate probes/line/volume/surface/flow setup, run the Foundation 14 helper, load the actual output, export CSV/plot/HTML, and compare the sampled velocity profile against `examples/PoiseuilleChannel/reference_profile.csv` at the channel mid-length. The reference file is analytical, not CFD output.
5. In a solved 3D case, configure a valid patch force coefficient reference and pressure/flow measurements; compare integrated flow and forces with independent calculations or an external reference.
6. Verify original `controlDict`, existing function objects and previous `postProcessing` output are unchanged apart from the new M9 files and M9-owned result folders.
7. Record Foundation 14 version, actual generated dictionary, log, mesh depth, pressure dimensions, patch names, unit conventions, warnings and results. Do not accept based only on process exit code.

## 7. Next milestone

M10 is end-to-end integration and engineering validation. The exact next-chat instructions are in `docs/handoffs/MILESTONE_09_HANDOFF_NEW_CHAT.md`.
