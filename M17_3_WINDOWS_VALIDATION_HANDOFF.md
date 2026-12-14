# M17.3 — Windows / WSL acceptance handoff

## Baseline and installation

This release is based on the user-designated end-to-end `benchmarks(8).zip`, with the architecture and native editing work selectively integrated. Extract the archive contents directly into `C:\CFDWorkbenchM17` after backing up the current folder. The ZIP has project files at archive root and no extra enclosing folder.

## Build (PowerShell)

```powershell
cd C:\CFDWorkbenchM17

cmake --preset windows-msvc2022 `
  -DCFDWORKBENCH_QT_ROOT="C:/Qt/6.12.0/msvc2022_64" `
  -DQt6_DIR="C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6" `
  -DCFDWORKBENCH_ENABLE_VTK=ON `
  -DCFDWORKBENCH_REQUIRE_VTK=ON `
  -DVTK_DIR="C:/VTK/install/lib/cmake/vtk-9.4"

cmake --build .\build\windows-msvc2022 --config Release --target CFDWorkbench --parallel 2

.\build\windows-msvc2022\Release\CFDWorkbench.exe
```

If CMake reports a cached dependency path that differs from the listed installations, inspect the actual error before deleting the build directory or changing dependencies.

## First acceptance scenario — existing 2D cylinder project

Use a copy of the project and case, not the only copy.

1. Open the project and verify the original planar mesh is still loaded.
2. Under Mesh, run `Convert 2D Mesh to 3D Extruded Mesh` and choose the required extrusion thickness.
3. Confirm `mesh/OpenFOAM_2D_Extruded.msh` and `mesh/.openfoam_2d_extrusion.ini` were saved.
4. Open Solution -> `controlDict`; verify `endTime`, `deltaT`, `writeControl`, `writeInterval`, and other execution entries are independent of the other editors.
5. Open `fvSchemes`; change one scheme, Apply/save, close the project, reopen it, and verify it persists.
6. Open `fvSolution`; verify linear solver tolerance, `relTol`, `maxIter`, `pFinal`, `UFinal`, correctors, residualControl and relaxation settings.
7. Open Monitors and configure the desired force patches and reference values. The function-object entries should be generated under `system/controlDict` -> `functions {}`.
8. Generate the OpenFOAM case. The generation dialog should only request case identity/output and show read-only configuration summaries; it must not ask for extrusion/scheme/corrector/time settings again.
9. Select Solution -> Run Calculation. If `constant/polyMesh` is not present, Workbench should automatically start the staged MSH-to-polyMesh conversion and `checkMesh`, validate physical patches and cell zones, then continue the pending solver run only on successful validation.
10. Confirm `constant/polyMesh/{points,faces,owner,neighbour,boundary}` exists. Confirm `frontAndBack` is `empty` for the 2D extruded case.
11. Confirm the solver launches and existing live time, residual, Cd/Cl/Cm, and animation features continue to work.

## Directory/editor acceptance

- `controlDict` edits only `system/controlDict`.
- `fvSchemes` edits only `system/fvSchemes`.
- `fvSolution` edits only `system/fvSolution`.
- Parallel Processing edits `system/decomposeParDict`.
- Monitors configures runtime objects in `system/controlDict` -> `functions {}`.
- Monitors -> Optional Function Include Files opens `system/functions/`.
- Native OpenFOAM Case Files browses the complete case and supports creating files/directories and raw text editing.
- Editing a Workbench-managed dictionary warns that regeneration from project-level settings may replace the case-local edit.

## Case refresh acceptance

1. Generate and run a test case, producing time directories and `postProcessing` data.
2. Add a custom file under `system/` and an include fragment under `system/functions/` using the native browser.
3. Regenerate without changing the original mesh or patch/cell-zone configuration. Confirm non-colliding user files, function fragments, time directories, `postProcessing`, and converted `polyMesh` remain.
4. Change/reimport the source mesh or physical patch/cell-zone contract and regenerate. Confirm the previous `polyMesh`, time directories, `postProcessing`, and processor directories are invalidated rather than being reused against a changed mesh.
5. Confirm the application remains open and reports failures instead of closing unexpectedly.

## Current implementation boundary

- `system/decomposeParDict` configuration/editor is present. Full automated `decomposePar -> foamRun -parallel -> reconstructPar` orchestration is not part of M17.3.
- The raw native case browser supports custom Foundation 14 dictionaries and fields. Structured graphical editors remain targeted to the common single-phase setup.
- VOF and Eulerian solvers are not implemented yet.

## Report back

Capture the complete build log and, if the first solver attempt fails, ZIP the generated case's `system/`, `constant/geometry/`, `constant/polyMesh/` if created, plus the OpenFOAM Integration output and `.cfdworkbench/foamRun.log`. Do not include the whole build directory.
