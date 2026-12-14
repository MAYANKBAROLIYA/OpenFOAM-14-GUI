# CFD Workbench — current development handoff

> Read `M17_1_NEXT_VALIDATION_HANDOFF.md` first before changing this repository. It is the authoritative current transfer for the M17.1 corrective source release, its exact portable test evidence and the remaining Windows/WSL acceptance work. This file retains older M0–M10 architecture history as an audit trail.

**Current checkpoint: M17.1 corrective source release — portable Release core build passed; 52/52 CTest tests passed across bounded batches; Windows GUI and real Foundation 14 acceptance remain pending.**

> Historical M0–M10 sections below are retained as audit material and contain superseded “next milestone” instructions. For current scope and target acceptance, use `M17_1_CORRECTIVE_RELEASE_NOTES.md` and `M17_1_NEXT_VALIDATION_HANDOFF.md`.
**Application version:** `0.8.0` (CMake / README version retained)

## Current M17.1 corrective checkpoint (2026-11-25)

- Staged WSL runs now mirror live postProcessing `.dat` tables while foamRun is active and publish complete U plus p/p_rgh time snapshots into the original whitespace-containing case path.
- Animation transport button pointers are retained across the Data Reports-to-Animation reparenting; during a solver run the Animation viewport follows the latest complete written time, and saved-time playback is available after completion.
- Foundation 14 `foamPostProcess` dictionaries no longer include the unsupported standalone `readFields` function object.
- Project-level `fvSchemes`, Solution and Monitor actions open focused editors; settings persist in project metadata and are applied at case generation.
- Geometry/Mesh viewport now has standard Isometric, Front, Back, Left, Right, Top and Bottom views.
- Portable Release core build and CTest 52/52 passed. Native Windows GUI/WSL/OpenFOAM acceptance is not claimed.
- See `M17_1_CORRECTIVE_RELEASE_NOTES.md` and `M17_1_NEXT_VALIDATION_HANDOFF.md` for full details.
**Integration branch:** `milestone-10-integration-validation`
**Git base commit:** `5bc8e00` (`milestone-5-3d-openfoam-case-generation-2026-11-22`); cumulative M5–M9 checkpoint files and M10 validation additions are retained in this branch
**Cumulative parent checkpoint:** `f2cfe9890ed1741a7ceeac1b790381f37bf82a05` (Milestone 4)
**Windows project root from user handoff:** `C:\CFDWorkbench_M5_SpacePath_Fix_Final_v2` (user's current local folder; confirm before running commands)

Historical previous-checkpoint marker retained for audit/legacy contract compatibility: `Current checkpoint: Milestone 6`; the previous transfer section was `Next milestone — Milestone 7`. Those are archived M6 handoff labels, not the current checkpoint. The current source snapshot preserves the cumulative working tree supplied in `MILESTONE_05_CHECK_MESH_FIX_HANDOFF.zip` (including M5/M6 working changes) and adds M7 monitoring hardening plus the permanent M5 wall/symmetry patch correction. Read `docs/MILESTONE_07_SOLVER_MONITORING_REPORT.md`, `docs/MILESTONE_07_VERIFICATION.md` and `docs/handoffs/MILESTONE_07_HANDOFF_NEW_CHAT.md` first. M7 reuses the existing Phase 8 monitoring docks/services, fixes Foundation 14 `Time = 0.001s` parsing, reports distinct observed time updates/latest positive time increment, and corrects the M5 conversion script to update/read back nested boundary-list patch properties before commit. Portable GCC 14.2 Debug and Release builds pass 33/33 CTest tests each. Native Windows MSVC/Qt GUI and a real non-zero-flow monitoring run remain unverified in this build environment. The user did demonstrate M6 `foamRun` completion after a temporary wall-patch edit, but the test was zero-flow and is not a physical validation. The prior M5 small-determinant warning remains disclosed and unsuppressed.

## Project objective

Develop a native Windows C++17 / Qt 6 Widgets CFD workbench, architecturally inspired by ANSYS Fluent, with OpenFOAM Foundation 14 as its initial numerical backend. The app manages projects, generates cases, imports/meshes geometry, launches solvers, monitors output and displays results; it does not rewrite OpenFOAM. Keep the backend boundary open to a future native C++ CFD solver.

## User-reported Windows / WSL environment

This environment was provided in the user's previous handoff; it was not re-probed by this portable Linux build:

- Windows 11, target Windows 10/11 x64.
- Visual Studio 2022 Build Tools 17.14.45; MSVC 19.44.35230 x64 (v143).
- Qt 6.12.0 MSVC 2022 64-bit under `C:\Qt`; Qt Creator 20.0.2.
- CMake 3.30.5 in Qt Creator; system CMake previously reported 4.5.0-rc3; prefer a stable CMake version.
- Ninja 1.12.1; Git 2.56.0.
- WSL2 distribution `Ubuntu-24.04`, Ubuntu 24.04.5 LTS.
- OpenFOAM Foundation 14 at `/opt/openfoam14`, shell config `/opt/openfoam14/etc/bashrc`; expected `WM_PROJECT_VERSION=14` and `foamRun` in the Foundation14 platform bin directory.
- Gmsh and ParaView are already installed. **Do not reinstall WSL, Ubuntu, OpenFOAM, Gmsh or ParaView. Do not use MinGW.**

## Architecture decisions to preserve

- Windows 10/11 x64, C++17, Qt 6 Widgets, MSVC 2022 x64, CMake and Git.
- GUI, project management, backend execution, case generation, mesh, monitoring and visualization remain separate.
- `src/backends/common/process_backend.h` defines backend-neutral `BackendCommand` and `IProcessBackend`; future native solver implementations should implement it.
- OpenFOAM / WSL-specific code stays in `src/backends/openfoam`; general mesh readers and GUI headers must not depend on WSL-specific types.
- OpenFOAM executes inside Ubuntu WSL2 via `wsl.exe`; use safe argv-based process launches, not shell-string concatenation.
- Case generation remains an independent Qt-independent service at `src/backends/openfoam/case_generator.*`.
- Mesh reading/statistics remain Qt-independent in `src/mesh/mesh_io.*`.
- OpenCASCADE is the independent CAD kernel; geometry import and display must not invoke or depend on Gmsh or an MSH file. Gmsh is a separate explicit meshing action. The current interactive 3D viewport uses Qt QPainter projection (not yet a custom GPU OpenGL renderer). VTK/Qt CFD field visualization remains a later phase. ParaView remains optional standalone post-processing.

## Milestone 7 — solver monitoring and permanent M5 patch correction (current snapshot)

- Preserves the existing Phase 8 Residuals, Mass Balance, Force Monitoring and Simulation Progress docks/services; no duplicate monitoring backend was introduced.
- Foundation 14 solver output can report time as `Time = 0.001s`. The shared time parser now accepts an optional `s` suffix with or without an intervening space and rejects invalid/non-finite values.
- The log monitor counts distinct time updates and records the most recent positive increment only for monotonically increasing time records. The Simulation Progress panel displays this count and increment; it is not labelled as a solver iteration number.
- Residual and continuity plots consume actual stdout. Force coefficients and inlet/outlet balances use only available, compatible `postProcessing` tables. The asynchronous reader remains bounded; no function objects or case dictionaries are injected.
- Permanent M5 fix: `src/backends/openfoam/three_d_case_generator.cpp` now uses Foundation 14 list-aware `foamDictionary` paths `entry0/<patch>/type` and `entry0/<patch>/physicalType`, reads both values back and aborts conversion before commit on mismatch. Do not restore the old dotted `walls.type` path. M6 strict preflight remains intact.
- Portable validation: GCC 14.2 Debug build and 33/33 CTest passed; GCC 14.2 Release build and 33/33 CTest passed. The synthetic 400,000-line parser benchmark measured 21,661 lines/s Debug and 77,854 lines/s Release. This benchmark measures parsing throughput only, not CFD solver speed or physical accuracy.
- Additional M5 conversion shell mock, M7 source-structure test, Python syntax checks and `git diff --check` passed.
- Target acceptance remains: Windows MSVC 2022/Qt 6.12 GUI build/run; real Foundation 14 conversion with new boundary patch readback; non-zero inlet-flow run exercising time, residual and continuity display; function-object outputs to exercise force and flux balance. Qt was disabled and OCCT C++ SDK was unavailable in portable Linux builds.

See `docs/MILESTONE_07_SOLVER_MONITORING_REPORT.md`, `docs/MILESTONE_07_VERIFICATION.md` and `docs/handoffs/MILESTONE_07_HANDOFF_NEW_CHAT.md`.

## Milestone 6 — solver execution hardening (preserved baseline)

- Reuses the existing Phase 7 `WslProcessRunner` / `QProcess` path. Do not duplicate the backend or rewrite its child PID/signal lifecycle.
- For M5-marked 3D cases only, preflight checks generated dictionaries and initial fields, converted `polyMesh` files/topology, patch names/types against the M5 manifest, and physical cell zones. Legacy cases without the M5 marker retain the previous lightweight preflight.
- For Linux case paths containing whitespace, the solver wrapper makes a temporary copy under `/tmp/cfdw-m6-run.*`, excluding `.cfdworkbench` and `constant/geometry`, runs `foamRun` there, then copies numeric non-zero time directories, `postProcessing` and `VTK` back. Cases without whitespace continue in place. The original source MSH 4.1 and case-local log/PID state remain in the original case.
- Existing `foamRun` output capture, case-local `.cfdworkbench/foamRun.log`, simulation-time reporting, `-latestTime` restart, PID-verified SIGTERM and 8-second SIGKILL escalation are retained.
- The functional process test exercises a fake solver from a path containing spaces, copy-back of time and postProcessing data, preservation of source geometry/logs, and both SIGTERM and SIGKILL paths. The final portable GCC 14.2 Debug and Release suites both pass 32/32 CTest tests; see `docs/MILESTONE_06_VERIFICATION.md`.
- The user subsequently exercised the WSL `foamRun` path on the test4 case after temporarily changing the nested `walls` boundary entry to `type wall; physicalType wall;`. Strict M5 preflight passed, `incompressibleFluid` launched, and the solver completed in `/tmp` staging with result copy-back reported. The initial residuals and continuity errors were all zero and all linear solvers performed zero iterations; this is process-integration evidence only, not a non-zero-flow benchmark or solver-physics validation.
- Target acceptance not claimed: fresh Windows MSVC/Qt GUI build, real Foundation 14 verification of the permanent patch fix, non-zero-flow run, Stop/restart, and duct benchmark must still be run on the target machine.

See `docs/MILESTONE_06_SOLVER_EXECUTION_REPORT.md`, `docs/MILESTONE_06_VERIFICATION.md` and `docs/handoffs/MILESTONE_06_HANDOFF_NEW_CHAT.md`.

## Milestone 5 — 3D Foundation 14 case generation (portable implementation checkpoint)

- Added Qt-independent `src/backends/openfoam/three_d_case_generator.*` and `src/ui/three_d_case_generator_dialog.*`. The service consumes the exact M4 engineering model, revalidates the on-disk source mesh/signature, checks named physical volume regions and boundary patches, and rejects stale or unsupported assignments.
- Generates a distinct 3D Foundation 14 incompressible-fluid case: `controlDict`, `fvSchemes`, `fvSolution`, `physicalProperties`, `momentumTransport`, `0/U`, kinematic `0/p`, and RAS fields (`k`, `epsilon` or `omega`, `nut`) for supported RAS models. It writes `.cfdworkbench-generated`, engineering-model metadata and exact patch/zone manifests. The original 2D `OpenFoamCaseGenerator` path is retained.
- Supported cases are one incompressible Newtonian fluid with laminar, standard `kEpsilon`, or `kOmegaSST` setup. Steady cases use `steadyState`/SIMPLE; transient cases use Euler/PIMPLE controls. This milestone does not add multi-region, compressible, thermal, multiphase or high-order mesh support.
- Correct Foundation 14 conventions are used: `controlDict` selects `solver incompressibleFluid`; `foamRun` is the executable; `physicalProperties` contains `viscosityModel constant` and kinematic `nu=mu/rho` (no `rho` dictionary entry); the original `rho` and dynamic `mu` are preserved in Workbench metadata; RAS `momentumTransport` includes `viscosityModel Newtonian`.
- Added `system/cfdw-convert-gmsh-to-foam.sh`. Because M3's source mesh is MSH 4.1 while Foundation 14 `gmshToFoam` expects legacy flat MSH 2.x records, the helper exports a separate ASCII MSH 2.2 staged file, checks physical names, runs `gmshToFoam`, applies patch types, verifies `cellZones`, executes `checkMesh`, and restores an existing `polyMesh` on failure. The original MSH 4.1 input is not overwritten.
- MainWindow now routes loaded 3D meshes to the M5 dialog and conversion route, while retaining the previous 2D case generator and 2D `empty/frontAndBack` templates. The OpenFOAM panel clears pending conversion state on process-start failure and checks completed patch/zone mappings.
- Portable CTest final state: GCC 14.2 Debug 30/30, GCC 14.2 Release 30/30, Clang 17 Debug 30/30 and GCC ASan+UBSan Debug 30/30. Direct M5 generator contract checks: 56/56 under all four configurations. The conversion shell script is syntax/mocked-command tested, including rollback when the mocked `checkMesh` fails.
- The cumulative ZIP was extracted and freshly built/tested in GCC 14.2 Debug and Release, with 30/30 CTest and 56/56 M5 direct contracts in each configuration. The portable host did not contain Qt 6/MSVC, WSL2, Gmsh or Foundation 14. Native GUI build, actual MSH conversion, Foundation `foamDictionary`, `gmshToFoam`, `checkMesh`, and a CFD run have not been performed. M3/M4 target-machine acceptance also remains open.

See `docs/MILESTONE_05_3D_OPENFOAM_CASE_GENERATION_REPORT.md`, `docs/MILESTONE_05_VERIFICATION.md`, `docs/MILESTONE_05_3D_CASE_GENERATION_GUIDE.md` and `docs/handoffs/MILESTONE_05_HANDOFF_NEW_CHAT.md`.

## Milestone 4 — 3D engineering model setup (portable implementation checkpoint)

- Added `src/physics/engineering_model_setup.*` for exact discovery of named Gmsh 3D physical volume regions and boundary patches, mesh-signature binding, material/model/zone/patch/initial/reference data, strict validation, versioned serialization and summary.
- Added `src/ui/engineering_model_setup_dialog.*` and MainWindow routing for loaded 3D Gmsh meshes. The legacy Phase 6 case-based physics path remains available for the existing 2D workflow.
- Supports one incompressible Newtonian fluid (`rho`, dynamic `mu`, derived `nu`), laminar, standard k-epsilon and k-omega SST selection; every region must be assigned to Fluid; each patch must be assigned velocity inlet, pressure outlet, no-slip wall, symmetry or open/zero-gradient. RAS intensity and length-scale inputs are stored.
- Added optional escaped `engineering_model` metadata to `.cfdw` format v1, so older projects remain readable. On reopen, the restored mesh is checked against the model signature. Importing new geometry/mesh clears stale assignments.
- GCC Debug/Release full CTest: 27/27 each; selected ASan+UBSan core contracts: 10/10; selected Clang17 core contracts: 11/11; new M4 direct tests: 38/38.
- Qt/MSVC native GUI compile/runtime remains unverified on this Linux host. M4 is not a 3D case generator: Foundation14 dictionary generation is M5. M3 actual Gmsh and `gmshToFoam`/`checkMesh` target-machine acceptance is still a prerequisite before M5.

See `docs/MILESTONE_04_ENGINEERING_MODEL_REPORT.md`, `docs/MILESTONE_04_VERIFICATION.md`, `docs/MILESTONE_04_ENGINEERING_MODEL_GUIDE.md` and `docs/handoffs/MILESTONE_04_HANDOFF_NEW_CHAT.md`.

## Milestone 3 — 3D meshing (portable implementation checkpoint)

- Added Qt-independent `src/mesh/gmsh_meshing.*` with validated settings, safe argv construction, MSH 4.1 ASCII output request, CAD solid script generation via OpenCASCADE `ShapeFromFile`, and closed-STL reconstruction scripts based on Gmsh surface classification and parametrization.
- Added UI settings dialog and MainWindow Gmsh run workflow. Gmsh runs as a separate executable through `QProcess`; output is directed to a temporary file and only moved into place after parser/physical-group/topology screening.
- Added 3D element-family counts for tetrahedra, hexahedra, prisms and pyramids; reconstructed 3D cell faces from corner topology; mapped physical surface elements onto faces; retained multiple physical memberships in MSH 4.1; fixed quadratic face association so midside nodes do not prevent a patch match.
- Added volume-group/volume-cell coverage checks and strict single-physical-patch checks for every external face. Multi-group membership is preserved for inspection but not accepted for an OpenFOAM-ready generated mesh.
- Added the rectangular duct example at `examples/meshing/rectangular_duct.geo` and the full workflow/limitations guide at `docs/MILESTONE_03_MESHING_GUIDE.md`.
- M3 does not yet supply 3D inflation controls or full solver-grade mesh metrics. Gmsh-generated mesh, `gmshToFoam`, Foundation 14 `checkMesh`, and Windows GUI need actual target-machine acceptance.

See `docs/MILESTONE_03_MESHING_REPORT.md`, `docs/MILESTONE_03_VERIFICATION.md` and the next-chat handoff for exact test evidence and next tasks.

## Completed phases

### Phase 0 — Development foundation

CMake/C++/Qt foundation, MSVC 2022 x64 preset, Git, Debug/Release and automated build verification. See `docs/PHASE_00_REPORT.md`.

### Phase 1 — Main application interface

Qt `QMainWindow`, menus, toolbar, simulation tree, viewport, properties panel, dockable output panels, layout persistence and preferences. See `docs/PHASE_01_REPORT.md`.

### Phase 2 — Project management

Qt-independent `ProjectStore`, create/open/save, `.cfdw` project format, project folder layout, recent projects, metadata autosave/recovery and error handling. See `docs/PROJECT_FORMAT.md` and `docs/PHASE_02_REPORT.md`.

### Phase 3 — OpenFOAM / WSL integration

- `BackendCommand` / `IProcessBackend` interface at `src/backends/common/process_backend.h`.
- WSL UTF-8/UTF-16LE parsing, WSL2/Ubuntu detection helpers, Foundation14 probe parsing, Windows↔WSL paths and safe argv construction in `src/backends/openfoam/wsl_utils.*`.
- Qt `QProcess` adapter, stdout/stderr, process state, errors and best-effort stop in `src/backends/openfoam/wsl_process_runner.*`.
- OpenFOAM Integration dock at `src/ui/openfoam_panel.*`.
- Detailed report/guide: `docs/PHASE_03_REPORT.md`, `docs/OPENFOAM_INTEGRATION.md`.

### Phase 4 — OpenFOAM case generator

- Typed C++ configuration and deterministic Foundation 14 generator: `src/backends/openfoam/case_generator.*`.
- GUI dialog and Main Window action: `src/ui/case_generator_dialog.*`, `src/app/main_window.*`.
- Writes `0/U`, `0/p`, `constant/physicalProperties`, `constant/momentumTransport`, `system/controlDict`, `system/fvSchemes`, `system/fvSolution` and `system/blockMeshDict`.
- Supports laminar incompressible 2D channel, velocity-inlet/pressure-outlet and pressure-driven setups; steady `steadyState` and transient `Euler`.
- Guarded `.cfdworkbench-generated` marker; refuses unmanaged non-empty output directories; preserves unrelated results on regeneration.
- WSL validation script: `scripts/validate-openfoam-case.sh` (`foamDictionary`, `blockMesh`, `checkMesh`, optional `foamRun`). Windows orchestration: `scripts/verify-phase4.ps1`.
- Reference case `examples/PoiseuilleChannel`, generated by the C++ generator; analytical profile and comparator `scripts/compare_poiseuille.py`.
- Technical explanation: `docs/OPENFOAM_CASE_GENERATION.md`; report/handoff: `docs/PHASE_04_REPORT.md`, `docs/handoffs/PHASE_04_HANDOFF.md`.

**Phase 4 validation boundary:** portable core tests cover generation/configuration and analytical formula. The reference CSV contains analytical data, not CFD result data. Windows Qt/MSVC build, WSL `foamDictionary`, `blockMesh`, `checkMesh`, `foamRun`, and solver-to-analytical profile comparison were pending at the time of Phase 4 handoff. No CFD benchmark claim is made.

### Phase 5 — Geometry and Mesh Integration

- `src/mesh/mesh_io.h/.cpp` defines a Qt-independent mesh representation, Gmsh reader, OpenFOAM polyMesh reader and statistics/quality screening.
- Gmsh reader supports ASCII MSH 2.2 and 4.x; fixtures cover 2.2 2D triangles, 2.2 3D tetrahedra and MSH 4.1 block-based node/element sections. Common line/triangle/quad/tet/hex/prism/pyramid element families are mapped. Physical names/tags are associated with topological-dimension-minus-one patch elements.
- OpenFOAM reader supports ASCII, uncompressed `constant/polyMesh/points`, `faces`, `owner`, `neighbour` and `boundary`, including patch `type`, `nFaces` and `startFace`.
- Gmsh MSH and OpenFOAM polyMesh import feed the mesh model and the central viewport. The original Phase 5 filename registration/temporary Gmsh preview was incomplete and has been superseded by the independent CAD foundation described below.
- Dynamic boundary-patch tree nodes expose patch name/type/face count and OpenFOAM start face or Gmsh physical tag. Selecting a patch highlights its viewport edges.
- Gmsh-to-OpenFOAM conversion calls Foundation 14 `gmshToFoam` via the existing WSL process adapter. A `checkMesh` action is also integrated.
- Local stats: points/elements/cells/faces/internal and boundary faces/edges/patches, bounding box, min/max edge length, degenerate polygon area and invalid connectivity.
- Documentation/scripts: `docs/PHASE_05_REPORT.md`, `docs/PHASE_05_VERIFICATION.md`, `docs/OPENFOAM_MESH_INTEGRATION.md`, `scripts/verify-phase5.ps1`, `scripts/validate-gmsh-to-openfoam.sh`, `docs/handoffs/PHASE_05_HANDOFF.md`.

**Phase 5 verification boundary:** GCC 14.2 Debug 9/9, GCC 14.2 Release 9/9, GCC 14.2 ASan+UBSan Debug 9/9 and Clang 17 Debug 9/9 CTest were run in the portable Linux environment. `cfdworkbench_mesh_io_tests` reports 32/32 fixture-based checks. This environment has no Qt 6 SDK, MSVC, Windows, WSL2, Gmsh executable or OpenFOAM Foundation 14. Therefore native Windows GUI build/startup, actual Gmsh process launch, actual `gmshToFoam` conversion and real `checkMesh` remain pending. The local quality checks are not a replacement for `checkMesh`; no CFD benchmark is claimed.

### Phase 6 — Engineering Physics Configuration

- Qt-independent service: `src/backends/openfoam/physics_configuration.*`; Qt dialog: `src/ui/physics_setup_dialog.*`; MainWindow wiring: `src/app/main_window.*`.
- Targets OpenFOAM Foundation 14 cases whose `system/controlDict` selects `incompressibleFluid`; requires `system/fvSchemes` and `system/fvSolution`.
- Fluid inputs are density `rho` [kg/m3] and dynamic viscosity `mu` [Pa s]. The service derives and writes `nu=mu/rho` [m2/s]. The incompressible pressure field is kinematic pressure [m2/s2]; density is retained in `physicalProperties` for traceability/future force reporting.
- Supports laminar, RAS `kEpsilon`, RAS `kOmegaSST`. RAS initialization computes `k=1.5(UI)^2`, `epsilon=Cmu^(3/4)k^(3/2)/L`, `omega=sqrt(k)/(Cmu^(1/4)L)` with `Cmu=0.09`; writes k/epsilon-or-omega/nut fields, wall functions, div schemes and linear-solver entries.
- Actual patches are read from `constant/polyMesh/boundary`, else `system/blockMeshDict`; every patch must be assigned once. Roles are inlet, outlet, no-slip wall, symmetry, empty and open/zero-gradient. All inlets share one velocity; all outlets share one kinematic pressure; at least one of each is required. Existing `empty` remains `empty`; processor/cyclic/wedge patches are rejected.
- Rewrites `constant/physicalProperties`, `constant/momentumTransport`, `0/U`, `0/p`, applicable turbulence fields, `system/fvSchemes`, `system/fvSolution`, and mesh patch type declarations. Original files are copied below `.cfdworkbench-backups/phase6-<timestamp>/`; atomic replacement and best-effort rollback are used.
- Windows action: Physics → Physics Models & Boundary Conditions; Materials and Boundary Conditions menu actions currently open this same unified setup dialog. Configuration writes dictionaries but does not launch `foamRun`.
- Verification scripts: `scripts/verify-phase6.ps1`, `scripts/validate-phase6-physics.sh`; technical guide `docs/OPENFOAM_PHYSICS_CONFIGURATION.md`; report and evidence `docs/PHASE_06_REPORT.md`, `docs/PHASE_06_VERIFICATION.md`, `docs/handoffs/PHASE_06_HANDOFF.md`.

**Phase 6 verification boundary:** GCC 14.2 Debug 11/11, GCC 14.2 Release 11/11, GCC 14.2 ASan+UBSan Debug 11/11 and Clang 17 Debug 11/11 CTest passed. Direct core, mesh and physics contract executables report 104/104, 32/32 and 51/51 checks. Static UI/source integration test and `bash -n` passed. Native Windows Qt/MSVC GUI compilation/startup and real Foundation 14 `foamDictionary`/`checkMesh` have not run in this Linux container. No `foamRun` simulation or CFD benchmark is claimed. The phase-specific verification report contains the exact commands and pending checks.

### Phase 7 — Solver Execution and Control

- Qt-independent preflight/argument/time parser: `src/backends/openfoam/solver_execution.*`. It reads the bounded `system/controlDict` for `solver`, `startFrom`, `stopAt`, `startTime` and `endTime`, strips `//` and `/*...*/` comments, validates the solver module name/time interval, and builds start-mode argv. It is a preflight helper, not a full OpenFOAM dictionary parser.
- `OpenFoamPanel::runCase` checks case presence and required `0/U`, `0/p`, `system/fvSchemes`, `system/fvSolution`, `constant/polyMesh/boundary`, then converts the Windows case path using the already selected WSL distribution.
- Solution → Run Simulation prompts for either `controlDict` time selection or resume from latest time (`foamRun -latestTime`). No case dictionary is rewritten for either option.
- `WslProcessRunner::runFoamCase` starts Foundation 14 `foamRun` through the existing `wsl.exe` adapter and safe argv. Captured stdout/stderr are streamed to the UI and appended to `<case>/.cfdworkbench/foamRun.log`; standard `Time =` lines update the current simulation time and an end-time progress estimate where valid.
- The solver wrapper records the exact child PID in `<case>/.cfdworkbench/foamRun.pid`, waits/reaps the child, propagates its exit code and removes the marker. The WSL stop helper validates a numeric marker and checks the recorded PID command line begins with `foamRun` or its executable path before sending SIGTERM. After 8 seconds the runner attempts SIGKILL if the wrapper remains active. This targets one `foamRun` process; it is not MPI process-tree orchestration.
- The MainWindow exposes Run/Stop actions and prevents closing while a solver is still active unless the stop request completes; the application remains open after the 12-second close guard if the process has not exited.
- Verification scripts: `scripts/verify-phase7.ps1`, `scripts/validate-phase7-solver.sh`; the portable PID-control smoke test is `scripts/test-solver-process-control.sh`.
- Technical reference: `docs/OPENFOAM_SOLVER_EXECUTION.md`; report/evidence/handoff: `docs/PHASE_07_REPORT.md`, `docs/PHASE_07_VERIFICATION.md`, `docs/handoffs/PHASE_07_HANDOFF.md`.

**Phase 7 verification boundary:** GCC 14.2 Debug, GCC 14.2 Release, GCC ASan+UBSan Debug and Clang 17 Debug each passed 14/14 CTest tests. Direct contracts report core 104/104, mesh 32/32, physics 51/51 and solver execution 35/35. The Linux process-control smoke test sends SIGTERM to a fake child, tests the SIGKILL escalation path against a deliberately stopped fake child, checks child exit status and PID marker cleanup. This is a wrapper/process-control test, not an OpenFOAM solver test. The Qt GUI was disabled in portable builds; native Windows MSVC/Qt compilation/startup, actual WSL2 command launch/stop, Foundation 14 `foamDictionary`/`foamRun`, real case completion, restart from latest time and CFD benchmark remain pending. No physical CFD benchmark is claimed.

## Portable build / test

```bash
cmake --preset linux-core-validation
cmake --build --preset linux-core-validation --parallel
ctest --preset linux-core-validation --output-on-failure

cmake --preset linux-core-release
cmake --build --preset linux-core-release --parallel
ctest --preset linux-core-release --output-on-failure
```

The Linux presets deliberately set `CFDWORKBENCH_BUILD_GUI=OFF`. The Phase 7 matrix was rebuilt from this source: GCC Debug, GCC Release, GCC ASan+UBSan Debug and Clang Debug, each 14/14 CTest. Direct executables report core 104, mesh 32, physics 51 and solver execution 35 checks. Re-run the matrix after edits; do not assume build folders are current.

## Windows / WSL verification

Use the Phase 7 wrapper from PowerShell at `C:\CFDWorkbench`:

```powershell
.\scripts\verify-phase7.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -Launch
```

This delegates through Phase 6 → Phase 0 verification. The user deferred launching the GUI until later phases; therefore no target-machine UI interaction has been reported. Before a real solver run, finish the carried-over Windows/WSL Phase 5 and Phase 6 acceptance tasks, create/import a complete case and use the validator without `-RunSolver`:

```powershell
.\scripts\verify-phase7.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -ValidateCase `
  -CaseDirectory "C:\path\to\OpenFOAMCase"
```

When intentionally ready to execute the validation case to its configured stop condition, use `-RunSolver` (the script asks for `RUN`). The normal GUI flow is Solution → Run Simulation, then choose controlDict or latest-time start. `Stop Simulation` sends SIGTERM and escalates after 8 seconds. Review `<case>/.cfdworkbench/foamRun.log`. The app's solver output/time UI and WSL process-stop mechanism have not yet been tested on the user's host. Keep Foundation14 `foamDictionary`, `foamRun`, and any CFD benchmark claims separate from the portable CTest results.

## Phase 5 known limitations

- Gmsh input is ASCII MSH 2.2 or 4.x; high-order families are reduced to corner nodes for display and multiple physical memberships retain only the first tag.
- OpenFOAM input is standard ASCII uncompressed polyMesh; binary and `.gz` files are not accepted by the local reader.
- Local geometry quality screening does not calculate cell volume, non-orthogonality, skewness, aspect ratio, concavity or topology closure. Foundation14 `checkMesh` remains mandatory.
- Mesh viewport rendering and CAD geometry rendering are separate layers. The CAD view currently shades OCCT tessellation and supports wireframe, orbit, pan, zoom, fit-to-view and face picking; it uses QPainter projection, not VTK or the planned custom OpenGL VBO/shader renderer. CFD solution-field rendering is still Phase 9.
- The Gmsh converter requires an existing OpenFOAM case `system/` folder and a detected Foundation14 WSL environment. It does not update `0/` fields or automatically reconcile patch dictionaries.
- Historical Milestone 0 limitation: geometry source and mesh references were session-scoped. Milestone 1 supersedes this: CAD/Gmsh source and mesh/polyMesh asset references are now persisted in optional `.cfdw` v1 keys and restored on reopen. Native OCCT BREP topology itself is re-imported from the saved source asset rather than serialized; verify this on Windows with OCCT enabled.

## Milestone 2 — CAD geometry and topology workflow

- Preserve the OpenCASCADE service at `src/geometry/cad_geometry.*`. Supported formats remain STEP/STP, IGES/IGS, BREP and STL; CAD import does not invoke or require Gmsh.
- The native model has `CadBodyInfo`, `CadFaceInfo`, `CadEdgeInfo`, body-linked triangles and edge display polylines. Solids/shells are actual bodies; residual standalone faces are grouped by connected adjacency through shared topological edges.
- `BRepCheck_Analyzer` rejects invalid imported topology before `BRepMesh_IncrementalMesh` display tessellation.
- Analytic edge curves are sampled; if unavailable, `BRep_Tool::Polygon3D` is used as a faceted edge fallback. Edge IDs are retained separately from optional display polylines.
- Simulation Tree exposes Bodies/Faces/Edges. Tree selection highlights the correct geometry; viewport click selects faces and Shift+click selects edges. Body highlighting uses triangle body IDs.
- The QPainter viewport supports shaded/wireframe/shaded-with-edges, orbit/pan/zoom/fit. Fit View uses union bounds from CAD and mesh. A selected edge remains visible in Shaded mode.
- Project CAD reference/persistence from M1 remains: source asset copied under project geometry folder and re-imported when reopening. Native BREP is reconstructed from source; it is not serialized as an opaque pointer.
- Numeric topology IDs are import-enumeration IDs, not guaranteed stable identities after model edits/re-export/kernel changes. Named selections, persistent shape signatures, geometry healing and face-to-mesh patch mapping are not yet implemented.
- Added fixtures: unit-box STEP, IGES, BREP, STL and a two-solid BREP compound. Independent Python OCP validation reports valid topology and display tessellation for all 5/5 fixtures. IGES has six disconnected surface components and the multi-solid BREP retains two solids/bodies.
- `docs/MILESTONE_02_CAD_GEOMETRY_REPORT.md`, `docs/MILESTONE_02_VERIFICATION.md` and `docs/CAD_GEOMETRY_PREVIEW.md` contain implementation, verification and native acceptance details.

## Milestone 2 verification boundary

Portable build/test configurations: GCC 14.2 Debug, GCC 14.2 Release, GCC ASan+UBSan Debug and Clang 17 Debug, each with 23/23 CTest tests. CAD source architecture contracts: 30/30. OCCT-disabled C++ CAD contract path: 16/16. Python OCP 7.9.3.1 fixture checks: 5/5. These are not equivalent to compiling `CFDWORKBENCH_WITH_OCCT=1`: the OCCT C++ development headers/libraries are not installed in this environment. Qt 6 is also absent, so the native Qt GUI sources and runtime have not been built or visually accepted here.

## Immediate Windows acceptance procedure

Use the existing Visual Studio 2022 / MSVC v143 x64 and Qt 6.12 setup; do not install MinGW or replace WSL/OpenFOAM/Gmsh. Install or point to an OpenCASCADE x64 MSVC-compatible development package that includes `OpenCASCADEConfig.cmake`, headers, libraries and runtime DLLs. Configure and verify:

```powershell
cmake --preset windows-msvc2022 `
  -DOpenCASCADE_DIR="C:/path/to/occt/cmake" `
  -DCFDWORKBENCH_OCCT_BIN_DIR="C:/path/to/occt/bin"
cmake --build --preset windows-debug --parallel 4
ctest --preset windows-debug --output-on-failure
cmake --build --preset windows-release --parallel 4
ctest --preset windows-release --output-on-failure
.\build\windows-msvc2022\Debug\CFDWorkbench.exe
```

CMake must say `OpenCASCADE CAD kernel: enabled`. Import all five fixtures, verify body/face/edge counts and selection, select an edge in Shaded mode, load a mesh alongside CAD and use Fit View, then save/close/reopen a project. Record any MSVC/OCCT compile errors, Qt errors, missing DLLs or GUI defects. Do not mark native CAD acceptance complete until this succeeds.

## Milestone 3 verification caveats and current limits

- The portable environment does not have the Gmsh executable or Python Gmsh module, Qt 6, Windows/MSVC, WSL2 or Foundation 14. The Gmsh process was therefore not executed here; generated command arguments, `.geo` wrapper content, parser behavior, topology screening, output commit/rollback and UI wiring were tested where portable infrastructure allowed.
- No actual 3D duct mesh was generated in this environment. The provided `examples/meshing/rectangular_duct.geo` is a runnable acceptance example, not a claimed generated result.
- Boundary-layer/inflation extrusion is not implemented in the M3 dialog. Current settings cover global size, min/max size, curvature sizing, 3D algorithm and element order. Do not infer inflation support from prism-cell parsing.
- Local screening includes element-family/topology/connectivity, degeneracy, cell volume and patch coverage checks. It does not calculate a full industrial metric suite such as non-orthogonality, skewness, aspect ratio, warpage, Jacobian, or solver-specific face interpolation quality. Foundation 14 `checkMesh` remains mandatory.
- Gmsh parser can retain multiple physical memberships for inspection, but generated solver-ready meshes reject any exterior face assigned to multiple patches; every exterior face must be in exactly one patch and every volume cell must be assigned to a named volume region.
- The automatic CAD script uses OpenCASCADE `ShapeFromFile` for solid models and the STL path reconstructs a closed single-shell surface. Arbitrary open/disconnected/non-manifold STL surface repair is not implemented. For advanced physical-group layout, use a user-authored `.geo` file.
- Native Qt GUI build/runtime, OCCT-enabled C++ runtime, actual Gmsh execution, `gmshToFoam`, Foundation 14 `checkMesh` and a physical duct flow benchmark are still pending.

## Historical M3 handoff target — Milestone 4 (completed as the M4 implementation; target-machine acceptance still pending)

The original M3 handoff planned functional 3D fluid material, cell-zone, initial-condition and per-patch boundary-condition editors. This work is now implemented in the current Milestone 4 section above. The M3 native Windows acceptance gate was not run in the portable environment and remains open; complete it before relying on a real mesh for M5 case generation.

## Next milestone after M7

The next development milestone can focus on solver-field visualization and post-processing integration, subject to the original project plan. First complete the M7 target-machine acceptance listed in `docs/MILESTONE_07_VERIFICATION.md`: native Windows GUI build/startup, real Foundation 14 patch conversion, and live monitoring for a non-zero-flow case. Preserve M0–M7 and the existing solver execution path. Do not add or rewrite solver algorithms as part of monitoring acceptance.

## Checkpoint lineage and rules

- Phase 7 baseline: `586ed96` / `v0.8.0-phase7`.
- Milestone 0 consolidation: `a104e83` / `milestone-0-consolidated-2026-11-22`.
- Milestone 1 workbench shell: `cff81fc` / `milestone-1-workbench-shell-2026-11-22`.
- Milestone 2 CAD geometry: commit `5283777e0fc0128411e0128df5b494f8d6d47e14`, tag `milestone-2-cad-geometry-2026-11-22`.
- Milestone 3 3D meshing: implementation commit `542ac708c23c988aa3e22b89d27441814b428500`; final checkpoint tag is `milestone-3-3d-meshing-2026-11-22`.
- Milestone 4 3D engineering model setup: final checkpoint tag is `milestone-4-engineering-model-setup-2026-11-22` (see Git history).
- Milestone 5 3D Foundation 14 case generation: branch `milestone-5-3d-openfoam-case-generation`, tag `milestone-5-3d-openfoam-case-generation-2026-11-22`.

Preserve original Phase 0–7 tags and all prior milestone tags. Keep application version `0.8.0` unless a deliberate release-version decision is made; milestone labels do not imply a public 1.0.0 release. Do not replace the CAD-aware viewport with the unintegrated VTK renderer. Do not claim Windows/OCCT/Qt acceptance from portable tests. Re-run Debug, Release, sanitizers and Clang after future code modifications.

---

# M5 follow-up — Foundation 14 path containing spaces (22 November 2026)

## Latest root cause from the user's real WSL log

Gmsh 4.12.1 read the original MSH 4.1 mesh and exported ASCII MSH 2.2 successfully. Foundation 14 `gmshToFoam` then aborted in `fileName::stripInvalid()` because its working directory was under the OneDrive path `/mnt/c/Users/MAYANK BAROLIYA/...`. This is a path/current-working-directory failure before mesh import, not evidence of invalid mesh topology or a `checkMesh` quality failure.

## Latest source changes

- M5 conversion helper now copies the required generated-case `system` files and `constant/geometry` data to a unique WSL Linux filesystem directory under `/tmp/cfdw-m5-convert.XXXXXX`.
- Gmsh MSH2 export, Foundation 14 `gmshToFoam`, `foamDictionary`, and `checkMesh` all execute with that staged case as the current working directory.
- After successful conversion and checkMesh, the validated polyMesh and converted MSH2 are committed back to the original case. The original MSH 4.1 is never overwritten. Existing polyMesh is backed up and restored if the deploy transaction fails.
- New generated M5 cases also contain `system/cfdw-check-mesh.sh`, which stages an already-converted case under `/tmp` before subsequent standalone checkMesh runs.
- The GUI uses this helper only for generated M5 cases. Non-M5/legacy cases retain the direct checkMesh execution path.
- Regression tests use a temporary case directory containing spaces and verify working directories, patch mapping, original source preservation, warning visibility, rollback and standalone checkMesh staging.

## Latest verification

On GCC 14.2 / Ninja with the GUI disabled:

- Debug CTest: **31/31 passed**.
- Release CTest: **31/31 passed**.
- M5 conversion mock: passed.
- M5 Check Mesh structure test: 22/22 passed.
- M5 3D case-generation structure test: passed.
- `git diff --check`: passed.

Native Windows/MSVC/Qt and the user's actual WSL OpenFOAM Foundation 14 installation are not available in this validation environment. The real path-with-spaces Foundation 14 conversion is therefore not yet confirmed.

## Required target-machine acceptance

1. Extract the latest source ZIP into a separate clean test folder; preserve the user's current project and recovery backup.
2. Configure/build with the Windows MSVC preset and installed OCCT 7.9.3 path; run Windows Debug CTest.
3. Launch the new GUI build and regenerate the M5 OpenFOAM case, ensuring both updated helper scripts are written into the case.
4. Run GUI Check Mesh on that generated case. Confirm logs show `/tmp/cfdw-m5-convert...`, successful `gmshToFoam`, and the real Foundation 14 checkMesh report.
5. Verify original MSH 4.1 unchanged; inspect all warnings, including any small-determinant result. Do not suppress warnings or mark M5 accepted based only on exit code.

Archived M5-era next-step instruction (superseded by the cumulative M6–M8 work recorded below). Full implementation report: `docs/MILESTONE_05_WSL_CASE_PATH_SPACES_FIX.md`.


## Current checkpoint — Milestone 8 (2026-11-23)

M8 adds a separate embedded `Results` tab using `vtkOpenFOAMReader`; the existing `Geometry / Mesh` CAD-aware viewport remains intact. The Results implementation includes actual OpenFOAM case/time/field discovery, `p`/`p_rgh`/`|U|`/`Ux`/`Uy`/`Uz`, scalar surface/contour/wireframe display, legend and auto/manual ranges, vector glyphs, streamlines, patch selection and boundary-only mode, camera presets, fit, cell picking, and refresh/live refresh. It reads snapshots asynchronously and rejects stale UI requests. A VTK-disabled stub preserves Widgets-only builds, while `CFDWORKBENCH_REQUIRE_VTK=ON` enforces the native M8 dependency for acceptance.

The case inspector identifies the standard OpenFOAM 2D convention through a real `type empty;` patch in `constant/polyMesh/boundary` after stripping comments. The Results viewport switches detected 2D cases to a top (+Z) view; ordinary 3D cases open isometrically. This implements 2D *result visualization*, not the full upstream CAD face-selection, named boundary, 2D meshing and BC-editor workflow; that remains in the improvement backlog. The Simulation Tree now uses custom painted engineering icons instead of generic file/folder icons. See `docs/MILESTONE_08_VISUALIZATION_REPORT.md` and `docs/OPENFOAM_EMBEDDED_VISUALIZATION.md`.

Portable GCC 14.2 Debug and Release builds pass **33/33 CTest tests** after M8; Release compiled 41/41 build steps. These tests include the M8 source/UI contract, 2D/3D case-inspection contracts and M0–M7 regression suite. The portable environment lacked Qt 6, VTK, OpenCASCADE C++ SDK, Windows/MSVC and WSL/OpenFOAM; therefore native GUI/VTK compilation, deployed startup, real Foundation 14 result rendering and physical CFD validation are still pending. Do not mark M8 fully accepted until the Windows script `scripts/verify-milestone8.ps1` passes and real 2D and 3D OpenFOAM cases have been loaded and checked. Continue with M9 quantitative post-processing after that acceptance. Full next-chat transfer: `docs/handoffs/MILESTONE_08_HANDOFF_NEW_CHAT.md`.


---

# Current checkpoint — Milestone 9 (2026-11-23)

M9 quantitative post-processing is implemented as an additive workspace on the M8/M7 source tree. The existing CAD Geometry/Mesh viewport, M8 VTK Results viewport, M7 solver-monitoring docks, M5 conversion flow and M6 solver execution paths remain present. The M9 UI is a separate Post-processing dock. The data core is Qt-independent and consumes actual OpenFOAM `postProcessing/` outputs and the case-local `.cfdworkbench/foamRun.log`.

Implemented M9 scope: point probes; line samples/profiles; scalar/vector field components; surface and volume function-object outputs; force/moment and force-coefficient histories; boundary flow; paired inlet/outlet flow balance; pressure drop from exact matching samples; residual and continuity histories; min/max/mean/RMS and trapezoidal integration using the selected X coordinate; time/sample/cumulative inner linear-solver iteration axis; exact-time comparison without interpolation; transient time selection/playback through the M8 Results viewport; selected/all CSV export; plot image export; and HTML engineering reports. `Other histories` is available in the data-type filter.

M9 setup writes only `system/cfdworkbenchPostProcessingDict` and `system/cfdw-postprocess.sh`. It does not rewrite `system/controlDict`, existing function-object configuration, solver dictionaries or numerical solver code. The runner stages a copy under Linux-native `/tmp` for Foundation 14 path compatibility and copies back only M9-named `cfdw*` output folders. Existing `postProcessing` results are not deleted.

2D and 3D: M9 reads and analyzes actual post-processing output from either 2D or 3D OpenFOAM cases. A planar 2D case still has its mesh's represented extrusion depth; integrated area/volume/flow quantities reflect the actual mesh geometry and are not silently normalized. The M5 incompressible setup writes kinematic pressure `p`; report units follow the field's OpenFOAM dimensions and are not automatically relabelled as Pa. Residual histories expose cumulative inner linear-solver iterations, not SIMPLE outer iterations, because M6 log data does not provide an outer-iteration identifier.

Verification in this portable Linux environment: GCC 14.2 Debug full suite **35/35 passed**; GCC 14.2 Release full suite coverage **35/35 passed** in two batches (22/22 plus 13/13), with two boundary tests also rerun individually. Native Windows/MSVC/Qt/VTK build, GUI startup and UI interaction were not executed because the SDKs are absent. The environment also has no WSL2 or OpenFOAM Foundation 14 executable; generated dictionaries were not run by a live `foamPostProcess`. No physical CFD benchmark was run. Treat M9 as portable-validated implementation, not target-machine acceptance.

**Next milestone: M10 — End-to-end integration and engineering validation.** Before or during M10, first run `scripts/verify-milestone9.ps1` on the Windows machine with the known Qt/VTK/OCCT installations, then execute the supplied Foundation 14 2D Poiseuille and an actual 3D case through the M9 setup/run/read/export cycle. If any native build/runtime error appears, repair it in this M9 checkpoint without changing M0–M8 behavior. Detailed exact steps, case checklist and complete original roadmap are in `docs/handoffs/MILESTONE_09_HANDOFF_NEW_CHAT.md`.


---

## Current checkpoint — Milestone 10 (2026-11-23)

M10 adds end-to-end acceptance infrastructure over the M0–M9 source tree. The prior app architecture and services have not been replaced. New assets include a 2D Re=100 lid-driven cavity case, a true 3D square duct case, reference datasets/comparators, an optional DFG Re=20 cylinder case, Foundation 14 staging/run/copy-back/audit scripts, and native Windows/portable verification scripts. The existing M9 Poiseuille case is retained and used as-is with a separate sampling dictionary.

Mandatory cases: 2D Poiseuille, 2D cavity, and 3D square duct. Optional case: DFG 2D-1 Re=20 cylinder. Comparators use analytical Poiseuille flow, Ghia Re=100 cavity centreline data, the exact rectangular-duct Fourier series, and published FeatFlow DFG values. Screening tolerances are recorded in `benchmarks/M10/reference/benchmark_manifest.json` and the detailed report. These thresholds do not replace checkMesh review, convergence and mesh-refinement studies.

Portable verification: GCC 14.2 Debug and Release builds completed 44/44 steps each. For each configuration, 36/36 CTest tests passed in the first bounded batch and the staged runner mock integration passed 1/1 in a separate batch. M10 benchmark harness passed 12/12. The mock uses synthetic reference-derived sample profiles; it validates staging/command/CSV/comparator/audit plumbing only and is **not** a live CFD result. Synthetic log parser and directory-scan performance figures are microbenchmarks, not solver or rendering performance.

Not executed here: native MSVC/Qt/VTK/OCCT GUI build/startup, real WSL OpenFOAM Foundation 14 solver runs, real Gmsh/`gmshToFoam` cylinder import, actual M8 rendering of live fields, M9 data export from live fields, or physical/numerical benchmark acceptance. This environment lacked those target dependencies. Therefore M10 is portable-validated and acceptance-ready, not yet target-machine CFD-validated.

First action in the next chat: extract `CFDWorkbench_M10_Integration_Validation_Source.zip` to a new folder such as `C:\CFDWorkbench_M10_Integration_Validation`; do not overwrite existing M5/M7/M8/M9 folders. Run `scripts/verify-milestone10.ps1` from VS2022 x64 Developer PowerShell with Qt 6.12, Qt6-enabled VTK and OCCT paths. Then run `scripts/run-milestone10-foundation14.sh --only all` in Ubuntu-24.04 after sourcing `/opt/openfoam14/etc/bashrc`. Optionally run `scripts/run-milestone10-dfg-cylinder.sh` after confirming WSL Gmsh. Review all logs and reports and complete the GUI checklist in `docs/MILESTONE_10_INTEGRATION_AND_VALIDATION.md`.

Known backlog remains: complete interactive CAD face named selections/BC editor; general 2D CAD-to-solver workflow; general GUI moving-wall boundary editing; usability and engineering workflow refinements. The supplied cavity case already configures a moving lid, but this does not constitute a complete general GUI editor. Keep the earlier M5 72-cell determinant warning visible and unsuppressed; the earlier M6 zero-flow run is not numerical validation.

**Next work after M10 acceptance:** create a separate final-improvement roadmap covering remaining GUI, mesh, boundary, numerical validation, packaging and release-hardening gaps. Do not rewrite the working numerical solver or replace previous milestone services without regression evidence.
