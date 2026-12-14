# Milestone 17 — Integrated monitoring, editor UX and live-result workflow

## Baseline and scope

This milestone was implemented on the user-supplied `benchmarks(5).zip` source baseline. Existing solver, mesh, Gmsh/2D extrusion, OpenFOAM conversion, project serialization and VTK result-viewer paths were retained. The numerical solver implementation was not rewritten.

The work consolidates monitoring setup, makes monitor configuration available before and after case generation, improves persistence and editor interaction, and strengthens live-output/playback synchronization.

## Delivered changes

### 1. Monitor Manager and force reporting

The project Simulation Setup dialog has a Monitors page. The same project-level monitor configuration is reachable from the Simulation Tree before and after a case exists. It includes:

- Solver residual/continuity histories.
- Patch-integrated force and coefficient output (`forces` and `forceCoeffs`).
- Drag, lift and moment coefficient histories (Cd, Cl and moment coefficient).
- Pressure and viscous force components through the `forces` output.
- Inlet/outlet mass-balance and boundary-flow histories.
- Inlet-to-outlet pressure-drop history.
- User-defined Foundation 14 function-object dictionary entries.
- Reference density, reference velocity, reference length, reference area, drag/lift directions, moment axis and centre of rotation.

The Monitor Manager accepts function-object dictionary entries without an outer `functions {}` wrapper. The input is size-limited and checked for balanced dictionary delimiters/comments/strings. This is a conservative syntax guard, not a replacement for Foundation 14 runtime validation. Arbitrary C++ `codeStream` execution is not enabled by this editor.

For live solver monitoring, Workbench writes its own `system/cfdworkbenchFunctionObjects` include and inserts the include into `controlDict/functions`. Existing user `functions` entries are preserved. Workbench-owned files and `controlDict` are backed up before updates. The post-processing dictionary used by `foamPostProcess` remains separate because field-reading function objects needed for offline post-processing must not be blindly installed into a running solver.

After a case already exists, applying Monitor Manager changes updates the active case with backups. To calculate monitors over already-written time directories, run the configured post-processing workflow. To collect live histories, run the next solver execution with the monitor include installed and ensure the case writes the needed time directories.

### 2. 2D and 3D monitor/case paths

The 2D one-cell extrusion and `frontAndBack empty` workflow from the supplied baseline remains intact. Monitor setup is passed through both 2D and 3D case-generation paths. The existing 2D physical boundary patches remain separate from the generated `frontAndBack` dimensionality patch.

### 3. Project settings and compatibility

Project simulation settings remain independent of the generated OpenFOAM case. The project schema was advanced to version 4 to retain:

- Custom Function Object entries.
- Project-level `fvSchemes` selections.
- Pressure-drop monitor enablement.
- Existing solution and monitoring reference settings.

Deserialization keeps backward compatibility with schema 1, 2 and 3 projects; newly absent fields receive defaults. Case generation restores persisted scheme choices when writing Foundation 14 dictionaries.

### 4. Dialog interaction and sizing

The following editors support resizing/maximizing, a useful minimum size, and Apply without closing:

- `fvSolution` editor.
- `controlDict` editor.
- Native OpenFOAM dictionary editor.
- Project Simulation Setup / Monitor Manager / project `fvSchemes` editor.
- Case-backed Physics Setup editor (`physicalProperties`, `momentumTransport`, `fvSchemes`, boundary and initialization pages).

The case-backed Physics Setup pages are scrollable to avoid fields being clipped on shorter displays. Apply writes the current selected configuration scope to the active case and saves project metadata while keeping the editor open. Save & Close applies the final state and closes that editor. Cancel closes without applying edits that have not already been applied; an earlier Apply is deliberately persistent and is not rolled back by a later Cancel.

### 5. Live result discovery, refresh and animation synchronization

The source retains and exercises explicit polling/synchronization paths:

- New live solver result discovery: 500 ms timer.
- VTK viewport time-directory refresh: 500 ms timer.
- Transient playback UI/time-list synchronization: 400 ms timer.
- Playback operations: play, pause, step forward/back, current-time selection and speed selection.

Newly written time directories are discovered automatically; actual update cadence still depends on the solver's `writeControl` / `writeInterval` and the availability of complete fields. Playback needs at least two available result times. The GUI/VTK playback behaviour still requires interactive testing on the target Windows system.

## Cylinder reference setup for the supplied 2D example

The earlier user-provided `checkMesh` output showed a domain from `(0 0 -0.05)` to `(2.4 1.2 0.05)` and cylinder bounds `(0.5 0.5 -0.05)` to `(0.7 0.7 0.05)`. This implies a cylinder diameter of 0.2 m, a cylinder centre `(0.6 0.6 0)`, and a 0.1 m extrusion thickness. For the user's water / 0.01 m/s example, consistent reference entries are:

| Setting | Value |
|---|---:|
| Force patch | `CYLLINDER` (exact spelling from the mesh) |
| Reference density | `1000 kg/m^3` |
| Reference velocity | `0.01 m/s` |
| Reference length | `0.2 m` |
| Reference area | `0.02 m^2` (`0.2 × 0.1`) |
| Drag direction | `(1 0 0)` |
| Lift direction | `(0 1 0)` |
| Moment axis (`pitchAxis`) | `(0 0 1)` |
| Centre of rotation | `(0.6 0.6 0)` |

These values apply only if the actual cylinder and extrusion thickness remain as shown in that earlier mesh check. Recalculate `Aref = D × thickness` if either dimension changes. The force patch must be the cylinder wall only, not the top/bottom patch or `frontAndBack`.

Foundation 14's actual function-object output must be checked after a real run. A populated tree node does not by itself prove that Cd/Cl/Cm have been computed. The expected generated output locations include `postProcessing/forcesCylinder` and `postProcessing/forceCoeffsCylinder` (actual subfolder names depend on the generated object names).

## Build and automated validation

### Portable Release build

Command used:

```bash
cmake --build build-portable --parallel 2
```

Result: all portable core, utility and test targets built successfully (100%). This is the dependency-free core build with the Qt GUI explicitly disabled, not a Windows desktop build.

### Test suite

The project has 51 registered CTest tests. They were run in batches to avoid resource contention between the two longer tests:

```bash
ctest --test-dir build-portable \
  -E 'milestone10_(benchmark_harness|runner_mock_integration)' \
  --output-on-failure -j 2

ctest --test-dir build-portable \
  -R '^milestone10_benchmark_harness$' --output-on-failure

ctest --test-dir build-portable \
  -R '^milestone10_runner_mock_integration$' --output-on-failure
```

Results:

| Batch | Result |
|---|---:|
| Standard / structural / contract tests | 49/49 passed |
| Benchmark harness | 1/1 passed |
| Mock solver-runner integration | 1/1 passed |
| **Total** | **51/51 passed** |

The mock solver-runner test once exceeded the command timeout on an earlier rerun; an isolated rerun completed and passed in 18.6 seconds. It was not disabled or removed.

The M17 Python structure test was also byte-compiled and passed after the final case-backed Physics Setup Apply addition. Modified C++ files passed a delimiter-balance scan.

## Validation limitations — do not interpret as completed

This environment does not have the Windows MSVC 2022 + Qt 6.12 + VTK 9.4.2 desktop toolchain or an OpenFOAM Foundation 14 runtime. Therefore this delivery does **not** claim:

- A Windows Qt GUI binary was compiled in this environment.
- The modified Qt widgets were runtime-click-tested on Windows.
- The generated M17 `controlDict` include was executed by a live Foundation 14 `foamRun`.
- A real cylinder simulation produced verified numerical Cd, Cl or Cm histories under this M17 build.
- The live VTK refresh and animation controls were visually verified on the user's machine.

The portable C++ core, dictionary generation/parsing tests, workflow structure tests and mock runner tests did pass. A real target-machine acceptance run remains mandatory before calling the GUI release fully validated.

## Windows Release rebuild

Extract this source package into a **new folder** so that the existing known-good source/build stays untouched. In PowerShell, change to the extracted folder containing `CMakeLists.txt` and run:

```powershell
cmake --preset windows-msvc2022 `
  -DCFDWORKBENCH_QT_ROOT="C:/Qt/6.12.0/msvc2022_64" `
  -DQt6_DIR="C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6" `
  -DCFDWORKBENCH_ENABLE_VTK=ON `
  -DCFDWORKBENCH_REQUIRE_VTK=ON `
  -DVTK_DIR="C:/VTK/install/lib/cmake/vtk-9.4"

cmake --build .\build\windows-msvc2022 `
  --config Release `
  --target CFDWorkbench `
  --parallel 2
```

Use Release because the existing Qt and VTK installations are Release builds. If CMake cannot locate the Qt-enabled VTK SDK, stop and inspect the VTK package configuration rather than turning VTK off silently.

Launch with the known runtime paths:

```powershell
$qt = "C:\Qt\6.12.0\msvc2022_64"
$env:PATH = "$qt\bin;C:\VTK\install\bin;C:\opencascade-7.9.3-vc14-64\opencascade-7.9.3-vc14-64\win64\vc14\bin;$env:PATH"
$env:QT_QPA_PLATFORM_PLUGIN_PATH = "$qt\plugins\platforms"
$env:QT_QPA_PLATFORM = "windows"
Start-Process ".\build\windows-msvc2022\Release\CFDWorkbench.exe"
```

## Target-machine acceptance checklist

1. Open a copy of the existing cylinder project; keep the original project folder untouched.
2. Open Simulation Tree → Monitors / Configure Monitors. Enable force coefficients, enter `CYLLINDER`, verify reference values and enable any additional required monitors. Add one safe built-in/custom monitor as a separate test.
3. Apply settings and confirm the monitor editor remains open. Save & Close, reopen, and verify persisted values.
4. Generate/update the case. Inspect `system/controlDict` and `system/cfdworkbenchFunctionObjects`; verify the include is present, `forces` and `forceCoeffs` are emitted when enabled, and an unrelated user function object remains intact.
5. Run Foundation 14 `foamDictionary` or the available dictionary validation and `checkMesh` on the case.
6. Run a real cylinder simulation with suitable write intervals. Confirm `postProcessing/forcesCylinder` contains pressure/viscous force and moment data and `postProcessing/forceCoeffsCylinder` contains Cd/Cl/moment-coefficient histories.
7. Check the Workbench Drag, Lift, Moment and Force Components panels against the actual output files.
8. During a transient run, confirm the viewport discovers newly written complete fields. After at least two time records exist, test Play, Pause, next/previous, slider selection and playback speed.
9. Open `fvSolution`, `fvSchemes`, `controlDict`, physical properties and native dictionary editors on a short display. Confirm resizing/scrolling, Apply without closing, Save & Close and Cancel behaviour.
10. Reopen a pre-M17 project and confirm all previously stored geometry, mesh, physics, solver settings and results remain available.

## Release decision

This is a **tested source candidate**: portable Release core build succeeded and all 51 registered tests passed across the documented batches. It is not yet a target-machine-validated Windows GUI release. The Windows Release build and the actual Foundation 14 cylinder run above are the final acceptance gates.
