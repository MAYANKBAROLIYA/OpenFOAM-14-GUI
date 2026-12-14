# CFD Workbench — integrated Phase B–F delivery handoff

**Project:** CFD Workbench 0.8.0 / `CFDWorkbenchNEW`  
**Baseline supplied in this chat:** `benchmarks(3).zip`  
**Target platform:** Windows 10/11 x64, Visual Studio 2022 (v143), Qt 6.12, VTK 9.4.2 with Qt 6 support, OpenCASCADE 7.9.3, WSL2 Ubuntu 24.04, OpenFOAM Foundation 14  
**Delivery date:** 24 November 2026

## 1. Delivery status

This is one cumulative source package based on the supplied `CFDWorkbenchNEW` archive. It retains the existing M0–M14 application structure and adds the Phase B–F integration changes described in `PHASE_A_VTK_RESULTS_HANDOFF.md`. It is not a replacement solver and it does not rewrite the established CAD, Gmsh, engineering-model, OpenFOAM conversion, solver execution, or utility-staging subsystems.

Portable validation is clean:

- Linux Debug core build: passed.
- Linux Debug CTest: **49/49 passed**.
- Linux Release core build: passed.
- Linux Release CTest: **49/49 passed**.
- The M10 mock Foundation 14 runner integration, M9 post-processing contract, and the new integrated Phase B–F acceptance test all passed.

**Target-machine acceptance is not yet complete.** This build host does not have the Windows MSVC/Qt/VTK/OpenCASCADE desktop toolchain, WSL2, or an OpenFOAM Foundation 14 installation. Consequently the Windows GUI has not been compiled/launched here and no real Foundation 14 solver or `foamPostProcess` run is claimed. See Section 7.

## 2. Phase B — live results, asynchronous updates and playback

Implemented/integrated behavior:

1. Numeric time folders are inspected and the newest complete velocity/pressure snapshot is preferred. A live-follow candidate must contain non-empty `U` and `p` or `p_rgh` files; a later incomplete time directory must not displace a complete snapshot.
2. Manual inspection remains possible for a partial/pressure-only time folder. That does not make it eligible for automatic live-follow.
3. VTK snapshot reads run asynchronously. Request generations prevent stale background reads from replacing a newer selection.
4. A failed or malformed later read leaves the last valid frame visible. If no valid frame has yet loaded, the time selector can still expose available numeric times for manual selection.
5. The viewport skips a VTK reload when the requested/latest time has not changed.
6. The live discovery poll is separate from historical playback. It only attaches to a complete snapshot and stops when the solver reports completion.
7. Historical playback requires explicit Play after the solver stops; playback is not silently started at solver completion. Playback controls are disabled during an active solver run.

Relevant implementation: `src/backends/openfoam/visualization_case.*`, `src/ui/results_viewport_vtk.cpp`, `src/ui/post_processing_widgets.cpp`, `src/app/main_window.cpp`.

## 3. Phase C — patch-integrated forces and coefficient histories

The force pipeline uses OpenFOAM function objects, not pressure-contour estimates:

- `forces` and `forceCoeffs` are generated for selected wall patches.
- The Foundation 14 force library and reference inputs are written: `rhoInf`, `CofR`, `dragDir`, `liftDir`, `pitchAxis`, `magUInf`, `lRef` and `Aref`.
- The analysis path reads the function-object output tables, including Cd, Cl and pitching-moment coefficient columns where present.
- The Monitor workspace clearly distinguishes actual function-object results from contour visualization.
- Project monitor patch names and reference vectors are validated before case generation; malformed, non-finite or zero coefficient directions are rejected when coefficient monitoring is enabled.

Relevant implementation: `src/backends/openfoam/post_processing.*`, `src/core/project_simulation_setup.*`, `src/app/main_window.cpp`, `src/ui/post_processing_widgets.*`.

## 4. Phase D — saved project-level configuration before case generation

Added a versioned project simulation setup (`schema=1`) persisted in project metadata. It is independent of the generated case, so it can be prepared before a mesh/case exists.

The setup stores:

- Steady/transient intent and pressure–velocity coupling.
- `ddtSchemes` selection and time controls (`endTime`, `deltaT`, write interval).
- Pressure, outer and non-orthogonal corrector counts.
- Residual, force-coefficient, mass-balance and flow-rate monitor selections.
- Monitor patch names, flux field, force reference values, force directions and moment centre.

The Project Simulation Setup dialog separates Solution and Monitors. The existing Physics/Engineering Model remains the authoritative store for material, turbulence model, cell zones and boundary conditions; it is not duplicated into the new setup model. Generate Case validates the stored settings against the loaded 3D mesh/Physics patch contract, persists the validated configuration, generates the case and installs selected force/flow function objects. Existing project files without this optional field remain readable.

## 5. Phase E — Foundation 14 solver mode, coupling and time schemes

The configuration distinguishes the three independent decisions:

- **Simulation mode:** Steady or Transient.
- **Pressure–velocity coupling:** SIMPLE, PISO-style or PIMPLE.
- **Time discretisation:** a Foundation 14 `ddtSchemes` expression (steadyState, Euler, backward or supported Crank–Nicolson expressions; `localEuler` is identified as pseudo-time rather than physical transient time).

For the Foundation 14 `incompressibleFluid` case-generation path, steady mode is constrained to SIMPLE. Transient mode uses PISO-style (PIMPLE with one outer corrector) or PIMPLE with an explicit outer-corrector count. Incompatible mode/coupling/ddt combinations are rejected before generation. The case-generation dialog and the project setup retain the same settings and defaults; changing mode in the project setup also moves the ddt choice to a compatible default when needed.

The selected scheme profile and term-specific scheme controls remain Foundation 14-oriented, with the local installed Foundation 14 environment/tutorials authoritative for optional runtime scheme availability.

## 6. Phase F — GUI workflow and compatibility integration

- Floating startup docks are normalized back into the intended Simulation Tree / Properties / OpenFOAM / Console layout after layout restoration.
- Simulation Tree selection remains connected to contextual Properties content and task routing.
- Selecting solution controls before a case exists opens the saved Project Simulation Setup instead of an empty case file picker.
- Configured monitor choices control the availability of the matching monitor tabs while preserving the underlying monitor data pipelines.
- Existing CAD/geometry preview, pre-mesh naming, Gmsh MSH 4.1 workflow, OpenFOAM conversion, M12 boundary conditions, M13 Solution workflow, M14 staged mesh utilities, solver process control, and existing benchmark/validation scripts are retained.

## 6.1 Foundation 14 `foamPostProcess -dict` dictionary correction

The previous M9/M10 failure reported `keyword type is undefined` at a nested `functions` dictionary. The direct dictionary passed to Foundation 14 `foamPostProcess -dict` must contain the function-object entries at the dictionary root. An extra `functions { ... }` wrapper makes `functions` itself appear as a function object lacking its required `type` entry.

This delivery removes that extra wrapper from:

- The M9 post-processing dictionary generator.
- The 2D cavity centreline sampling dictionary generator.
- The supplied Poiseuille, lid-driven-cavity, 3D duct and DFG cylinder M10 post-processing dictionaries.

Regression checks now assert root-level function-object entries in the generated and bundled dictionaries. The mock runner tests pass. This addresses the reported dictionary-structure failure mode, but it still requires a real `foamPostProcess -dict` invocation under the user's OpenFOAM Foundation 14 WSL environment before it can be called runtime-verified.

## 7. Validation record and limitations

### Executed successfully on this host

| Check | Result |
|---|---:|
| Linux Debug configure/build (`linux-core-validation`) | Passed |
| Linux Debug CTest, parallel 4 | 49/49 passed |
| Linux Release configure/build (`linux-core-release`) | Passed |
| Linux Release CTest, parallel 4 | 49/49 passed |
| Phase B–F integrated structure check | Passed |
| M9 post-processing structure and mock runner contract | Passed |
| M10 benchmark harness | 13/13 passed |
| M10 full mock Foundation runner | Passed |
| Solver process-control and WSL wrapper syntax tests | Passed |
| Existing CAD, Gmsh, mesh I/O, physics, solver, monitoring and visualization contract regressions | Passed |

The portable configure emitted the expected warning that OpenCASCADE is unavailable on this Linux host; therefore native CAD import was not built in this environment. The portable presets intentionally set `CFDWORKBENCH_BUILD_GUI=OFF`.

### Not executed here — target-machine acceptance still required

1. Configure/build the Windows GUI with MSVC 2022, Qt 6.12, VTK 9.4.2 Qt-enabled, and OpenCASCADE 7.9.3. Run the application startup smoke check.
2. Confirm CAD import/preview and geometry-based named selection before meshing; generate both blockMesh and Gmsh meshes and inspect physical groups/patch names.
3. Run the installed Foundation 14 case checks: `blockMesh`, `checkMesh`, `foamRun` and `foamPostProcess -dict system/cfdworkbenchPostProcessingDict -latestTime`.
4. Run a steady SIMPLE case and a transient PISO-style/PIMPLE case. Inspect the generated `fvSolution`, `fvSchemes`, `controlDict`, and failure-retention behavior.
5. Run a live-results case: verify complete-field waiting, last-valid-frame retention, no redundant refresh, stop-at-end behavior, explicit playback and a multi-time VTK/ParaView comparison.
6. Verify Cd/Cl/Cm histories and flow/mass-balance histories from actual Foundation 14 function-object output on a case with known patch names and valid reference values.
7. Complete the supplied Poiseuille, Re=100 Ghia cavity, 3D duct and optional DFG Re=20 benchmark comparisons using the scripts in `benchmarks/M10` and `scripts`.

Do not interpret portable C++/mock acceptance as a Windows GUI, ParaView, OpenFOAM parser, or numerical CFD validation.

## 8. Starting the next session

Use this cumulative ZIP as the sole code baseline. Do not use the unrelated IMP2/RC-IMP-2 archive or older Chorin/SIMPLE project checkpoints.

Before changing code again, perform the Section 7 target-machine checks and attach:

- The Windows Release build log (including the CMake configure summary and GUI self-test).
- The real WSL/Foundation 14 `foamPostProcess` log for a generated monitor dictionary.
- One steady and one transient case's generated `fvSolution`, `fvSchemes` and `controlDict`.
- A results-viewer log/screenshots showing live follow and explicit historical playback.

The next unresolved work is target-machine integration/acceptance, not another Phase B–F implementation pass unless these tests expose a concrete defect.
