# New Chat Handoff — CFD Workbench after Milestone 4

**Prepared:** 22 November 2026
**Application version:** `0.8.0` (keep unchanged)
**Current milestone branch:** `milestone-4-engineering-model-setup`
**Previous checkpoint:** `milestone-3-3d-meshing-2026-11-22`
**Current checkpoint:** `milestone-4-engineering-model-setup-2026-11-22`

## 1. Read this first

Use the accompanying cumulative ZIP as the authoritative source tree. Read:

1. `docs/HANDOFF_CURRENT.md`
2. `docs/MILESTONE_04_ENGINEERING_MODEL_REPORT.md`
3. `docs/MILESTONE_04_VERIFICATION.md`
4. `docs/MILESTONE_04_ENGINEERING_MODEL_GUIDE.md`
5. `docs/MILESTONE_03_MESHING_REPORT.md` and `docs/MILESTONE_03_MESHING_GUIDE.md`

Do not start from an older Phase ZIP, overwrite the user's Windows workspace with an earlier archive, create a replacement application, or rewrite the existing numerical backend. Preserve all Git history/tags and the v0.8.0 application version.

## 2. Product objective

Continue building a native Windows C++17 / Qt 6 Widgets CFD engineering workbench with an ANSYS Fluent-inspired workflow. OpenFOAM Foundation 14 is the initial numerical backend; CFD Workbench owns the project, CAD/mesh workflow, engineering configuration, case generation, process control, monitoring and post-processing. Preserve `BackendCommand` / `IProcessBackend` so a future native C++ solver remains possible.

The first complete end-to-end acceptance target is the 3D rectangular duct. The intended workflow remains CAD → 3D mesh → physics → 3D case → run/stop/restart → monitoring → embedded 3D results → transient post-processing. Do not claim a commercial Fluent-equivalent product; target a coherent, validated 3D incompressible CFD MVP.

## 3. Baseline and preserved lineage

- Application version remains `0.8.0`.
- M0–M3 cumulative baseline was clean at tag `milestone-3-3d-meshing-2026-11-22`, commit `3ef541fb0980a89095c4712a94105dbe0d13bd91`.
- Milestone 4 is additive on branch `milestone-4-engineering-model-setup`.
- Preserve Phase 0–7 tags and Milestone 0–3 tags.
- Existing native Windows environment was reported as Windows 11, MSVC 2022 v143, Qt 6.12.0 MSVC x64, WSL2 Ubuntu 24.04, OpenFOAM Foundation 14, Gmsh and ParaView. Do not ask the user to reinstall these, and do not use MinGW.

## 4. What Milestone 4 adds

### Core service

- `src/physics/engineering_model_setup.h/.cpp`
- Discovers named Gmsh physical volume regions and exact boundary patches from 3D MSH 2.2/4.x ASCII input.
- Binds project model settings to a deterministic mesh geometry/topology/physical-group signature.
- Configures one Newtonian incompressible fluid: material identifier, density `rho`, dynamic viscosity `mu`, derived `nu=mu/rho`.
- Supports Laminar, standard k-epsilon RAS and k-omega SST RAS selection; stores turbulence intensity and length-scale inputs.
- Assigns every named volume region to the Fluid domain and configured material.
- Assigns each exact named patch independently to Velocity Inlet, Pressure Outlet, No-slip Wall, Symmetry or Open/zero-gradient.
- Stores per-patch inlet velocity and outlet kinematic pressure, initial velocity/kinematic pressure, pressure reference cell/value.
- Strict validation; versioned serialize/deserialize and human-readable summary.

### UI/project integration

- `src/ui/engineering_model_setup_dialog.h/.cpp` exposes the model editor.
- MainWindow routes 3D meshes into the new editor.
- Existing Phase6 case-based physics editor remains the path for legacy 2D cases.
- `ProjectMetadata::engineering_model` is optional and persisted by existing `.cfdw` v1 serializer; project format version stays v1.
- On reopen, restore the project mesh then validate the stored signature and assignments. Mesh/CAD replacement invalidates stale settings.
- M4 explicitly does not generate Foundation 14 dictionaries. That is M5.

## 5. Verification state

- GCC 14.2 Debug full suite: 27/27 passed.
- GCC 14.2 Release full suite: 27/27 passed.
- GCC ASan+UBSan selected contract suite: 10/10 passed.
- Clang 17 selected core contract suite: 11/11 passed.
- M4 direct contract: 38 checks, 0 failures.
- Python OCP CAD fixtures: 5/5 passed.

The full Clang and sanitizer mixed CTest runs were not reported as full passes because the command environment stalled when running all tests as one group; selected core subsets were rerun independently and passed.

The portable environment lacks Qt6 development libraries, Windows/MSVC runtime, Gmsh executable, WSL2 and Foundation14. Therefore no native Windows GUI compile/launch, native OCCT C++ build, real Gmsh duct run, `gmshToFoam`, `checkMesh`, `foamDictionary` or CFD run is claimed.

## 6. Explicit remaining M3 acceptance gate

The supplied M3 report/handoff did not claim target-machine acceptance. Still required on the user's Windows/WSL machine:

1. Build the cumulative GUI with MSVC 2022, Qt 6.12 and compatible OCCT.
2. Import CAD and generate the supplied rectangular duct through the Gmsh UI.
3. Inspect named `fluid`, `inlet`, `outlet`, `walls` physical groups.
4. Save and reopen the project.
5. Convert with Foundation14 `gmshToFoam`.
6. Run Foundation14 `checkMesh` and save the complete output.

Do not use M5 to bypass/falsely mark this gate. Fix any native M3 defects first.

## 7. M4 native acceptance still required

After M3 is accepted:

1. Import the actual Gmsh MSH 4.1 duct into a project.
2. Open Physics → Physics Models & Boundary Conditions.
3. Configure material `rho`, `mu`, Laminar; ensure volume `fluid` is assigned.
4. Assign inlet velocity, outlet kinematic pressure and walls no-slip.
5. Save project, close/reopen, confirm values and exact patch/zone binding restore.
6. Change/replace the mesh and verify stale engineering settings are invalidated/rejected.
7. Verify legacy 2D setup path still opens and behaves as before.

## 8. M4 limitations

- One incompressible Newtonian fluid only; no multiphase, solids, CHT or porous zone model.
- No mass-flow/pressure inlet, moving/rotating wall or coupled patches.
- RAS selection and intensity/length scale are stored only; actual turbulence fields/wall functions are M5 dictionary-generation tasks.
- MSH 2.2/4.x ASCII only; OpenFOAM polyMesh cannot reconstruct original Gmsh volume-group provenance for this editor.
- M4 does not generate solver dictionaries, choose numerical schemes, execute a case or validate CFD physics.

## 9. Next milestone — M5: general 3D Foundation 14 case generation

Consume the saved, validated M4 model and the original 3D Gmsh mesh to generate a true 3D incompressible laminar case. Preserve existing 2D case generation exactly. Implement and test:

1. robust M4 metadata reader and case preflight;
2. MSH-to-Foundation14 patch/zone mapping (after target `gmshToFoam` acceptance);
3. `0/U`, kinematic `0/p`, required turbulence fields when applicable;
4. Foundation14 `constant/physicalProperties` and `constant/momentumTransport` in version-correct syntax;
5. required `system/controlDict`, `fvSchemes`, `fvSolution` and solver selection;
6. strict consistency checks for patch names and each BC type;
7. generated-case ownership/backup safety and no mutation outside managed case output;
8. unit tests for dictionary text, integration/preflight tests, then actual Foundation14 `foamDictionary`/`checkMesh` checks on the duct.

First complete Laminar 3D duct and compare computed pressure drop/velocity profile and mass conservation against analytical expectations before expanding RANS.

## 10. Files to attach to the next chat

1. `CFDWorkbench_Milestone_0_1_2_3_4_Consolidated.zip` — cumulative source and Git history (most important).
2. `CFDWorkbench_Milestone_4_Engineering_Model_Report.md`.
3. `CFDWorkbench_Milestone_4_Verification.md`.
4. `CFDWorkbench_Milestone_4_HANDOFF_NEW_CHAT.md`.
5. `CFDWorkbench_Milestone_4_SHA256SUMS.txt`.

The guide and full reports are included in the ZIP under `docs/`.

## 11. New-chat starter instruction

Continue from the attached cumulative Milestone 0–4 ZIP. Inspect branch/tag/status and read `docs/HANDOFF_CURRENT.md` before source edits. Do not start by rewriting the application. First perform the outstanding Windows/WSL M3 acceptance and native M4 GUI save/reopen test described above. Resolve acceptance defects. Then implement M5 as an additive 3D Foundation14 case-generation workflow using the saved engineering model; preserve the Phase6 2D path and all earlier tags. Keep test evidence, report, guide, cumulative ZIP, checksum and a new handoff after the milestone.
