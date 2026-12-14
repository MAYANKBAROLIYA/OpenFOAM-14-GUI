# CFD Workbench — Master Handoff
## Continue after Milestone 10: Native acceptance, final improvement and release hardening

**Application version:** 0.8.0  
**Current milestone:** M10 — End-to-end integration and engineering validation  
**M10 portable state:** implemented and portable-validated  
**M10 native/physical acceptance:** pending on user's Windows 11 + WSL Ubuntu-24.04 machine  
**Target:** Windows 10/11 x64, C++17, Qt 6 Widgets, MSVC 2022, OpenCASCADE 7.9.3, Gmsh, OpenFOAM Foundation 14 in WSL2.

## 1. Main objective and rules

We are developing a cumulative CFD Workbench comparable in workflow to ANSYS Fluent, using OpenFOAM Foundation 14 as the numerical backend.

**Do not replace the C++/Qt application with Python/PySide6. Do not rewrite the numerical solver. Do not overwrite the user's M5/M7/M8/M9 folders. Do not delete or weaken prior tests.** Continue from this M10 ZIP in a new folder. Keep all earlier functionality and only make additive, evidence-based repairs.

After M10 is accepted, the user plans a separate comprehensive final-improvement phase with all remaining GUI workflow gaps consolidated in one place.

## 2. Source and extraction

The supplied `CFDWorkbench_M10_Integration_Validation_Source.zip` is the cumulative M0–M10 source snapshot. Extract to a new folder, preferably:

```text
C:\CFDWorkbench_M10_Integration_Validation
```

Do not overwrite:

- `C:\CFDWorkbench_M5_SpacePath_Fix_Final_v2`
- `C:\CFDWorkbench_M7_Test`
- any M8 or M9 extracted project copy.

The package preserves the original uploaded Git repository and the cumulative working-tree changes. Check `git status`, active branch and the top commit before editing. The application version remains 0.8.0.

## 3. Known target-machine environment (from prior user handoff)

### Windows

- Windows 10/11 x64.
- Visual Studio 2022 / MSVC v143 x64.
- Qt 6.12.0 MSVC 2022 x64, previously under `C:\Qt\6.12.0\msvc2022_64`.
- OpenCASCADE 7.9.3, previously under `C:\opencascade-7.9.3-vc14-64\opencascade-7.9.3-vc14-64`.
- Gmsh Windows 4.15.2, previously under `C:\GMSH\gmsh-4.15.2-Windows64\gmsh.exe`.
- CMake and Ninja installed.
- M8 requires Qt6-enabled VTK; supply the matching VTK CMake directory and runtime `bin` directory.

### WSL2

- Distribution `Ubuntu-24.04`.
- OpenFOAM Foundation 14: `/opt/openfoam14`; source `/opt/openfoam14/etc/bashrc`.
- Linux Gmsh expected installed (prior handoff: 4.12.1).
- Use the existing Linux `/tmp` staging path for OpenFOAM operations; do not remove the M5/M6/M9 paths-with-spaces safeguards.

These paths are from previous user reports and have not been re-probed in the M10 portable environment. Verify local paths before running.

## 4. What M0–M10 contain

- M0: consolidation, project foundations and tests.
- M1: Qt workbench, model tree, project persistence and docks.
- M2: OpenCASCADE CAD import/geometry viewport.
- M3: Gmsh meshing, MSH import and mesh topology.
- M4: engineering model/material/physics setup and persistence.
- M5: 3D Foundation 14 case generation, MSH4.1-to-MSH2.2 conversion, nested patch typing, checkMesh and rollback-safe commit.
- M6: WSL solver execution, process supervision, logging, stop/restart/latest-time and copy-back.
- M7: residual, continuity, mass balance, force and simulation progress monitoring.
- M8: embedded VTK Results tab with 2D/3D fields, contours, vectors, streamlines, boundaries, camera and time controls; CAD viewport remains separate.
- M9: separate post-processing data core/workspace, OpenFOAM tables/logs, probes/line/surface/volume/forces/flux, statistics, time comparison, CSV/plot/HTML export.
- M10: benchmark cases, profile/reference comparisons, Foundation 14 run/copy-back/audit scripts, portable regression and native acceptance harness.

The M10 code intentionally adds benchmark/validation infrastructure and CMake tests without changing the prior numerical backend services. Existing M0–M9 source is included in the ZIP.

## 5. M10 benchmark inventory

1. **2D Poiseuille** — existing `examples/PoiseuilleChannel`, 400×40×1, nu=1e-5, kinematic delta-p=.06, analytical parabolic profile, bulk=.1 m/s, peak=.15 m/s, Re_Dh=400, 5% screening tolerances.
2. **2D lid-driven cavity** — `benchmarks/M10/2D/LidDrivenCavity`, 128×128×1, U_lid=1 m/s, nu=.01, Re=100, dedicated movingLid patch, Ghia centreline tables, screening RMS=.10 and max=.20 normalized by lid speed.
3. **3D square duct** — `benchmarks/M10/3D/SquareDuct`, 120×24×24, no empty patch, dimensions 2.0×.02×.02m, nu=1e-5, kinematic pressure drop .06, Fourier rectangular-duct profile, 10% relative L2 threshold. Axial development must be checked at other stations.
4. **Optional DFG cylinder** — `benchmarks/M10/2D/DFGCylinderRe20`, DFG 2D-1, Re=20, Gmsh ASCII MSH2.2, `gmshToFoam`, checkMesh, Cd/Cl/dp versus FeatFlow references. This is optional because Gmsh + Foundation `gmshToFoam` are required.

Thresholds are screening thresholds. True engineering acceptance additionally requires checkMesh review, convergence, mass balance and mesh refinement.

## 6. First action in this chat: native Windows verification

Open **Visual Studio 2022 x64 Developer PowerShell**, enter the project directory and run the script with the actual installed paths:

```powershell
Set-Location C:\CFDWorkbench_M10_Integration_Validation
.\scripts\verify-milestone10.ps1 `
  -QtRoot 'C:\Qt\6.12.0\msvc2022_64' `
  -VtkDir 'PATH_TO_QT6_ENABLED_VTK_CMAKE' `
  -VtkBin 'PATH_TO_VTK_BIN' `
  -OpenCASCADEDir 'PATH_TO_OCCT_CMAKE' `
  -OpenCASCADEBinDir 'PATH_TO_OCCT_BIN'
```

The script configures a strict Qt6 + VTK native build (`CFDWORKBENCH_REQUIRE_VTK=ON`), builds Debug and Release, runs registered regression tests in two repeatable batches, installs/deploys Qt runtime with `windeployqt`, deploys VTK/OCCT DLLs and runs `CFDWorkbench.exe --self-test`.

Do not use a generic Qt build or MinGW. Do not skip test failures. Save the complete PowerShell output.

## 7. Run live Foundation 14 benchmarks

After native build passes, from WSL:

```bash
source /opt/openfoam14/etc/bashrc
cd /mnt/c/.../CFDWorkbench_M10_Integration_Validation
bash scripts/run-milestone10-foundation14.sh --only all
```

Or invoke the Windows script with `-RunBenchmarks`. The mandatory runner executes the Poiseuille, cavity and 3D duct cases using Linux `/tmp` copies. It preserves raw logs and result data under:

```text
validation-results/M10/run-<timestamp>-<pid>/
```

For the optional cylinder, use the Windows script `-RunDfgCylinder` or run:

```bash
bash scripts/run-milestone10-dfg-cylinder.sh
```

It requires Gmsh and `gmshToFoam` in WSL and writes `validation-results/M10/dfg-cylinder-*`.

For each run, inspect actual `log.blockMesh`, `log.checkMesh`, `log.foamRun`, `log.foamPostProcess`, residuals and sampled fields. A zero exit code is not sufficient. Review non-zero time directories, `checkMesh` warnings, boundary integrity, velocity/pressure fields, mass flux, convergence and profile metrics. Do not suppress the known M5 determinant warning from the prior user `test4` case (72 cells below determinant 0.001).

## 8. Complete GUI acceptance checklist

1. App starts in Debug and Release with correct Qt/VTK/OCCT DLLs.
2. Create project; save/close/reopen.
3. Import STEP/IGES/BREP/STL and inspect geometry. Ensure separate Geometry/Mesh and Results viewports.
4. Generate/import the 2D and 3D meshes; verify named physical groups and statistics.
5. Confirm MSH4.1 original remains unchanged after Foundation conversion.
6. Open engineering model, edit material/physics/BCs, save/reopen.
7. Generate OpenFOAM case from GUI; run conversion/checkMesh.
8. Start a non-zero-flow solver, inspect stdout and all M7 monitors, Stop and Restart from latest time.
9. Open 2D/3D actual OpenFOAM results in M8: p, U magnitude/components, vectors, streamlines, boundary visibility and time switch.
10. In M9, load actual probes, line samples, volume/surface values, flux/forces; inspect units and exact-time pairing.
11. Export CSV, plot and HTML report. Cross-check values against raw files.
12. Run M10 benchmark scripts and store comparisons.

The full checkbox form is in `docs/MILESTONE_10_INTEGRATION_AND_VALIDATION.md`.

## 9. Validation already performed (portable environment)

- GCC 14.2 Debug portable core build completed, 44/44 steps.
- GCC 14.2 Release portable core build completed, 44/44 steps.
- Debug: 36/36 CTest tests pass in batch 1; M10 runner mock 1/1 pass in batch 2.
- Release: 36/36 CTest tests pass in batch 1; M10 runner mock 1/1 pass in batch 2.
- M10 benchmark harness: 12/12 pass.
- M10 staged-runner mock test passes and generates profiles from synthetic reference inputs. It is **not** a real OpenFOAM solver run.
- Source preflight includes all mandatory cases and optional DFG source.
- Bash and Python syntax checks pass.

Synthetic performance only: 400,000 log lines/28.5MB parser throughput Debug 28,631 lines/s and Release 87,437 lines/s; 1,000 time-directory metadata scans repeated 40x Debug 438 scans/s and Release 1,217 scans/s. These are not CFD solver performance or VTK rendering benchmarks.

## 10. Explicitly unverified

The M10 development environment lacked Windows/MSVC, Qt, VTK, OpenCASCADE, WSL2, OpenFOAM Foundation 14, Gmsh and ParaView. No native Windows application compile/startup or real physics benchmark was executed. The scripts and case dictionaries must therefore be treated as prepared for target-machine acceptance, not already physically validated.

Known backlog items remain: complete interactive CAD face named selections/BC editor, complete general GUI 2D geometry-to-solver workflow, general moving-wall GUI assignment, and remaining UI usability improvements. The M10 cavity case has a working configured moving-lid boundary in its standalone benchmark case; that does not complete the global GUI editor.

## 11. Next development phase

After M10 native/physical acceptance, the original ten milestones are complete. Then prepare a separate final-improvement roadmap which consolidates remaining bugs, GUI workflow gaps, numerical limitations, mesh/BC improvements, packaging and documentation. Continue additively; never replace working milestone code without regression evidence.
