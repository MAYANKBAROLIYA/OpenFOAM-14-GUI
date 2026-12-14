# CFD Workbench — Milestone 4 Engineering Model Setup Report

**Date:** 22 November 2026
**Application version:** `0.8.0` (retained; milestone labels are not release versions)
**Branch:** `milestone-4-engineering-model-setup`
**Tag:** `milestone-4-engineering-model-setup-2026-11-22`
**Parent checkpoint:** `milestone-3-3d-meshing-2026-11-22` (`3ef541fb0980a89095c4712a94105dbe0d13bd91`)

## 1. Product objective and continuity

CFD Workbench remains a native Windows C++17 / Qt 6 engineering application with an ANSYS Fluent-inspired workflow. OpenFOAM Foundation 14 remains the initial numerical backend; CFD Workbench owns the engineering project, geometry/mesh association, model configuration, case generation, execution, monitoring and visualization. The application does not replace OpenFOAM numerics.

The first end-to-end target remains the 3D rectangular duct. Milestones 0–3 remain the source baseline: consolidation, project/workbench workflows, independent CAD topology and the Gmsh 3D meshing workflow. Existing checkpoint tags and the v0.8.0 application identity are preserved. No new application or replacement solver was created.

M3 target-machine acceptance was explicitly pending in the supplied handoff. The portable host still lacks the Windows Qt/MSVC runtime, Gmsh executable and WSL/Foundation 14 toolchain, so those M3 integration gates remain open. This M4 work proceeds on the portable source baseline as requested; it does not mark the prior M3 native acceptance complete. Resolve any M3 target-machine defects before relying on a mesh for M5 case generation.

## 2. Milestone 4 objective

Implement a real 3D engineering setup attached to the physical volume regions and patches of the selected Gmsh mesh:

- Newtonian fluid material name, density and dynamic viscosity;
- one-fluid cell-zone assignment for every named physical volume region;
- laminar, standard k-epsilon RAS and k-omega SST RAS model selection;
- per-patch velocity inlet, pressure outlet, no-slip wall, symmetry or open/zero-gradient condition;
- independent velocity/pressure values per patch;
- initial velocity and kinematic pressure;
- pressure reference cell/value;
- RAS turbulence-intensity and length-scale inputs;
- strict validation against the selected mesh;
- `.cfdw` project persistence and restore validation;
- no regression to the existing 2D case-based Phase 6 physics editor.

M4 stores validated engineering intent. Foundation 14 3D dictionary generation, field writing and case preflight are M5; simulation execution is M6.

## 3. Implementation delivered

### 3.1 Qt-independent engineering model service

Added:

- `src/physics/engineering_model_setup.h`
- `src/physics/engineering_model_setup.cpp`

The service discovers named physical volume groups and boundary patches from a 3D Gmsh MSH 2.2/4.x mesh. It verifies volume-cell coverage, one positive physical tag per volume cell, valid connectivity/topology screening, unambiguous single-patch external-face assignment, and one-to-one association between named physical surface faces and reconstructed exterior volume faces. It rejects 2D input, OpenFOAM polyMesh input (the original Gmsh volume-group provenance is not retained there), incomplete patch coverage and ambiguous overlapping assignments.

The data model represents a single incompressible Newtonian fluid. It stores `rho` and dynamic `mu`; `nu = mu/rho` is computed for summary/use downstream. It supports laminar, k-epsilon and k-omega SST selection, with turbulence intensity and length-scale inputs for RAS. It stores per-volume-region role/material assignments, per-patch condition and values, initial velocity/kinematic pressure, and a zero-based pressure-reference cell/value.

Validation rejects non-finite/non-positive material properties, unsafe material/physical names, invalid mesh binding, missing/duplicate/unrecognized zones or patches, unassigned region/patch entries, zero velocity inlet, missing inlet/outlet, invalid pressure values and invalid RAS inputs. All discovered patches remain independently configurable.

The mesh binding uses a deterministic FNV-1a signature over mesh format and dimension, point coordinates, element type/dimension/connectivity, physical tags/names, and boundary-patch identity/count. The absolute source path is intentionally excluded.

### 3.2 Qt setup dialog and MainWindow integration

Added:

- `src/ui/engineering_model_setup_dialog.h`
- `src/ui/engineering_model_setup_dialog.cpp`

The dialog exposes material properties; laminar/RAS selection; the physical volume-region table; exact per-patch condition selectors; separate inlet velocity components and outlet kinematic pressure; initial velocity/pressure; reference cell/value; and RAS intensity/length scale. Patch names and zone names are read-only mesh-derived identities. Name-based BCs are suggestions only; users must complete assignments and pass validation.

`MainWindow::configurePhysics()` routes a loaded 3D mesh to the new editor. The existing case-based Phase 6 service remains the path for the existing 2D workflow/no 3D Gmsh mesh. Accepted 3D model data is stored in project metadata and shown in properties/tree status. The UI explicitly identifies dictionary generation as M5 rather than claiming the model has been applied to a CFD case.

Loading a replacement mesh or geometry clears obsolete mesh-bound engineering assignments. On project reopen, the mesh asset is restored first, then the saved engineering model is parsed and validated against its signature and discovered zone/patch identities. Invalid/stale records are reported rather than silently treated as active.

### 3.3 Project persistence

Added optional `engineering_model` metadata to `ProjectMetadata`, serialized and parsed by the existing `ProjectStore` as an escaped string. Project format remains version 1. Existing version-1 project files without this key remain valid. `tests/core_tests.cpp` includes a round-trip regression check for the nested engineering-model record.

### 3.4 Tests

Added:

- `tests/engineering_model_setup_tests.cpp` — 38 direct checks for discovery, physical group identity/counts, default model, per-patch values, RAS data, serialization/restore, mesh signature mismatch, validation errors, missing/duplicate/ambiguous assignments and unsupported inputs.
- `tests/milestone4_engineering_model_structure_test.py` — source-integration checks for model API, GUI controls, MainWindow routing, project persistence, mesh/CAD invalidation and the M4/M5 responsibility boundary.

CMake registers both additions. Existing contract tests and all previous milestone source checks remain in place.

## 4. Verification results

| Configuration | Result | Notes |
|---|---:|---|
| GCC 14.2 Debug | **27/27 CTest passed** | Full suite |
| GCC 14.2 Release | **27/27 CTest passed** | Full suite |
| GCC 14.2 ASan + UBSan Debug | **10/10 selected contract tests passed** | Core C++ contract group; source/Python structure tests excluded from this sanitizer subset |
| Clang 17 Debug | **11/11 selected contract tests passed** | Core C++ contract group plus OCP fixture validation; source-structure/analytic tests were validated in GCC full suites |
| New M4 direct test | **38 checks, 0 failures** | Also runs under GCC Debug, Release, ASan/UBSan and Clang |
| Python OCP CAD fixtures | **5/5 passed** | Not equivalent to native C++ OCCT/MSVC build |

The full GCC Debug and Release runs include all 27 registered CTest tests: core/project persistence, Python OCP fixture validation, prior milestone structure checks, M4 source integration, CAD, Gmsh meshing, mesh I/O, physics configuration, engineering-model setup, solver execution, monitoring, visualization and Linux process-control smoke test.

The full Clang and ASan/UBSan CTest runs were not treated as complete because the command environment stalled when running the mixed full test set. The selected core C++ groups were rerun independently and passed, as recorded above. This is deliberately not reported as full 27/27 Clang or sanitizer coverage.

`git diff --check` is clean. The portable core builds with GCC and Clang. The GUI source is registered in the Windows Qt target and structurally checked, but could not be compiled or launched on this host.

## 5. Validation boundary — not claimed

The current environment does not contain the Qt 6 SDK / Qt6Widgets development package, Windows/MSVC runtime, Gmsh executable, WSL2 or OpenFOAM Foundation 14. Therefore this milestone does **not** claim:

- a native Windows Qt/MSVC Debug or Release GUI build;
- runtime verification of the new 3D dialog or MainWindow interaction;
- actual Windows project save/reopen acceptance with the GUI;
- actual Gmsh generation or import of a generated duct mesh;
- Foundation 14 `gmshToFoam`, `checkMesh`, `foamDictionary` or case execution;
- a 3D laminar/RANS CFD solution or analytical/physical benchmark.

M3 target acceptance remains open: native Qt/MSVC + OCCT GUI/CAD, real Gmsh generation, project reopen, Foundation 14 `gmshToFoam` and `checkMesh`. M4 is a portable-core-validated source delivery with Qt source integration checks, not a claim of full native Windows runtime acceptance.

## 6. Explicit M4 scope exclusions

- Multiple fluids, multiphase/VOF, solid or conjugate heat-transfer zones, porous media and rotating reference frames.
- Mass-flow/pressure inlets, moving/rotating walls, coupled interfaces and specialized outlet conditions.
- Generation of `0/U`, `0/p`, `0/k`, `0/epsilon`, `0/omega`, turbulence wall functions or any other Foundation 14 dictionary/field.
- Solver selection, numerical schemes, pressure-velocity coupling, time controls, convergence controls and execution.

Those are later milestones. In particular, RANS selection/input capture does not constitute a validated Foundation 14 RANS case until M5 generates dictionaries and Foundation14 utilities parse/check them.

## 7. Next steps

1. On the target Windows 11 machine, build the cumulative source with the existing MSVC 2022 x64 + Qt 6.12 + compatible OCCT SDK. Do not replace the existing workspace with an older archive.
2. Complete M3 target acceptance using `docs/MILESTONE_03_MESHING_GUIDE.md`: generate the rectangular duct in Gmsh, inspect physical groups, save/reopen, convert with Foundation 14 `gmshToFoam`, and record the full `checkMesh` report.
3. Exercise M4 on that actual Gmsh MSH: configure material, fluid region, all four boundary patches, initial/reference values; save/reopen; verify stale mesh detection.
4. Fix any native Qt/mesh acceptance defects before M5.
5. M5: consume the M4 saved model and generate a Foundation 14 3D incompressible laminar case while preserving the existing 2D generator. Add dictionary parser/preflight checks and then validate the duct in Foundation 14.

See `docs/MILESTONE_04_ENGINEERING_MODEL_GUIDE.md`, `docs/MILESTONE_04_VERIFICATION.md` and `docs/handoffs/MILESTONE_04_HANDOFF_NEW_CHAT.md`.
