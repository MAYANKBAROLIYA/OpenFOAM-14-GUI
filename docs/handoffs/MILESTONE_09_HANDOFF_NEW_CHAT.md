# CFD Workbench — Master Handoff to New Chat
## M9 Quantitative Post-processing implementation checkpoint → M10 Integration and Validation

**Date:** 23 November 2026  
**Application version:** 0.8.0 (do not change without a deliberate release decision)  
**Current source checkpoint:** M9 implemented; portable core validated; Windows/WSL acceptance pending  
**Next milestone:** M10 — End-to-end integration and engineering validation  
**Platform:** Windows 10/11, C++17, Qt 6 Widgets, MSVC 2022, OpenCASCADE, Gmsh, VTK, OpenFOAM Foundation 14 in WSL2

---

## 1. Main objective

We are developing a commercial-quality native Windows CFD Workbench with an engineering workflow comparable in spirit to ANSYS Fluent. The application is a GUI/workflow layer; OpenFOAM Foundation 14 remains the numerical backend. Preserve the existing C++17/Qt 6 architecture, project format, GUI, CAD workflow, mesh integration, engineering-model setup, OpenFOAM case generation, solver execution, monitoring and visualization.

**Do not replace the application with Python/PySide6. Do not rewrite solver algorithms. Do not start a new architecture. Do not delete, reset or overwrite the earlier user's working project folders.** Continue from the M9 ZIP in a new copy.

## 2. Files to provide to the next chat

1. `CFDWorkbench_M9_PostProcessing_Source.zip` — authoritative cumulative source package, with source files at archive root.
2. `CFDWorkbench_M9_HANDOFF.md` — this complete handoff.
3. Optional quick references: `CFDWorkbench_M9_VERIFICATION.md`, `CFDWorkbench_M9_POST_PROCESSING_REPORT.md`, `CFDWorkbench_M9_PACKAGE_CONTENTS.md`, `CFDWorkbench_M9_SHA256.txt`.

After extracting the ZIP, use a fresh folder such as:

```text
C:\CFDWorkbench_M9_PostProcessing
```

Do not extract over `C:\CFDWorkbench_M5_SpacePath_Fix_Final_v2`, `C:\CFDWorkbench_M7_Test`, the M8 test folder or any active user project. Preserve backups.

## 3. Project objective and original milestone roadmap

| Milestone | Scope | Status at M9 |
|---|---|---|
| M0 | Project consolidation/foundation | Completed in inherited source |
| M1 | Qt application foundation, project management, dockable UI | Implemented |
| M2 | CAD import and geometry inspection | Implemented; native machine regression remains important |
| M3 | Gmsh mesh generation/import, 2D/3D mesh foundations and quality checks | Implemented; complete target-machine regression remains |
| M4 | Engineering model, materials, zones and BC/model data | Implemented; full interactive face selection/named BC editor remains backlog |
| M5 | Foundation 14 case generation, MSH conversion, `checkMesh`, WSL path-space fix | Implemented and previously exercised on user's machine; 72 low-determinant cells warning remains disclosed in old test case |
| M6 | Solver execution, preflight, logs, stop/restart, result copy-back | Implemented and previously exercised; earlier zero-flow run was not physical validation |
| M7 | Residual/continuity/mass/force/progress monitoring | Implemented; non-zero-flow target-machine validation remains |
| M8 | Embedded VTK 2D/3D result visualization, fields, vectors, streamlines, patches and time navigation | Implemented in source; native VTK and real-case acceptance remain |
| M9 | Quantitative post-processing, probes, integrals, flow/pressure/force histories, exports | Implemented; portable core validated; native Windows/WSL acceptance remains |
| M10 | End-to-end workflow regression, engineering benchmarks, final packaging/docs | Next |

## 4. Environment and dependencies previously reported by user

### Windows

- Windows 10/11 x64.
- Visual Studio 2022 / MSVC v143 x64.
- Qt 6.12.0 MSVC 2022 x64, previously at `C:\Qt\6.12.0\msvc2022_64`.
- CMake 3.25+; Ninja installed (Windows preset uses Visual Studio 17 2022 generator).
- OpenCASCADE 7.9.3 Windows x64; previous package location was `C:\opencascade-7.9.3-vc14-64\opencascade-7.9.3-vc14-64`.
- Gmsh Windows 4.15.2 previously at `C:\GMSH\gmsh-4.15.2-Windows64\gmsh.exe`.
- Qt-enabled VTK is required for strict M8/M9 Results GUI acceptance; discover the installed version's `VTKConfig.cmake` directory and runtime DLL directory instead of guessing paths.

### WSL2

- Ubuntu 24.04 (`Ubuntu-24.04`).
- OpenFOAM Foundation 14 at `/opt/openfoam14`, shell config `/opt/openfoam14/etc/bashrc`.
- Gmsh Linux 4.12.1.
- WSL path-with-spaces safeguard uses Linux-native `/tmp`; preserve it.

Do not reinstall these dependencies without first checking whether they already exist. Do not use MinGW. Confirm actual local paths before running verification scripts; the old path values are user-reported historical environment details, not freshly probed in the packaging environment.

## 5. Architecture/preservation rules

- Application remains native C++17 / Qt 6 Widgets / CMake.
- `src/backends/common/process_backend.h` remains the backend-neutral process interface.
- OpenFOAM/WSL-specific integrations remain under `src/backends/openfoam`.
- CAD/OpenCASCADE import remains independent of Gmsh; Gmsh remains a separate mesh action.
- The CAD-aware Geometry/Mesh viewport stays as-is.
- M8 Results viewport remains separate and embedded in the main Qt application; do not replace it with a standalone external viewer.
- M7 monitoring remains separate and live; M9 should not duplicate or break the monitor readers.
- M9 core is Qt-independent; M9 Qt UI is a separate dock/widget.
- The generated M9 config must not rewrite `system/controlDict`, existing solver dictionaries or existing `functions` entries.
- Preserve the M5 MSH 4.1 source, conversion, boundary patch type correction and WSL `/tmp` path-space/rollback behavior.
- Keep application version `0.8.0` unless explicitly making a planned release change.

## 6. What M9 implemented

### Data reader and calculations

- Reads actual ASCII tables from `<case>/postProcessing/` and actual M6 `.cfdworkbench/foamRun.log` residual/continuity records.
- Supports point probes, line samples, surface/volume function-object data, forces, force coefficients, boundary flows, residuals, continuity, pressure drop and inlet/outlet flow balance.
- Expands vector field outputs to X/Y/Z components.
- Reader limits: 512 files, 8 MiB/file, 64 MiB total, 200,000 rows/file, recursion depth 12; skips symlinks and invalid/non-finite input and surfaces warnings.
- Computes min/max/mean/RMS and trapezoidal integral against the user's selected X column.
- Pressure drop is inlet average pressure minus outlet average pressure, paired on exact/matching times.
- Flow balance derives net flux/relative imbalance from actual paired inlet and outlet histories.
- Time comparisons require actual matching time samples and do not fabricate interpolation.
- Residual iteration axis is cumulative inner linear-solver iterations; M6 logs do not expose true SIMPLE outer-iteration IDs.

### Foundation 14 generated setup

- Creates a standalone `system/cfdworkbenchPostProcessingDict` and `system/cfdw-postprocess.sh`.
- Configures probes, line sets, `volFieldValue`, `surfaceFieldValue`, patch flux, pressure histories, `forces` and `forceCoeffs` where requested. Foundation 14 `foamPostProcess` resolves fields from each selected function object; do not inject a standalone `readFields` function object.
- Runner uses Linux-native `/tmp` staging for path-with-spaces safety and copies back only M9-owned `cfdw*` outputs.
- Does not mutate `controlDict`, existing functions, solver configuration or previous `postProcessing` content; refuses overwrite of an existing M9 setup.
- User must supply correct actual fields, patch names, coordinates, force reference density/velocity/length/area/directions/centre of rotation.

### UI and exports

- New Post-processing dock in main MainWindow; separate from CAD/mesh and M8 Results viewport.
- Case path/load refresh, type/table selectors, setup generation and run controls, field and patch settings, time selector, X/Y selectors, chart, computed statistics and numeric table.
- Exact-time comparison, transient time navigation/playback integrated with M8 ResultsViewport.
- Selected table/all data CSV, chart image and HTML engineering report.
- Tree custom engineering glyphs from M8 remain in place.

### 2D and 3D behavior/units

M9 reads/post-processes actual results from either 2D or 3D cases. 2D OpenFOAM convention uses an `empty` front/back patch and typically a one-cell extrusion. Integrated flow/area/volume quantities retain the actual mesh depth. For the supplied Poiseuille case this thickness is 0.001 m; compare per-depth results with the proper convention. The M5 incompressible pressure field `p` is kinematic pressure, so reports keep OpenFOAM dimensions and do not relabel it as Pa.

M9 does **not** finish the entire upstream 2D workflow (CAD plane/2D mesh generation/interactive face BC editor) and it does not run a new CFD solver. It operates on valid already-solved cases.

## 7. Portable validation already completed

- GCC 14.2 Debug configure/build passed.
- Debug complete CTest suite **35/35 passed**.
- GCC 14.2 Release configure/build passed.
- Release suite coverage **35/35 passed**, executed in two bounded CTest batches (22/22 and 13/13); two boundary tests were rerun individually.
- M9 data contract and source-structure tests are registered; M0–M8 regression tests remain.
- Generated bash helper syntax checked with `bash -n` in this Linux environment.
- No Windows Qt/VTK/OCCT SDK or MSVC toolchain existed here; GUI build/startup not claimed.
- No WSL2/OpenFOAM Foundation 14 binary existed here; the generated dictionaries were not run by actual `foamPostProcess`.
- No new CFD simulation and no physical validation result are claimed.

Read `docs/MILESTONE_09_VERIFICATION.md` and `docs/MILESTONE_09_POST_PROCESSING_REPORT.md` for exact boundaries.

## 8. First action in next chat — native Windows build and verification

Run PowerShell as a Visual Studio 2022 x64 Developer PowerShell from the extracted project root. Substitute the actual VTK/OCCT package paths:

```powershell
.\scripts\verify-milestone9.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -VtkDir "C:\path\to\VTK\lib\cmake\vtk-<version>" `
  -VtkBin "C:\path\to\VTK\bin" `
  -OpenCASCADEDir "C:\path\to\opencascade\cmake" `
  -OpenCASCADEBinDir "C:\path\to\opencascade\bin"
```

The script configures mandatory Qt6-enabled VTK, builds Debug and Release, runs the complete CTest suite in each, installs/deploys the GUI, copies VTK runtime DLLs and executes `CFDWorkbench.exe --self-test`.

If this exposes a compile or startup problem, fix it on a copy of this M9 source without deleting or replacing M0–M8. Do not claim native acceptance before both Debug and Release and GUI smoke pass.

## 9. Target-machine M9 functional acceptance — do not skip

### A. 2D Poiseuille

The existing case/template is `examples/PoiseuilleChannel`.

- It is a 2D, one-cell-thick 0.001 m extrusion with `frontAndBack` empty.
- Channel length 2.0 m, height 0.02 m, kinematic viscosity 1e-5 m²/s, inlet/outlet kinematic pressure 0.06/0 m²/s².
- Analytical fully developed reference: `Ubulk=0.1 m/s`, `Umax=0.15 m/s`, `Re_Dh=400`; `reference_profile.csv` is analytical, not solver output.
- First use existing `Allrun` / Foundation 14 workflow to solve the case (record OpenFOAM version, actual `checkMesh`, convergence and mass balance). Sample at mid-length away from inlet/outlet effects.
- In M9 Post-processing select the case and generate: p/U fields; line sample across channel mid-height; point probes; volume stats; wall surface stats if required; inlet and outlet flux balance; pressure drop.
- Run the generated post-process action and reload the generated actual tables.
- Plot Ux versus y. Export CSV and compare with `reference_profile.csv` at the sampled x-location. Record L2/bulk/peak errors; no automatic pass claims without actual results.
- Confirm `empty` front/back patches do not produce fake wall flux; integrated output includes the 0.001 m thickness.

### B. Actual 3D case

Use a previously solved real case (not a fabricated fixture). Verify:
- `U` / `p` line samples and points;
- volume average/integral;
- named physical patch surface integration;
- inlet/outlet flux, relative mass imbalance and pressure drop;
- `forces` and `forceCoeffs` with case-correct `rho`, `Uinf`, `lRef`, `Aref`, directions and `CofR`;
- compare force and flow values against independently computed/known values or trusted external post-processing.

### C. Time and export checks

- Select multiple real time directories / samples and check X selection (time / sample / cumulative inner linear solver iterations).
- Compare two exact time samples; try one missing time and confirm it is reported as unavailable, not interpolated.
- Verify transient animation/time changes in M8 Results viewport.
- Export a selected CSV, all tables as CSV, a plot image and HTML report; reopen each and check headers, dimensions, units, time ordering and numbers.
- Check file truncation or missing-output warnings are visible.

### D. Non-regression

Open the app and confirm M0–M8 behavior still works: project create/save/reopen, CAD import, Gmsh mesh display/import, Engineering Model Setup, case generation/conversion, `checkMesh`, run/stop/restart, monitoring, M8 2D/3D results and custom tree icons. Record any issue rather than working around it silently.

## 10. M10 — original objective and plan

M10 must verify the complete application as one workflow:

`Create Project → Import CAD → Inspect Geometry → Generate Mesh → Set up Engineering Model → Generate OpenFOAM Case → Convert Mesh → checkMesh → Configure Simulation → Run → Monitor → Visualize → Post-process → Export`.

Required tests:

1. **2D lid-driven cavity**: create/obtain a valid 2D mesh and moving-wall/lid BC, run Foundation 14, assess residual/continuity/mass balance and compare centreline u/v with an accepted reference (e.g., Ghia et al. data where appropriate). The current known limitation is full interactive face selection/named BC editing and moving-wall UI; this may need a clearly scoped enabling fix before full workflow acceptance. Do not pretend it is already complete.
2. **2D Poiseuille**: run `examples/PoiseuilleChannel`, compare mid-channel velocity profile to analytical reference, verify flow rate and pressure drop.
3. **3D case**: run a real 3D duct/channel or cylinder case, verify flow, pressure and forces against independent references.
4. Verify M5 conversion and `checkMesh` warnings, M6 run/stop/restart/copy-back, M7 monitoring and M8 visualization plus M9 tables/exports.
5. Preserve test reports, screenshots where useful, solver logs, `checkMesh`, mesh properties, boundary names, material data, simulation parameters, residual histories and reference-comparison metrics.
6. Final package: source, build instructions, required dependencies, deployment instructions, automated test results, native acceptance records, engineering validation report, known limitations, checksums and final handoff.

No solver accuracy should be inferred from a successful process exit code or a zero-flow test.

## 11. Known backlog / constraints that must not be forgotten

- Complete interactive CAD face selection and named selections, multi-face patch grouping, rename/delete and physical-group preservation through Gmsh.
- Complete boundary-condition editor for 2D/3D, moving wall with prescribed velocity for lid-driven cavity, and generation/validation of matching OpenFOAM fields.
- Full 2D end-to-end CAD/mesh/boundary workflow. M8/M9 can visualize/post-process 2D results but this does not mean the upstream workflow is complete.
- Mesh quality improvements: checkMesh remains authoritative; old test mesh had 72 cells with determinant below 0.001 and warning must stay visible.
- Native MSVC/Qt/VTK/OCCT and WSL Foundation 14 end-to-end acceptance.
- Non-zero flow and engineering benchmark validation; earlier user-reported M6 run was a trivial zero-flow solution.

## 12. Roadmap after M10

After M0–M10 and full final acceptance, do a separate comprehensive hardening/usability phase: fix remaining UI inconsistencies, boundary workflow gaps, robust unit handling, validation/error dialogs, performance, packaging/installer, broader mesh quality diagnostics and solver/post-processing limitations. Do not expand scope in a way that risks the stable milestone baseline before M10 has been accepted.

---

**New chat instruction:** Start by extracting the M9 package in a new folder, read this handoff and `docs/MILESTONE_09_VERIFICATION.md`, run `scripts/verify-milestone9.ps1`, and fix any target-machine M9 acceptance failures without rewriting M0–M8. Then execute real 2D and 3D cases and complete M10. Preserve all previous code and validation evidence.
