# CFD Workbench v0.8.2 — Live Dimensional Force Monitor Fix

**Package:** Full source update based on the supplied `CFDWorkbench_v0.8.1_Streamline_Vector_ForceFix_Source(2).zip`  
**Package label:** `0.8.2-live-force-monitor-fix`  
**Baseline application project version in CMake:** `0.8.0` (the source project's existing version field is unchanged)  
**Package type:** full source ZIP; not a prebuilt Windows executable or installer

## Defect addressed

The earlier force monitor could remain empty or stale while the Cd/Cl coefficient history updated. The UI already polled both post-processing streams, but the dimensional-force parser did not correctly recognize the normal OpenFOAM Foundation 14 `forces.dat` row layout.

In Foundation 14, the centre of rotation (`CofR`) is written as commented file metadata, not as a numeric data column. The default non-porous force output therefore has 13 numeric values per row: time, pressure XYZ force, viscous XYZ force, pressure XYZ moment, and viscous XYZ moment. When porous contributions are enabled, porous force and moment triplets are added, giving 19 numeric values. Older third-party/legacy files that include `CofR` as numeric columns remain supported at 16 and 22 values.

## Changes

1. **Foundation 14 parser mapping:** Added the actual 13-column default layout and 19-column porous layout, with `CofR` treated as file metadata. Legacy 7-, 10-, 16- and 22-column compatibility mappings remain in place.
2. **Live append safety:** While the solver is appending a record, the parser retains the dominant complete row width and drops an incomplete/mismatched tail row. It does not discard already completed force history because the final record is only partially written.
3. **Shared live refresh:** The existing 2-second solver-monitor timer continues to scan `forceCoeffs` and dimensional `forces.dat` data on the same polling cycle. Each successful scan publishes the latest dataset to the `Forces (N)` page.
4. **Visible force history:** The dedicated tab is labelled `Forces (N)`. It plots pressure, viscous, optional porous components, resultant `Fx`, `Fy`, `Fz`, and `|F|`; its summary identifies the latest sample time and actual resultant.
5. **No coefficient-derived guesses:** Dimensional force values are calculated only from actual pressure/viscous force vectors in the `forces` function-object output. `Cd`/`Cl` alone are never converted into estimated Newton values.
6. **Regression guard:** Added assertions that the same polling worker reads the dimensional force table and publishes the refreshed dataset on the 2-second monitor cycle.

## How to see forces during a run

1. Build and launch this source revision using the Windows instructions below.
2. Generate or open a case configured with the Force / Coefficient monitor and at least one valid force patch. Case generation writes both `cfdwForces` (`forces`) and `cfdwForceCoeffs` (`forceCoeffs`) when force patches are configured.
3. Start a **new** solver run from the rebuilt application. A run already started by the old executable is not retroactively changed by installing new source code.
4. Open the main viewport tab named **Forces (N)**, alongside the existing Drag/Lift/Moment coefficient views.
5. The GUI rescans the files every 2 seconds. A new plotted force point appears when OpenFOAM writes the next `forces.dat` record. The output cadence still follows the function object's `writeControl writeTime` and the case's solver write schedule; a 2-second GUI poll cannot display a value that OpenFOAM has not written yet.
6. Confirm that the active case contains `postProcessing/cfdwForces/<time>/forces.dat`. If that file is absent, only coefficient output is available and the Newton force view correctly reports that actual force vectors are unavailable.

The latest resultant is computed per force-object/patch group:

`F_total = F_pressure + F_viscous + F_porous (when present)`

`|F| = sqrt(Fx^2 + Fy^2 + Fz^2)`

Separate force-object tables are not silently combined.

## Validation performed

Environment: Linux, GCC 14.2, CMake/Ninja, Release configuration. The portable C++ core was configured with GUI and VTK disabled because the Windows Qt/VTK toolchain is not present in this host.

- Release C++ core build: **PASS**.
- Complete Release CTest suite: **66/66 PASS**.
- Foundation 14 no-porosity 13-column fixture: **PASS**.
- Foundation 14 porous 19-column fixture: **PASS**.
- Legacy 7/10/16/22-column compatibility fixtures: **PASS**.
- Pressure + viscous resultant components and magnitude: **PASS**.
- Porous contribution to resultant: **PASS**.
- Partial tail-row read retains completed rows: **PASS**.
- Append a new complete timestep, rescan, and observe updated dimensional `Fx/Fy/Fz`: **PASS**.
- UI source-contract guard verifies the force dataset is polled and published on the same 2-second monitor cycle as coefficient data: **PASS**.

The CTest suite also ran its existing solver-monitoring benchmark and mock solver integration tests successfully. Those tests are not ship-CFD accuracy or convergence benchmarks.

## Not verified in this host

- Native Windows/MSVC/Qt desktop GUI build or launch for this revision.
- Visual confirmation of the `Forces (N)` chart updating in the running Windows GUI.
- An actual WSL OpenFOAM Foundation 14 solver run with a physical case.
- Ship-resistance accuracy, drag/lift coefficient agreement, grid convergence, or time-step convergence.

The uploaded package is source code. A native Windows build and a real OpenFOAM run remain required to confirm the interactive chart on the user's machine.

## Windows build

Open a Visual Studio 2022 Developer PowerShell with the project's Qt 6.12 MSVC 2022 x64 kit, a Qt-enabled VTK 9.2+ SDK, and OpenCASCADE if CAD import is required. From the extracted source root, run:

```powershell
powershell -ExecutionPolicy Bypass -File scripts/build-test-windows.ps1 -Parallel 2
```

The script configures the Windows GUI build, requires VTK, builds all targets, runs CTest, and checks for `build/windows-msvc2022/Release/CFDWorkbench.exe`.
