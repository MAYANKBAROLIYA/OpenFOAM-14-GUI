# Unified OpenFOAM Case Workflow Repair

**Baseline:** `benchmarks(20261202-180407).zip`  
**Release type:** updated source package (not a Windows executable)

## What changed

1. **One active case survives mesh import.** Importing a Gmsh mesh no longer clears a valid active OpenFOAM case. The case remains the target for physics setup, native dictionary editing, run, and monitoring; mesh-bound engineering metadata is invalidated separately because it belongs to the previous mesh signature.
2. **Gmsh-first generation no longer requires a pre-case engineering-model dialog.** For a 3D Gmsh mesh, the case generator seeds its initial material/patch model from the mesh physical groups. The user can then refine the native case settings in the case Physics and Solution editors.
3. **Case-first Gmsh flow.** A validated Workbench blank scaffold can be promoted in place into the imported-mesh M5 case. Promotion uses the existing transactional M5 generator, replaces the scaffold marker/instructions with the completed-case marker, preserves user-owned native additions, and does not accept arbitrary unmanaged non-empty folders.
4. **Missing dictionary bootstrap.** The case physics writer now initializes missing `system/fvSchemes` and `system/fvSolution` from the Foundation 14 templates when applying a model update. It no longer assumes those files already exist.
5. **Ship turbulence presets in the case Physics editor.** The case-based model page now exposes ship-resistance k-omega SST with standard wall functions or continuous Spalding treatment, and k-epsilon comparison presets with both wall treatments. Preset selection also applies the matching ship numerical-scheme profile.

## Preserved

- No viewport renderer, OpenGL/VTK viewport, CAD rendering, or orientation-triad source file was modified.
- No ShipMesher, snappyHexMesh generation, solver execution, live monitoring, result visualization, or post-processing implementation was replaced.
- Existing M5 transactional regeneration and unmanaged-directory protection remain in place.
- Existing 2D extrusion and VOF/Eulerian dedicated generation paths remain separate; scaffold promotion in this change is for the 3D single-phase imported-Gmsh path.

## Validation performed

- Linux Release portable core build: successful (`linux-core-release`, GUI target deliberately OFF).
- All 70 CTest checks passed across the full run and separately rerun tail segments. The single serial CTest invocation reached test 62 before the execution harness timed out; tests 63–70 were then run in separate groups and passed. The new architecture, physics configuration, blank-scaffold, and 3D case-generator regressions passed.
- New 3D case-generator regression: promote a valid blank scaffold in place; ensure the M5 marker replaces the scaffold marker; preserve user-added native include files and notes; pass M5 structural validation. Unmanaged non-empty target directories remain rejected by the existing test.
- New physics configuration regression: a mesh-only case with only `constant/polyMesh/boundary` and no solver dictionaries receives SST settings, creates `fvSchemes`/`fvSolution` and turbulence fields, and accepts separate boundary/material updates.
- Visualization-case metadata benchmark: 1,106.24 scans/s over 1,000 synthetic time directories and 40 scans (40,000 entries). This measures filesystem metadata discovery, **not VTK rendering**.
- Solver-monitor log parser benchmark: 85,739 lines/s and 6.11 MB/s on a synthetic 400,000-line log. This is a parser benchmark, **not CFD solver throughput**.

## Validation not possible in this environment

- The Windows Qt 6.12 + MSVC 2022 + VTK desktop target was not built or launched here. This environment is Linux, the configured validation preset sets `CFDWORKBENCH_BUILD_GUI=OFF`, and the required Windows Qt/VTK SDK is unavailable.
- The actual GUI close/non-responsive symptom therefore has **not** been reproduced or proven fixed in a live Windows session. The architecture defects identified in the source have regression coverage, but a Windows interactive test is still required to confirm the crash is gone.
- OpenFOAM Foundation 14 executables were not available here, so no real `gmshToFoam`, `checkMesh`, `foamRun`, or solver benchmark was run. The conversion workflow is covered by the existing mock/contract tests only.
- Native CAD import/runtime could not be exercised because OpenCASCADE is not installed in this environment.

## Recommended Windows acceptance sequence

1. Build the supplied source with the existing `windows-msvc2022` preset and the project’s Qt 6.12 MSVC + VTK environment.
2. In a new project, run the CAD → ShipMesher workflow, then `blockMesh`, `snappyHexMesh`, and `checkMesh`. Open Physics and apply Materials, SST preset, schemes, and boundary conditions; confirm the corresponding native files appear/update in the same case directory.
3. In a second project, create a blank case first, import a 3D Gmsh volume mesh, run Mesh → Convert Gmsh Mesh to OpenFOAM, and confirm the scaffold is promoted in place and the resulting `constant/polyMesh/boundary` patches appear in the same Physics editor.
4. Change one boundary value and one turbulence/numerical setting, Apply twice, and confirm the same native dictionaries update without regenerating the mesh or losing native user files.
5. Run the solver, verify live residual/force monitoring, load result fields in the viewport, and test post-processing; then change one GUI setting and rerun.

