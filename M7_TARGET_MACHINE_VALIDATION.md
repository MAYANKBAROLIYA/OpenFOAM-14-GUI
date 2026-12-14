# M7 Target-Machine Validation Runbook

This runbook is for the existing Windows 11 / Visual Studio 2022 x64 / Qt 6.12 / VTK 9.4.2 / WSL2 Ubuntu 24.04 / OpenFOAM Foundation 14 setup. Do not reinstall working dependencies as a first step.

## 1. Extract and configure

Extract the source ZIP into a new working directory. Keep the existing working installation and project folders untouched.

Open **Developer PowerShell for VS 2022 (x64)** in the source root and run:

```powershell
.\scripts\validate-m7-windows.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -VtkDir "C:\VTK\install\lib\cmake\vtk-9.4"
```

If CMake cannot find OpenCASCADE, locate its existing CMake config and pass `-OpenCascadeDir`. Do not disable OCCT if native CAD import is part of the test scope.

The script builds all enabled Debug and Release targets, runs CTest, launches `CFDWorkbench.exe --self-test`, and verifies the VTK Qt support DLL is beside the executable. Retain the generated `validation/windows-m7` transcript logs.

## 2. GUI/workspace acceptance

Open the existing `FLOW OVER CYLINDER` project (or a copy). Verify:

- The main graphics viewport is the dominant central area.
- Central tabs switch one view at a time: Geometry/Mesh, Pressure, Velocity, Velocity Components, Vectors, Streamlines, Residuals, Drag, Lift, Force Components, Continuity, Flow Rates, Courant Number, Data Reports, Animation.
- The bottom area contains Console and Simulation Progress together; other monitors are not separate bottom docks.
- The tab strip handles overflow; the workspace can be reset and old dock layouts do not restore the crowded layout.
- Physics and Solution are navigation folders. Clicking a leaf opens only its corresponding task/editor.
- Visible dictionary names use `physicalProperties`, `momentumTransport`, `fvSchemes`, `fvSolution`, `controlDict`, and exact `0/field` paths.

## 3. Foundation 14 case validation

Use a copy of the existing 3D cylinder case. Before running, preserve the original case.

1. Open `controlDict` and check `solver`, `startFrom`, `startTime`, `stopAt`, `endTime`, `deltaT`, `adjustTimeStep`, `maxCo`, `maxDeltaT`, `writeControl` and `writeInterval`.
2. For a live-update test, set appropriate transient controls, for example `deltaT 0.005`, `writeControl runTime`, `writeInterval 0.01`, and ensure the selected solver/module supports this combination. Do not alter the dictionary automatically from the results view.
3. Check `physicalProperties`, `momentumTransport`, `fvSchemes`, `fvSolution`, `0/U`, `0/p` and every selected turbulence field.
4. Run `checkMesh` from the Workbench and retain the complete output. A zero exit code does not by itself prove acceptable mesh quality.
5. Check the generated case with the installed Foundation 14 dictionary/parser tools before running `foamRun`.

## 4. Live update and stop acceptance

Start a transient simulation and leave the Workbench on Pressure or Velocity.

- Confirm the first result appears after the first actual numeric time directory is written, not only after the solver exits.
- Confirm subsequent updates match actual written directory times.
- Confirm elapsed wall time, physical time and current `deltaT` update.
- Select a previously written time manually; confirm Follow Latest turns off and the viewport remains pinned.
- Use Stop during the solve. Confirm process termination, partial time directories retained, and no automatic case-dictionary rewrite.
- After stop, select Animation and play previous/next/pause/scrub through the actual saved time directories.
- Confirm animation is disabled during the active solve and available after stop/completion.

## 5. Pressure and velocity visualization

At multiple actual time directories:

- Compare the `p` or `p_rgh` field selected in the UI with the field actually loaded by the VTK reader. Do not relabel `p_rgh` as `p`.
- Verify `U` association (point/cell), derived `|U|`, and `Ux`, `Uy`, `Uz` arrays.
- Confirm mapper, contour filter, lookup table, legend and finite scalar range all use the same field and association.
- Compare Surface and Filled Contours at identical time/range. Filled Contours must show bands, not just surface coloring with contour lines.
- Verify vectors and streamlines use the real `U` field.
- Save screenshots and VTK reader array/range diagnostics for Pressure, Velocity, components, vectors and streamlines.

## 6. Turbulence model coverage

Structured model choices currently implemented for the incompressible workflow:

- Laminar.
- RAS: `kEpsilon`, `RNGkEpsilon`, `realizableKE`, `kOmega`, `kOmega2006`, `kOmegaSST`, `kOmegaSSTSAS`, `SpalartAllmaras`.
- LES: `Smagorinsky`, `WALE`, `kEqn`, `dynamicKEqn`.

For each selected model, generate a fresh copy of a valid test case, validate all generated files using Foundation 14, run `checkMesh` and then a controlled short solver run. Record exact model, field files, boundary fields, relevant dictionary entries, solver exit code and residual/output checks.

Other Foundation 14 RAS/LES catalogue entries are not automatically generated by the current structured setup. Use native dictionary mode only when you know the complete model-specific field, boundary, scheme and solver requirements; do not treat a dropdown/field entry as proof of full model support.

## 7. ParaView acceptance

After a case completes or is stopped, choose **Open Case in ParaView (paraFoam)**. Confirm it opens the active case through the configured Foundation 14 WSL distribution. While the solver is running the Workbench should keep embedded live snapshots available; external ParaView launch is deferred until the run has stopped/completed.

## 8. Benchmark acceptance

Run the benchmark case you have selected for final acceptance using a documented mesh, dimensions, physical properties, boundary conditions, time/steady settings, numerical schemes and solver tolerances. Record:

- OpenFOAM Foundation 14 build/version.
- Mesh statistics and `checkMesh` output.
- Residual and continuity criteria.
- Reference velocity, density, viscosity and reference area/length.
- Drag/lift force and coefficient history.
- Comparison with the chosen reference and error calculation.

A benchmark harness test or synthetic log parser test is not a physical CFD benchmark. Only label the result benchmark-validated when a real Foundation 14 solver run and quantitative comparison are complete.

## 9. Evidence to return

Retain and share:

- PowerShell validation transcript.
- CMake configure/build logs for Debug and Release.
- Complete CTest summaries (Passed, Failed, Not Run).
- Application startup/self-test output.
- GUI screenshots for central tabs, bottom status/console and each key task dialog.
- `checkMesh` output and OpenFOAM solver log.
- Actual written time-directory list and timestamps.
- VTK arrays/associations/ranges at more than one timestep.
- Stop and post-stop Animation evidence.
- ParaView launch evidence.
- Benchmark definitions and measured/reference comparison.
