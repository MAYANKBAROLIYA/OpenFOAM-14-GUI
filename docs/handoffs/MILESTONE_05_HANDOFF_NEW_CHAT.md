# New Chat Handoff — CFD Workbench after Milestone 5

**Prepared:** 22 November 2026
**Current product version:** `0.8.0` (keep this; milestone labels are Git checkpoints)
**Cumulative source:** Milestones 0–5
**Current branch:** `milestone-5-3d-openfoam-case-generation`
**Current commit:** run `git rev-parse HEAD` to identify this exact checkout
**Current tag:** `milestone-5-3d-openfoam-case-generation-2026-11-22`
**Parent:** `f2cfe9890ed1741a7ceeac1b790381f37bf82a05` (Milestone 4)
**Source of truth:** this handoff plus `docs/HANDOFF_CURRENT.md` and the cumulative M0–M5 archive.

## 1. The product objective remains unchanged

Build a professional native Windows CFD engineering workbench inspired by the workflow of ANSYS Fluent. This is not intended to be a thin button launcher for OpenFOAM. CFD Workbench owns project/engineering objects, CAD and mesh workflow, model setup, case generation, process orchestration, monitoring and result inspection. OpenFOAM Foundation 14 is the initial numerical backend; do not rewrite its solvers. Keep the backend interface suitable for a future native C++ solver.

The end-to-end target remains:

**Project → CAD → 3D mesh → physics → solver setup/case → run → monitor → embedded 3D results → transient post-processing/reporting.**

The first engineering acceptance benchmark is a 3D rectangular duct. Only after the full duct path is accepted should we progress to cylinder wake and marine/ship-related CFD cases.

## 2. What has been completed cumulatively

- **M0 — Source consolidation:** recovered and integrated earlier Phase 7 lineage, monitoring/visualization inspection, architecture and test coverage.
- **M1 — Workbench/project workflow:** functional tree/properties workflow and project-relative CAD/mesh/case asset persistence.
- **M2 — CAD:** OpenCASCADE service and geometry/topology workflow for STEP, IGES, BREP and STL; keep BREP independent of the Gmsh mesh layer.
- **M3 — 3D meshing:** Gmsh 3D service/dialog, ASCII MSH 4.1 parser/topology, named physical volume and boundary groups, solver-readiness checks and transactional mesh output. Actual Windows Gmsh generation and Foundation `gmshToFoam`/`checkMesh` acceptance remains open.
- **M4 — Engineering model:** mesh-bound Newtonian material, cell-zone assignments, laminar/RAS selection, per-patch BCs, initial/reference conditions, save/reopen metadata and strict validation. Native Windows Qt dialog/project acceptance remains open.
- **M5 — 3D case generation:** new Qt-independent Foundation 14 generator, 3D generation dialog, M4 exact-mesh/model validation, steady SIMPLE and transient PIMPLE/Euler case dictionaries, laminar/RAS initial fields, Workbench metadata/manifests, project route, and transactional MSH-to-OpenFOAM mesh conversion helper. Legacy 2D case generator remains separate and preserved.

The M5-specific portable case-generator test executable passes 56/56 direct contracts under GCC Debug, GCC Release, Clang 17 Debug and GCC ASan+UBSan Debug. The full portable CTest suite passes 30/30 under GCC 14.2 Debug, GCC 14.2 Release, Clang 17 Debug and GCC ASan+UBSan Debug. The independent Python OCP fixture test passes 5/5 as part of the full suite. These results validate portable generation/structure and mocked conversion behavior, not native OpenFOAM/Windows execution.

## 3. Important M5 compatibility decisions

1. `controlDict` selects `solver incompressibleFluid`; the Foundation 14 modular-solver executable is `foamRun`.
2. Foundation 14's `physicalProperties` stores `viscosityModel constant` and kinematic viscosity `nu = mu/rho`; it does not contain a `rho` entry. Workbench metadata preserves the original material `rho` and dynamic `mu`.
3. RAS `momentumTransport` includes the selected `kEpsilon` or `kOmegaSST`, `turbulence on`, and `viscosityModel Newtonian`.
4. M3 writes its primary mesh as ASCII MSH 4.1. Foundation 14 `gmshToFoam` expects the older flat MSH 2.x node/element records. M5's helper therefore uses Gmsh to export a separate ASCII MSH 2.2 file and preserves the original MSH 4.1 file.
5. The helper verifies physical names, converts with `gmshToFoam`, maps patch types using the saved manifest, checks cellZones and runs `checkMesh`. It backs up/restores `constant/polyMesh` on failure. Conversion is mocked in tests; no real Gmsh/OpenFOAM run has been claimed.
6. M5 supports one incompressible Newtonian fluid across configured volume zones; laminar, kEpsilon and kOmegaSST; first-order supported 3D volume/surface elements; single unambiguous physical-group assignments. It is not multi-region, compressible, multiphase or high-order.
7. The existing 2D `blockMesh` generator and front/back `empty` templates remain on their previous route. Do not merge 3D patch assumptions into that code.

## 4. Explicit acceptance boundary

The portable host lacked Qt 6/MSVC, OCCT C++ SDK, WSL2, Gmsh and OpenFOAM Foundation 14. Thus the following remain unverified:

- Native Windows Qt/MSVC build and interactive GUI.
- Native OCCT-enabled CAD import/build.
- Actual Gmsh MSH 4.1 → MSH 2.2 export.
- Actual Foundation 14 `gmshToFoam`, `foamDictionary`, and `checkMesh` execution.
- Real 3D laminar/RAS solver run, analytical duct comparison and engineering benchmark.

Do not call the product a fully validated 3D CFD application yet. The M5 portable implementation is complete and regression-tested; native/WSL acceptance is pending.

## 5. User's reported target machine

These were previously supplied in the user's handoff; do not ask the user to reinstall them:

- Windows 11 x64, target Windows 10/11.
- Visual Studio 2022 Build Tools / MSVC 2022 v143 x64.
- Qt 6.12.0 MSVC 2022 x64 at `C:\Qt\6.12.0\msvc2022_64`.
- CMake, Ninja, Git installed; use existing `windows-msvc2022` preset. Do not use MinGW.
- WSL2 Ubuntu 24.04.
- OpenFOAM Foundation 14 at `/opt/openfoam14/etc/bashrc`.
- Gmsh and ParaView previously reported installed/working.

## 6. First actions in the new chat

1. Read this file and `docs/HANDOFF_CURRENT.md` completely.
2. Inspect `git status`, current branch, latest commit, tags, and `git fsck --full`. Do not reset/force-switch/overwrite the user's existing Windows directory. Use the attached cumulative M0–M5 ZIP and a separate validation folder.
3. Inspect `docs/MILESTONE_05_3D_OPENFOAM_CASE_GENERATION_REPORT.md`, `docs/MILESTONE_05_VERIFICATION.md` and `docs/MILESTONE_05_3D_CASE_GENERATION_GUIDE.md`.
4. Complete the carried-over M3 real Gmsh duct generation and M3 Foundation 14 conversion/checkMesh acceptance; resolve M3 defects before relying on the mesh.
5. Complete M4 native Physics editor and `.cfdw` save/reopen acceptance.
6. Complete M5 real case generation, MSH2 staging/export, Foundation 14 conversion, patch/cell-zone verification, `foamDictionary`, and `checkMesh`. Record the complete output.
7. Only after those pass, start M6: run the generated 3D case using `foamRun` inside WSL2 through the existing process backend. Add reliable preflight, run/stop/restart, latest-time, logs and actual laminar duct validation. Preserve prior Phase 7 process integration; do not replace it with a new launcher.

## 7. Recommended M6 implementation plan

- **M6.1 — Case preflight:** validate M5 marker, `polyMesh`, fields/dictionaries, mesh patches/cellZones and Foundation 14 executable/environment before launch.
- **M6.2 — 3D process integration:** use current `IProcessBackend` / WSL runner to invoke `foamRun` with the case working directory. Keep stdout/stderr, cancellation and errors surfaced in GUI.
- **M6.3 — Run management:** safe stop, latest-time restart and clear process state on failed start or application close. Do not break existing Phase 7 2D run/stop behaviour.
- **M6.4 — First engineering acceptance:** steady laminar duct; compare pressure drop, velocity profile and mass flow with analytical expectations; document mesh and numerical settings.
- **M6.5 — Regression/packaging:** full CTest matrix, Windows Debug/Release, actual target acceptance report, cumulative source ZIP, Git tag, checksums and next-chat handoff.

Do not add broad RANS, transient or cylinder features until the basic 3D laminar flow is demonstrably executed and independently checked.

## 8. Files to use in the next chat

1. `CFDWorkbench_Milestone_0_1_2_3_4_5_Consolidated.zip` — authoritative source and full `.git` history/tags.
2. This handoff (`docs/handoffs/MILESTONE_05_HANDOFF_NEW_CHAT.md`).
3. `docs/HANDOFF_CURRENT.md` — current detailed cross-phase source of truth.
4. M5 implementation report, verification record and usage guide.
5. M4/M3 reports and guides as needed; all are inside the cumulative ZIP.

## 9. Starter instruction

Continue the existing CFD Workbench source from the cumulative M0–M5 archive. Do not rebuild the application from scratch, discard prior milestone history, rewrite OpenFOAM, or replace working 2D/CAD/process infrastructure. First complete native M3/M4/M5 acceptance on the user's existing Windows/WSL machine; then implement M6 in small, isolated increments and keep the full workflow coherent. Every milestone must include source, build/test evidence, actual engineering validation where possible, limitations, cumulative ZIP, Git checkpoint, checksums and handoff.

## 10. Cumulative archive verification

The delivered ZIP was extracted to a clean directory and its Git branch, M5 tag, earlier milestone tags and clean tracked working tree were checked. `git fsck --full` completed without repository errors (it reports dangling objects/tags from previously amended checkpoints). The extracted source was freshly configured and compiled in GCC 14.2 Debug and Release; CTest passed **30/30** in each configuration, and the M5 generator executable passed **56/56** direct contracts in each. These portable checks do not replace Windows/WSL/Foundation 14 acceptance.
