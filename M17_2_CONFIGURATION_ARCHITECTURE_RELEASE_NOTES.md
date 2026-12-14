# CFD Workbench 0.8.0 — M17.2 Configuration Architecture

## Baseline

Built directly on the user-supplied `benchmarks(6).zip` source archive (the cumulative M17.1.1 tree). Existing live result synchronization, force-coefficient monitoring, animation playback, and Foundation 14 post-processing sources were retained.

## Implemented

### 1. Mesh-stage 2D-to-3D conversion

- Added a dedicated `Mesh → Convert 2D Mesh to 3D Extruded Mesh` operation and Simulation Tree entry.
- The operation extrudes the loaded planar mesh using `TwoDMeshExtruder`, preserves the original mesh, and writes `mesh/OpenFOAM_2D_Extruded.msh`.
- Stores thickness, source-mesh freshness metadata, and the extruded engineering model in `mesh/.openfoam_2d_extrusion.ini`.
- The conversion action is enabled only when an active project has a loaded 2D mesh.
- Generate OpenFOAM Case checks the saved conversion and detects if its source mesh has changed. It no longer asks for extrusion thickness or runs the extruder itself.

### 2. Output-only case-generation dialog

- Removed the second set of time, coupling, corrector, and finite-volume scheme controls from `ThreeDCaseGeneratorDialog`.
- The dialog now accepts the case name/output path and displays read-only Physics and saved Solution summaries.
- It constructs the case-generator configuration from the saved project `ProjectSimulationSetup` and engineering model.
- 2D case generation consumes the persisted Mesh-stage extrusion artifact.

### 3. OpenFOAM-aligned Simulation Tree

- Solution has separate `fvSchemes`, `fvSolution`, and `controlDict` entries.
- `Parallel Processing (decomposeParDict)` is a dedicated Solution item and opens the native `system/decomposeParDict` editor.
- Monitors are grouped under Solution and cover residuals, force coefficients, force components, mass balance, flow rates, and related reporting.
- A `Native OpenFOAM Dictionaries & Fields` group provides fixed shortcuts plus a full case browser.

### 4. Full native case file browser

- Added a recursive browser for the complete existing OpenFOAM case directory.
- Supports opening any normal-sized text file, creating new files/dictionaries, and creating directories.
- Relative path checks prevent absolute paths and parent-directory traversal.
- Files larger than 16 MiB are listed but not opened in the text editor.
- Individual file saves use the existing balanced-delimiter guard, external-change conflict check, backup, and atomic `QSaveFile` write.
- Before editing Workbench-managed dictionaries (`system/fvSchemes`, `system/fvSolution`, `system/controlDict`, `constant/physicalProperties`, `constant/momentumTransport`, and common initial fields), the editor warns that regenerating the case may replace native edits with saved graphical project settings.

## Important boundaries / not claimed complete

- The native browser edits the current generated case. It does not yet provide a project-level native-dictionary overlay imported automatically during future case generation. A native edit to a Workbench-managed dictionary is therefore case-local; the user must preserve it before regenerating the case. The editor now warns about this.
- Native text editing checks balanced delimiters and basic file/path safety; it does not run `foamDictionary` or the OpenFOAM parser to prove semantic correctness.
- Graphical `fvSchemes` controls continue to represent the Workbench's modeled/preset options. Full Foundation 14 syntax and scheme flexibility is available through native editing of `system/fvSchemes` after a case exists. The GUI is not claiming an exhaustive generated catalogue of every scheme keyword.
- Parallel Processing is exposed as a Solution task that edits `system/decomposeParDict`; a complete graphical decomposition-method designer and parallel run orchestration are not part of this milestone.
- VOF and Eulerian multiphase solvers are not implemented in M17.2. The architecture is being separated in preparation for future multiphase work; their fields, phase models, interphase exchange, interface-capturing schemes, and solver-specific dictionaries still require dedicated milestones.

## Validation

Portable Release configuration and build:

```bash
cmake --preset linux-core-release
cmake --build build/linux-core-release --parallel 2
```

CTest:

```bash
ctest --test-dir build/linux-core-release --output-on-failure -j2
```

Result in this environment: **53/53 tests passed**.

The 53 tests include core contracts, mesh extrusion, 3D case generation, physics configuration, solver execution, live WSL-wrapper sync using a fake solver, post-processing structure, M10 benchmark harness, mock Foundation runner, and the new M17.2 architecture acceptance test.

## Validation not available in this environment

This is not a target-machine-validated Windows GUI release. The Linux build used `CFDWORKBENCH_BUILD_GUI=OFF`; this host did not have the required Windows MSVC 2022, Qt 6.12, VTK 9.4.2, OpenCASCADE 7.9.3, WSL2, or Foundation 14 runtime. The following still require the user's Windows machine:

- MSVC/Qt/VTK/OCCT GUI build and application startup.
- Interactive verification that editor dialogs open independently and Apply/Save remain stable.
- Actual 2D mesh conversion in the GUI and `checkMesh` on the generated case.
- Confirming the generated `fvSchemes`, `fvSolution`, and `controlDict` match saved project settings.
- Native file browser editing and case regeneration behavior.
- Real Foundation 14 serial/parallel solver runs and live monitoring.
- Regression acceptance for live plots, animation buttons, and `foamPostProcess` in the running GUI.

Do not interpret the 53 portable tests as a Windows GUI or real CFD validation.
