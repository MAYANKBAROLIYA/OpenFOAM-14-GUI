# CFD Workbench development roadmap

This roadmap is the intended scope. Each phase must produce a bounded working checkpoint before the next phase begins. Do not claim a later phase is complete because a placeholder UI control exists.

## Current product milestones (supersede old sequential phase numbering for new development)

| Milestone | Objective | Current state / acceptance boundary |
|---|---|---|
| 0 | Source consolidation and architecture recovery | Portable baseline consolidated; native Windows GUI acceptance remains an explicit target-machine gate. |
| 1 | Professional workbench shell and project workflow | Simulation Tree/Properties interactions and project-relative asset persistence implemented; native Qt runtime acceptance pending. |
| 2 | CAD and geometry system | STEP/IGES/BREP/STL source, topology model, body/face/edge selection and persistence-by-source-reimport implemented. Portable tests and independent OCP fixture validation pass; native C++ OCCT + Qt acceptance pending. |
| 3 | Complete 3D meshing | **Portable implementation delivered.** CAD/STL-to-Gmsh script/argv service, 3D MSH 4.1 handling, reconstructed volume faces, named fluid/boundary physical-group validation, local sizing/algorithm/order controls, transactional output and mesh statistics are implemented. Native Gmsh/Windows and Foundation 14 `gmshToFoam`/`checkMesh` acceptance remain pending. 3D inflation controls are not yet implemented. |
| 4 | Engineering model setup | **Portable implementation delivered.** Mesh-bound Newtonian material, single-fluid volume-region assignments, laminar/RAS selection, per-patch inlet/outlet/wall/symmetry/open conditions, initial/reference values, strict mesh signature/patch validation and `.cfdw` persistence. GCC Debug/Release full suites pass; native Windows Qt/GUI acceptance remains pending. See M4 report/verification/guide. |
| 5 | General 3D Foundation 14 case generation | **Portable implementation delivered.** Consumes the exact M4 mesh-bound model; emits 3D `incompressibleFluid` case dictionaries/fields for laminar, kEpsilon and kOmegaSST, plus a staged MSH 2.2 conversion helper with patch/cell-zone mapping and rollback. GCC Debug/Release CTest: 30/30 each; M5 contract: 52/52. Native Windows/WSL/OpenFOAM acceptance remains pending. |
| 6 | Solver execution and reliability | **Next:** complete M3/M4/M5 native acceptance, then run/stop/restart and validate a real 3D Foundation 14 case through GUI/WSL. |
| 7 | Monitoring | Actual residuals, continuity, flux balance and available forces. |
| 8 | Embedded 3D results visualization | Qt-compatible VTK rendering of real OpenFOAM fields. |
| 9 | Transient post-processing | Time selection, playback and export. |
| 10 | Integration and release | End-to-end 3D duct workflow, project persistence, packaging and clean-machine validation. |

The historical Phase 0–11 table below records the original development sequence. It remains useful context, but the Milestone roadmap above is the active plan for new work.

## Milestone 5 implementation and verification boundary

Milestone 5 adds a separate Qt-independent 3D Foundation 14 case generator and Qt dialog/MainWindow route. It consumes the exact M4 mesh signature and physical-group model, emits `controlDict`, `fvSchemes`, `fvSolution`, `physicalProperties` (`viscosityModel constant`, `nu`), `momentumTransport`, initial fields and Workbench patch/zone manifests, and preserves the existing 2D case generator. It supports one incompressible Newtonian fluid with laminar, kEpsilon or kOmegaSST setup, steady SIMPLE or transient Euler/PIMPLE controls. A transactional WSL helper stages a separate ASCII MSH 2.2 export, runs `gmshToFoam`, maps wall/symmetry patch types, checks cell zones and runs `checkMesh`, restoring the previous `polyMesh` on failure.

Portable validation: GCC 14.2 Debug 30/30 CTest, GCC 14.2 Release 30/30 CTest, and 52/52 dedicated M5 generator contracts in each GCC configuration. The conversion helper's success and rollback control flow is tested with mocked tools. No native Windows Qt/MSVC GUI, actual Gmsh export, Foundation 14 conversion, `foamDictionary`, `checkMesh`, or CFD execution was performed in the delivery environment. The M3 and M4 native target-machine acceptance gates remain open. See the M5 implementation report, verification record, usage guide and handoff.

## Milestone 4 implementation and verification boundary

Milestone 4 adds the Qt-independent `src/physics/engineering_model_setup.*` model service, `src/ui/engineering_model_setup_dialog.*`, MainWindow routing for 3D Gmsh meshes and optional `.cfdw` persistence. It discovers physical volume regions and exact surface patches, requires full unambiguous single-patch coverage, stores one Newtonian fluid (`rho`, dynamic `mu`, derived `nu`), laminar/k-epsilon/k-omega SST selection, per-zone Fluid assignment, per-patch velocity-inlet/pressure-outlet/no-slip/symmetry/open conditions, initial and pressure-reference values, and RAS intensity/length-scale inputs. Mesh signatures prevent stale patch/zone data being silently reused. The existing case-based Phase6 physics editor remains the 2D workflow. M4 stores engineering intent only; Foundation14 3D case/dictionary generation is M5.

GCC 14.2 Debug and Release full CTest each pass 27/27; selected GCC ASan+UBSan contracts pass 10/10; selected Clang17 contracts pass 11/11; the new M4 executable reports 38 checks/0 failures. Native Qt/MSVC GUI compilation/runtime is not claimed because the portable host lacks Qt6/Windows. The prior M3 Gmsh, `gmshToFoam` and Foundation14 `checkMesh` target-machine acceptance also remains pending. Read `docs/MILESTONE_04_ENGINEERING_MODEL_REPORT.md`, `docs/MILESTONE_04_VERIFICATION.md` and `docs/MILESTONE_04_ENGINEERING_MODEL_GUIDE.md`.

## Milestone 3 implementation and verification boundary

The M3 meshing service is a Qt-independent C++17 core service. It produces Gmsh argument vectors (not shell strings), prepares reproducible `.geo` wrappers for closed CAD solids and supported closed STL shells, requests ASCII MSH 4.1 output, and accepts output only after parsing and checking the mesh. The GUI exposes minimum/maximum characteristic size, global size factor, curvature sizing, 3D Delaunay/Frontal/HXT algorithm, linear/quadratic element order, optimization and optional axis-aligned inlet/outlet identification. Generated output is written to a temporary file and committed only after validation; existing output remains if generation or validation fails.

The mesh reader now retains multiple physical tags from MSH 4.1 entities, reconstructs 3D faces from tetrahedral/hexahedral/prismatic/pyramidal corner topology, associates explicit physical surface elements with those reconstructed faces, and supports quadratic surface faces by matching corner nodes rather than midside nodes. Statistics include element families, preliminary corner-node cell volumes, degenerate faces/cells, non-manifold incidence, unassigned volume cells, unassigned exterior faces and boundary faces with overlapping physical-group assignments. The parser preserves overlapping memberships for display, but generated solver-ready meshes reject them because OpenFOAM requires a single patch assignment per exterior face.

Local checks are screening only. They do not calculate full skewness, non-orthogonality, aspect ratio, warpage, concavity or signed high-order Jacobians. The Foundation 14 `checkMesh` action remains mandatory after `gmshToFoam` conversion. Automatic end classification is only for simple axis-aligned ducts; complex geometries need an explicit `.geo` script. 3D inflation/boundary-layer controls are not yet part of the Workbench dialog. The STL route is for a closed, consistently oriented shell and may need manual repair. See `docs/MILESTONE_03_MESHING_GUIDE.md`.

The final portable matrix for this checkpoint is expected to be reported in `docs/MILESTONE_03_VERIFICATION.md`. It does not certify native Windows Qt/MSVC runtime, C++ OCCT, actual Gmsh execution, Foundation 14 conversion/checkMesh or a CFD benchmark; those remain target-machine acceptance requirements.

| Phase | Scope | Acceptance target |
|---|---|---|
| 0 — Development foundation | CMake, Qt Widgets target, MSVC 2022 x64, Git, Debug/Release, dependency structure and automated build checks | Windows application compiles and launches |
| 1 — Main application interface | Menus, toolbar, simulation tree, viewport placeholder, properties panel, output/monitoring docks, preferences and saved layout | Panels resize, dock, float, hide and restore |
| 2 — Project management | Create/open/save, project structure/configuration, recent projects, autosave/recovery and missing-file handling | Project closes and reopens without losing saved configuration |
| 3 — OpenFOAM integration | **Implemented in v0.4.0-phase3; Windows acceptance pending.** WSL2/Ubuntu/OpenFOAM 14 detection; execute via `wsl.exe`; Windows↔WSL paths; stdout/stderr; process status and failures | On Windows, verify the GUI runs `foamRun -help` in Ubuntu and displays its output |
| 4 — OpenFOAM case generator | **Implemented in v0.5.0-phase4; Windows/OpenFOAM runtime acceptance pending.** Generate Foundation 14 laminar incompressible 2D channel cases, settings dialog, blockMeshDict and `0/` / `constant/` / `system/` dictionaries; structural validation and WSL validation scripts | On Windows, generate through GUI and run `foamDictionary`, `blockMesh` and `checkMesh` in Ubuntu WSL2 |
| 5 — Geometry and mesh integration | **Implemented in v0.6.0-phase5; Windows GUI and WSL runtime acceptance pending.** Gmsh 2.2/4.x ASCII import and Gmsh generation invocation; OpenFOAM ASCII polyMesh import; `gmshToFoam`/`checkMesh` WSL commands; dynamic patch tree/properties; QPainter wireframe viewport; local topology/edge/degeneracy screening | On Windows, import real 2D/3D meshes, select/highlight patches, convert Gmsh via Foundation 14 and inspect `checkMesh` output |
| 5.1 — Independent CAD geometry foundation (carried-over) | OpenCASCADE STEP/IGES/BREP/STL import, retained BREP topology, independent viewport tessellation, shaded/wireframe interaction, CAD face selection and explicit CAD/meshing boundary | On Windows/MSVC, build with OCCT, import STEP and IGES without Gmsh installed/selected, inspect/select faces, then invoke Gmsh only from Generate Mesh and inspect the generated MSH |
| 6 — Engineering physics configuration | **Implemented in v0.7.0-phase6; Windows/Qt and Foundation 14 parser acceptance pending.** Density/dynamic viscosity to kinematic viscosity; incompressible Newtonian; laminar, RAS k-epsilon and k-omega SST; patch-driven inlet/outlet/wall/symmetry/empty/open roles; initial fields, pressure reference, turbulence initialization and wall functions | On Windows, configure real mesh patch list through the GUI, then parse laminar/kEpsilon/kOmegaSST dictionaries with Foundation 14 `foamDictionary` and run `checkMesh` |
| 7 — Solver execution and control | **Implemented in v0.8.0-phase7; Windows/Qt and Foundation 14 runtime acceptance pending.** Safe-argv `foamRun` launch; case preflight; controlDict/latest-time start modes; stdout/stderr streaming and persistent log; process state, exit/error reporting, `Time =` progress; supervised child-PID SIGTERM with timed SIGKILL escalation; close guard | On Windows/WSL, run a real configured Foundation 14 case, observe live log/time, stop cleanly, then resume from latest time and inspect resulting time directories |
| 8 — Live solver monitoring | Residuals, continuity, mass imbalance, Cd/Cl, forces/moments, iterations, convergence and live refresh | Residual and force histories update while a case is active |
| 9 — Embedded live visualization | VTK/Qt viewport; pressure/velocity contours, mesh, vectors, streamlines, legends, camera, field selection and refreshing | Latest written pressure/velocity fields shown without standalone ParaView |
| 10 — Animation and post-processing | Discover time directories; play/pause/step/slider/speed; transient animation and video export; replay; optional ParaView launch | Completed transient simulation can be replayed as animation |
| 11 — Integration, validation and packaging | Complete workflow, configuration/error handling, performance, install/package, docs and clean-machine testing | Clean launch can carry a project through mesh, setup, run, monitor and results |

## Phase 7 verification boundary

Phase 7 portable validation covers controlDict preflight, start-mode argv construction, OpenFOAM `Time =` parsing, safe WSL argv construction, PID marker/stop-command contracts, and a Linux child-process smoke test for SIGTERM, SIGKILL escalation, child reaping and marker cleanup. GCC 14.2 Debug, Release, ASan+UBSan Debug and Clang 17 Debug each passed 14/14 CTest tests. The Qt GUI target is disabled in these Linux builds. No WSL2/Windows MSVC/Qt or Foundation 14 runtime is available here; therefore a real `foamRun`, case completion, stop/restart through `wsl.exe`, residual convergence, physical benchmark and GUI integration are pending. See `docs/PHASE_07_REPORT.md` and `docs/PHASE_07_VERIFICATION.md`.

## Phase 6 verification boundary

Phase 6 portable tests verify the Qt-independent physics service, dictionary text generation, validation and backup behaviour. GCC 14.2 Debug/Release, GCC ASan+UBSan Debug and Clang 17 Debug each passed 11/11 CTest tests; direct physics configuration contract reported 51/51 checks. This environment did not have Qt6/MSVC, WSL2 or Foundation 14, so native GUI, `foamDictionary`, `checkMesh`, `foamRun` and CFD benchmark validation remain pending. Density is recorded alongside `nu = mu/rho`; the single-phase incompressible `p` field remains kinematic pressure. See `docs/PHASE_06_REPORT.md` and `docs/PHASE_06_VERIFICATION.md`.

## Phase 5 verification boundary

Phase 5 portable C++ tests cover parser fixtures and local geometry screening; they do not substitute for Windows Qt GUI acceptance or Foundation 14 `gmshToFoam`/`checkMesh` execution on a real mesh. The local quality checks do not calculate cell volumes, non-orthogonality, skewness or other solver-grade mesh metrics. See `docs/PHASE_05_REPORT.md`.

## Phase 4 benchmark boundary

The Poiseuille reference case has an analytical solution (`Ubulk=0.1 m/s`, `Umax=0.15 m/s`, `Re_Dh=400`) and a 201-point analytical CSV. This verifies the analytical formula and CSV comparator only; it is not CFD output and does not constitute a solver benchmark. A benchmark requires a completed OpenFOAM run, convergence/log evidence and a profile exported from the computed field, then comparison with the analytical curve.

## Architectural constraints

- OpenFOAM Foundation 14 in WSL2 Ubuntu 24.04 is the initial calculation backend. The GUI must not implement its own numerical solver.
- Keep the application-facing backend API independent of OpenFOAM-specific details so a native C++ solver can be added later.
- The Qt Widgets GUI must remain a native Windows desktop application using MSVC 2022 x64, not MinGW or a web/TUI substitute.
- Use OpenCASCADE as the independent CAD kernel; CAD import/display must not depend on a mesher or MSH files. Meshing backends are adapters invoked only by an explicit Generate Mesh command (Gmsh first; blockMesh/snappyHexMesh are separate future adapters). Use VTK embedded in Qt for the later CFD field viewport. Existing ParaView remains optional.
- Preserve the user's existing FEM Workbench; CFD Workbench is a separate project at `C:\CFDWorkbench`.

## Benchmark / validation cases

| Case | Validation goals |
|---|---|
| Lid-driven cavity | Incompressible setup, solver execution, residual monitoring and velocity fields |
| Flow over a cylinder | Geometry/mesh, inlet/outlet/wall BCs, transient execution, Cd/Cl, field refresh, animation and comparison to published benchmarks / Fluent |
| Channel flow | Inlet/outlet configuration, field correctness and mass conservation |

A benchmark is validated only after recording mesh, boundary conditions, numerical schemes, convergence criteria, measured outputs and a defensible reference comparison. Solver execution alone is not benchmark validation.

## Phase 5.1 verification boundary

The source checkpoint includes a Qt-independent OpenCASCADE CAD import service for STEP/IGES/BREP/STL, BREP retention, display triangulation/edge polylines, independent CAD viewport state, interactive orbit/pan/zoom/fit and triangle face picking. The Windows project must be configured with an OCCT C++ development package built for a compatible MSVC v143 x64 toolchain. The portable Linux C++ build in this environment does not contain OCCT headers/libraries or Qt, so it validates the OCCT-disabled branch and all non-GUI contracts; it does not compile the OCCT-enabled branch or launch the Windows GUI. Python OCP (OCCT 7.9) successfully read and tessellated the included STEP and IGES unit-box fixtures. Native Windows OCCT-enabled build and GUI acceptance remain required before considering this carried-over feature fully runtime-validated. See `docs/PHASE_05_1_CAD_GEOMETRY_REPORT.md` and `docs/CAD_GEOMETRY_PREVIEW.md`.
