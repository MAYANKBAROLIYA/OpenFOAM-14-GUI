# CFD Workbench — Milestone 0 Consolidation Report

**Date:** 22 November 2026
**Integration branch:** `milestone-0-consolidation`
**Uploaded Git baseline:** `586ed96` (`v0.8.0-phase7`)
**Application version:** `0.8.0` (retained; no version bump claimed)

## 1. Objective and product direction

Milestone 0 recovers and consolidates the uploaded CFD Workbench source. It does not start a replacement application and does not claim a complete CFD product. The product objective remains a native Windows engineering workbench that manages CAD, 3D meshing, physics and boundary setup, Foundation 14 case generation, solver execution, monitoring, embedded visualization and post-processing. OpenFOAM remains the initial numerical backend; the backend-neutral process boundary is retained for a future native solver.

The additional product-reference text supplied by the user was treated as a requirements cross-check. Its end-to-end workflow, seven engineering systems and three validation targets (3D duct, 3D cylinder, complex engineering geometry) are recorded as roadmap requirements, not as evidence that those capabilities already work.

## 2. Source lineage and authority

| Source | Observed role | Consolidation decision |
|---|---|---|
| Uploaded `CFDWorkbench (2).zip` | Primary candidate repository. Its Git history ends at `586ed96`, tagged `v0.8.0-phase7`; 68 tracked/untracked changes/additions existed in the uploaded working tree. | Used as the primary base. Its uncommitted work was retained in the candidate working tree; original extracted copy was not modified. |
| `CFDWorkbench_0.8.0_CAD_INDEPENDENT_FIXED(1).zip` | Independent CAD/OpenCASCADE checkpoint. Its shared files matched the current uploaded tree; the current tree was a superset. | Preserved CAD service and CAD-aware QPainter viewport. No fallback to a Gmsh-generated CAD preview was introduced. |
| Phase 7 archive and handoff | Corrected Windows/WSL baseline and prior release checkpoint. | Historical recovery reference; not used to overwrite newer CAD additions. |
| Phase 8 archive / redo lineage | Monitoring parser, monitoring UI and related tests/docs. | Recovered parser and widgets into the candidate build; connected actual log and postProcessing data paths. Historical branch metadata was not copied into the active app version. |
| Phase 9 archive / redo lineage | Read-only OpenFOAM visualization-case inspector and optional Qt/VTK viewport candidate. | Read-only inspector was integrated into the core and tested. VTK source was retained but deliberately not linked because its `ViewportPlaceholder` API is CAD-blind and conflicts with the active CAD-aware viewport contract. |
| Consolidation handoff pack | Historical phase packages, original project brief, reports and handoffs. | Used for cross-checking requirements and source differences; not treated as a single authoritative source tree. |
| Additional pasted product reference | Confirms complete integrated engineering workflow and benchmark priorities. | Added to roadmap and acceptance requirements; did not override code evidence. |

### Provenance discrepancy

The uploaded source includes a `RELEASE_METADATA.txt` file claiming Phase 9 / application 1.0.0 / tag `v1.0.0-phase9`. That claim does not match the uploaded repository: `CMakeLists.txt` and `README.md` both state 0.8.0, and the available Git history/tags end at `v0.8.0-phase7`. The separate Phase 9 archive has its own branch/release metadata, but those Git commits are not present in the uploaded primary repository. The active metadata has therefore been corrected to identify the actual uploaded baseline and integration branch. Application version remains 0.8.0.

The master handoff also mentions a Windows working directory at `C:\CFDWorkbench\CFDWorkbench` and a successful 1.0.0 Windows build. The complete current contents of that separate Windows directory were not supplied as a distinct source ZIP in this task. Consequently, this candidate cannot be represented as a byte-for-byte recovery of every local Windows edit.

## 3. Defects and integration gaps found

### 3.1 Orphaned monitoring and visualization-inspection code

The uploaded tree contained `solver_monitoring.*`, `solver_monitoring_widgets.*`, `visualization_case.*`, their contract tests and related reports, but the active CMake core/test registration did not include the monitoring and visualization-inspector implementation. Monitoring widgets were not in the active GUI target. As a result, source presence and historical reports overstated the functionality built from this source tree.

**Correction:** added the two Qt-independent services to `cfdworkbench_core`, added their dedicated C++ test executables to CTest, and added the monitoring widget implementation to the Qt desktop target. MainWindow now connects solver log chunks to `SolverLogMonitor`, reads postProcessing outputs asynchronously, and updates residual, force, mass-balance and progress widgets from available source data. Time and process-state signals from `OpenFoamPanel` feed the progress widget.

**Limit:** the widgets and MainWindow changes were not compiled here because Qt 6 is not installed in this execution environment. Therefore this is source-integrated and portable-core-tested, not GUI-compiled or GUI-runtime-accepted.

### 3.2 CAD / VTK viewport API conflict

The CAD checkpoint's `ViewportPlaceholder` exposes CAD operations such as `setCadGeometry`, `setSelectedCadFace`, and `cadFaceSelected`. The separate Phase 9 VTK source exposes a different OpenFOAM-result-oriented viewport and does not implement the same CAD methods. Replacing the active viewport or simply adding the VTK source to the target would break the CAD integration or create an incomplete, incompatible class implementation.

**Correction:** retained the CAD-aware QPainter viewport as the active viewport and retained the VTK source as an unlinked integration candidate. Added and registered the independent visualization-case inspector and tests. The VTK branch is not represented as integrated or validated. A later milestone must implement one unified viewport contract with separately controlled CAD, mesh and results layers, then compile it against the same Qt/VTK toolchain.

### 3.3 Misleading unsupported GUI actions

Several Results, Mesh Settings, Solver Settings and View Results actions previously appeared to be available although the corresponding complete editors/renderers were not implemented in this candidate.

**Correction:** unsupported actions are now disabled and carry a tooltip/status explanation describing the exact missing capability. Existing supported project, geometry, mesh, physics and solver actions remain intact. Tree entries without backing engineering objects are identified as navigation placeholders in Properties rather than shown as configured engineering objects.

### 3.4 Dark theme and empty viewport

The dark stylesheet and viewport background used a navy/blue-grey palette, contrary to the product requirement for a black/charcoal/neutral-grey engineering theme. The empty graphics viewport also displayed a static cube-like placeholder.

**Correction:** changed the explicit Dark theme palette to neutral near-black/charcoal/grey surfaces and changed the empty viewport to a text-only workspace prompt. Imported CAD and mesh render paths are retained. This change is statically checked but the Qt visual result has not been screenshot-tested on Windows.

### 3.5 Small source hygiene defect

`ForceMonitorWidget` initialized its empty state twice in its constructor.

**Correction:** removed the duplicate `setData({})` call.

### 3.6 GUI source regressions exposed during static review

The portable core target does not compile `MainWindow` or `OpenFoamPanel`, so source review found two GUI-only defects that core tests would not detect: the candidate `MainWindow` still called `lightThemeStyleSheet()` after that helper had been removed, and the scroll-area edit had dropped the Detect WSL/OpenFOAM button's clicked connection.

**Correction:** restored the neutral Light theme stylesheet and restored the Detect Environment button connection. New source-structure regression checks cover both paths. These fixes are not a substitute for compiling and launching the Qt application on Windows.

### 3.7 Monitoring parser stream isolation and background-scan lifecycle

The solver UI receives stdout and stderr as separate chunks. Feeding both into one incremental line parser could concatenate interleaved partial lines. In addition, clearing the postProcessing scan-active flag while an older worker was still running could permit overlapping scans.

**Correction:** only stdout is passed to the solver log parser (both streams remain visible in Solver Output), and the single-flight scan flag is retained until the outstanding worker callback completes. Generation checks discard stale-case results.

## 4. Consolidated active architecture

- **Core:** project store, application information, mesh reader, OpenCASCADE adapter, Foundation 14 case/physics/execution/monitoring services and read-only visualization-case inspection.
- **GUI:** existing Qt MainWindow, simulation tree, properties panel, CAD/mesh QPainter viewport, OpenFOAM integration dock, monitoring docks and dialogs.
- **Process/backend boundary:** `BackendCommand` / `IProcessBackend` remains the seam for future solver backends. Foundation 14 / WSL-specific behavior stays in its backend area.
- **CAD / mesh / results:** remain distinct domain concepts. CAD BREP import is independent of Gmsh/MSH. The current viewport displays CAD tessellation and mesh wireframe; result fields are not yet embedded.
- **Visualization:** time-directory and available-field inspection is now a tested core service. Actual VTK field rendering is still pending unified viewport integration.

## 5. Milestone 0 implementation changes

1. Added monitoring parser and visualization-case inspector to the Qt-independent core target.
2. Added dedicated monitoring and visualization-inspector C++ test executables and CTest registrations.
3. Added the monitoring widgets to the desktop Qt target.
4. Connected actual solver stdout/stderr text to residual/continuity parsing; connected process time/state signals to the progress panel.
5. Added bounded asynchronous postProcessing reads with UI-thread result application and generation checks.
6. Corrected the residual-widget object-name assertion in the UI contract.
7. Disabled unsupported GUI actions with explicit capability explanations rather than misleading “planned phase” actions.
8. Restored the neutral charcoal Dark palette and removed the empty viewport cube illustration.
9. Preserved the Phase 7 QAction member qualification, CMake AUTOMOC setting and scrollable OpenFOAM integration dock.
10. Corrected release provenance metadata to match the actual uploaded repository history.

## 6. Remaining functional gaps after Milestone 0

| Area | Current evidence | Remaining acceptance requirement |
|---|---|---|
| Windows Qt GUI | Source changes and static structure tests only | Build with the user's Qt 6.12 / MSVC 2022 x64; launch and interact with docks, actions, themes and monitoring widgets. |
| OCCT CAD | C++ service exists; portable non-OCCT contracts and CAD fixture architecture are present | Compile native OCCT path with compatible MSVC v143 development/runtime package; import STEP/IGES/BREP/STL and visually verify real geometry. |
| 3D meshing | MSH readers support common 3D cell families; Gmsh invocation and conversion hooks exist | Validate generated/imported 3D volume mesh, named patches, inflation controls and Foundation 14 `checkMesh`. |
| Physics | Existing Foundation 14 incompressible setup covers a limited set of fluid/turbulence/patch models | Complete per-patch profiles, cell zones, BC editors and actual 3D acceptance. |
| Case generation | Current case generator's initial target is a 2D channel workflow | Generate correct general 3D incompressible cases without breaking the 2D path. |
| Solver execution | WSL process adapter / foamRun workflow source exists | Run a bounded real Foundation 14 3D case from the Windows GUI; confirm stop/restart and logs. |
| Monitoring | Parser and UI source now integrated; core parser has a dedicated test | Native Qt GUI build/run and validation with real solver logs and compatible `postProcessing` output. Force and mass-flow values must remain unavailable unless valid function-object files exist. |
| VTK results | Separate source candidate retained; inspector integrated | Merge CAD/mesh/results layers into one viewport; compile Qt-compatible VTK and render actual `p` and `U` from a real Foundation 14 case. |
| Persistence | ProjectStore exists; geometry/mesh are still session-scoped | Save/reopen geometry, mesh, physics, solver, monitoring and results references. |
| Animation/reporting | Not integrated | Add time playback, plots and export after the complete core 3D workflow passes. |

## 7. Recommended next engineering order

1. Native Windows Debug and Release build of this integration branch; fix compile/runtime defects before feature additions.
2. OCCT-enabled CAD import and viewport GUI acceptance.
3. Complete 3D volume meshing and `checkMesh` validation.
4. Full 3D physics/BC editors and Foundation 14 case generation.
5. Run the first 3D duct benchmark through the GUI, compare pressure drop and velocity profile with analytical expectations, and record mass conservation.
6. Validate monitoring widgets against the duct run's actual logs/function-object data.
7. Integrate VTK into the unified CAD/mesh/results viewport and render actual fields.
8. Add transient playback and reporting.
9. Proceed to 3D cylinder and more complex engineering geometry benchmarks.

Do not start animation or claim commercial parity before the first complete duct workflow succeeds.
