# CFD Workbench — User Manual

**Application version:** 0.8.0  
**Target platform:** Windows 10/11 x64  
**CFD backend:** OpenFOAM Foundation 14 through WSL2 / Ubuntu 24.04

This manual describes how to install and use the current application source. It covers the main paths from a new installation to a simulation and result review. The workflow depends on the mesh and physics model selected; not every workflow uses the same case-generation route.

> **Important:** CFD Workbench is an engineering development release. A successfully generated case is not automatically a physically correct model. Inspect the mesh, boundary conditions, dictionaries, solver log and solution quality before using results.

## 1. Installation and prerequisites

### 1.1 Windows application

For a packaged release, use Windows 10 or Windows 11, 64-bit. Extract the entire Windows x64 package to a normal writable folder, for example `C:\CFDWorkbench`. Launch `CFDWorkbench.exe` from that extracted folder.

Do not copy `CFDWorkbench.exe` by itself. The application depends on Qt runtime DLLs, Qt platform plugins, VTK runtime DLLs and OpenCASCADE runtime DLLs. The release package must keep these files beside the executable and in their plugin subfolders. Do not delete or rename these files.

The application package does not install OpenFOAM or WSL for you.

### 1.2 WSL2 and Ubuntu 24.04

Install and enable WSL2 and an Ubuntu 24.04 distribution. The expected distribution name in the target setup is `Ubuntu-24.04`.

In Windows PowerShell, check the installed distributions:

```powershell
wsl --list --verbose
```

Confirm that `Ubuntu-24.04` is listed and its `VERSION` column is `2`. Start it once and complete the Ubuntu user's first-run setup.

### 1.3 OpenFOAM Foundation 14

Install OpenFOAM **Foundation 14** inside Ubuntu 24.04. The current Workbench integration expects the environment file:

```bash
/opt/openfoam14/etc/bashrc
```

Open Ubuntu and verify the installation:

```bash
source /opt/openfoam14/etc/bashrc
printf 'OpenFOAM version: %s\n' "$WM_PROJECT_VERSION"
command -v foamRun
command -v blockMesh
command -v snappyHexMesh
command -v checkMesh
```

The version must report `14`; the commands should resolve to executable paths. If these checks fail, repair the OpenFOAM installation before trying to run a case. The Workbench does not install, upgrade or repair the WSL distribution or OpenFOAM installation.

Back in CFD Workbench, select **Tools → Detect WSL / OpenFOAM**. Confirm that the application detects the Ubuntu WSL2 distribution and OpenFOAM Foundation 14. If it reports Ubuntu but not OpenFOAM, check the bashrc path and `foamRun` from Ubuntu.

### 1.4 Gmsh (for Gmsh meshing workflows)

Install a Windows x64 Gmsh distribution for the CAD-to-mesh workflow. The Workbench can use `gmsh`/`gmsh.exe` on `PATH` or the executable path selected in the Gmsh meshing dialog.

Gmsh is not needed merely to open and inspect CAD geometry. Direct STEP/IGES meshing through Gmsh requires a Gmsh build with its OpenCASCADE support. The bundled OpenCASCADE runtime used by the Workbench CAD viewer is a separate dependency from the Gmsh executable.

### 1.5 Python (ShipMesher only)

ShipMesher is the only current workflow that requires the separate Python environment. It supports 64-bit CPython 3.10, 3.11, 3.12 or 3.13. The bundled PowerShell setup script creates an isolated environment under:

```text
%LOCALAPPDATA%\CFDWorkbench\ShipMesher\venv
```

From the source/release folder, open PowerShell and run:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\ShipMesher\setup_python.ps1
```

The script uses an already installed compatible Python; it does not install Python itself or change the system Python. If no compatible 64-bit interpreter is installed, install CPython 3.10–3.13 x64 and run the setup script again. The script installs the CadQuery/OCP, NumPy, trimesh and parsing dependencies pinned in `tools/ShipMesher/requirements.txt`.

Gmsh-only, imported-mesh and existing OpenFOAM case workflows do not require this ShipMesher Python environment.

## 2. First launch and project setup

1. Launch `CFDWorkbench.exe` from the complete extracted application folder.
2. Select **File → New Project** and create a project in a writable location. Prefer a local work directory rather than a synchronised/network folder while first validating the workflow.
3. Save the project. The project configuration uses the `.cfdw` extension and stores project metadata, geometry/mesh references and configuration.
4. Select **Tools → Detect WSL / OpenFOAM** and verify the backend is ready before generating or running an OpenFOAM case.
5. Use the Simulation Tree and the central **Geometry / Mesh** workspace to inspect the current project state. Use **File → Save Project** after meaningful changes; the application also has project autosave/recovery support.

Keep the project directory and its referenced geometry, mesh and case directories in stable locations. Moving individual assets after importing them can break project-relative references.

## 3. Import and inspect CAD geometry

1. Open a project.
2. Select **Geometry → Import Geometry…**.
3. Select a supported CAD file: STEP/STP, IGES/IGS, BREP or STL.
4. Inspect the imported model in **Geometry / Mesh**. Use the viewport display controls to choose shaded, wireframe or shaded-with-edges modes and use orbit, pan, zoom and fit-to-view to inspect the shape.
5. Expand the Geometry/Parts items in the Simulation Tree to inspect the imported bodies, faces and edges.

CAD display triangulation is not a computational mesh. A CAD body appearing correctly in the viewport does not mean that it is a closed fluid volume or ready for meshing. Check units, watertightness, surface orientation, intersections, gaps and intended fluid-domain topology before proceeding.

## 4. Generate a mesh with Gmsh

Use this path for supported CAD/STL geometry or a prepared `.geo` meshing script.

1. Import the CAD model if the geometry is not already loaded.
2. Select **Geometry → Generate Gmsh Mesh…**.
3. Select or browse to `gmsh.exe` if Gmsh is not on `PATH`.
4. Choose the mesh output `.msh` path and configure the available mesh controls: minimum/maximum characteristic size, global size factor, curvature sizing, 3D algorithm, element order and optional optimization. The optional axis-aligned inlet/outlet classification is intended for simple geometries aligned with X, Y or Z.
5. Generate the mesh. The Workbench reads the resulting ASCII MSH file and performs preliminary connectivity, element-family and physical-group checks before displaying it.
6. Inspect the mesh statistics, domain bounds, element/cell families, physical regions and boundary patches.

### 4.1 Requirements for a solver-oriented 3D mesh

A 3D solver mesh needs named physical volume groups and named physical surface groups that cover all exterior faces. Each volume cell must belong to one physical volume group, and every exterior face must belong to exactly one named boundary patch. Missing, overlapping or ambiguous groups must be corrected in the geometry/mesh definition.

The Gmsh GUI does not currently provide a complete 3D inflation/boundary-layer extrusion workflow. Its local mesh-quality screening is preliminary and does not replace OpenFOAM quality checks. After conversion, run Foundation 14 `checkMesh` and inspect all warnings.

The STL route expects a closed, consistently oriented, suitable single-shell surface. Open, disconnected, self-intersecting or poor-quality STL surfaces may fail during volume creation.

## 5. Generate a ship mesh with ShipMesher (Beta)

**BETA FEATURE**

ShipMesher creates a preliminary ship-specific mesh-preparation workspace using a STEP representation of the **fluid domain**. It is not a general-purpose hull repair system and it does not, by itself, produce a complete solver-ready CFD case.

### 5.1 Input geometry requirements

The current generator expects a STEP solid representing the fluid-domain region, including the outer far-field box faces and internal hull faces. A hull-only STEP file without the surrounding fluid-domain volume is not supported by this version. Only the first STEP solid is processed; duplicate solids are not automatically merged or healed.

The current half-domain hull workflow expects the open hull edge to coincide with the configured Y-min symmetry plane. Confirm the geometry, axes, units and waterline before generating a case. The STEP scale input is used to convert the imported geometry to metres.

### 5.2 Prepare the Python environment

Complete [Section 1.5](#15-python-shipmesher-only) before opening the ShipMesher dialog. The dialog validates the Python interpreter and imports required dependencies before starting generation.

### 5.3 Generate the mesh-preparation workspace

1. Open a CFD Workbench project.
2. Select **Mesh → Create CAD Mesh Workspace (ShipMesher — Beta)…**.
3. Select the fluid-domain STEP file.
4. Select a new output case/workspace directory. Use a dedicated empty directory for each new ShipMesher geometry/mesh configuration.
5. Confirm the Python executable if the automatically detected interpreter is not the intended managed environment.
6. Set **STEP scale to metres** correctly. For example, a STEP file measured in millimetres generally needs a scale factor of `0.001`; confirm the file's actual units rather than assuming.
7. Enter the computational-domain X/Y/Z minimum and maximum bounds in metres and enter the free-surface waterline Z coordinate in metres.
8. Select coarse, medium or fine as an initial mesh preset. These are starting-point settings, not mesh-independence recommendations or acceptance criteria.
9. Optionally enable hull prism layers and set the layer count, first-layer thickness, expansion ratio and minimum layer thickness. Review these inputs carefully; prism-layer generation is sensitive to surface quality and local spacing.
10. Select **Generate Case** and inspect the progress and console output. Generation prepares the geometry and OpenFOAM meshing dictionaries; it deliberately does not execute OpenFOAM utilities.

### 5.4 Run and inspect the mesh

After generation, use the active workspace and the Mesh menu in this order:

1. **Mesh → Run blockMesh…** to generate the background mesh.
2. **Mesh → Run surfaceFeatureExtract…** only when the case contains a valid `surfaceFeatureExtractDict` and the feature-extraction step is needed.
3. **Mesh → Run snappyHexMesh…** to conform/refine the mesh around the hull and other configured surfaces.
4. **Mesh → Run OpenFOAM checkMesh…** to run the OpenFOAM mesh-quality/topology check.

The generated workspace should be checked at each stage using the OpenFOAM Integration/Console output. Do not proceed simply because the command returned control to the GUI. Inspect the full `checkMesh` output and investigate topology, quality and patch warnings. The generated mesh is imported into the Workbench viewport when the workflow completes successfully.

### 5.5 Generate the final solver case

The ShipMesher output is a **mesh-preparation workspace**, separate from the final solver case. It does not write the final solver's physics fields, turbulence model setup, numerical schemes or complete simulation settings.

After the mesh is generated and imported:

1. Configure the engineering model and boundary conditions as described in [Section 7](#7-physics-and-boundary-conditions).
2. Configure project-level Solution settings as described in [Section 8](#8-solution-and-case-generation).
3. Select **Solution → Generate OpenFOAM Case…**. The generated solver case is separate from the ShipMesher mesh-preparation workspace and receives the project configuration and prepared mesh.
4. Run **Mesh → Run OpenFOAM checkMesh…** against the final solver case and inspect the result before solving.

### 5.6 ShipMesher limitations and editing after generation

- The ShipMesher GUI inputs are not a live editor for an already generated workspace. Changing the STEP geometry, scale, domain bounds, waterline, preset or prism-layer parameters does not automatically update an existing workspace.
- For mesh-dictionary changes, edit the native files in the workspace, primarily `system/blockMeshDict` and `system/snappyHexMeshDict`, then rerun the necessary utilities in the correct order. Inspect `constant/triSurface/hull.stl` and the geometry report if the surface itself is in question.
- The GUI does not regenerate the mesh dictionaries automatically when you edit `meshgen_config.json`. Treat that JSON file as the saved input/configuration record, not as a live-linked editor.
- If you need to change the source STEP, scale, computational-domain dimensions or generation-level parameters, the safest workflow is to generate a separate workspace and compare/validate it independently.
- The generated `side`, `bottom` and `top` outer boundaries are OpenFOAM wall polyPatches; their field boundary conditions are separate. The current Engineering Model defaults assign no-slip velocity to `side` and `hull`, and slip velocity to `top` and `bottom`, with fixed-flux pressure handling on the wall patches. Verify the generated `constant/polyMesh/boundary` and the field files for the actual case.
- Domain clearances and coarse/medium/fine presets are not proof of domain independence or grid independence. Perform systematic sensitivity studies.
- The Python generator's own smoke tests do not run Foundation 14. Execute `blockMesh`, `surfaceCheck` where appropriate, `snappyHexMesh` and `checkMesh` in the installed target environment and retain their logs.

## 6. Convert/import a mesh for an OpenFOAM case

The Workbench supports both Gmsh mesh data and native OpenFOAM `constant/polyMesh` data.

### 6.1 Gmsh 3D mesh

1. Load or generate the MSH 4.x mesh and inspect its physical groups.
2. Generate the OpenFOAM case using **Solution → Generate OpenFOAM Case…** after the required Engineering Model and Solution settings have been saved.
3. Convert the mesh using **Mesh → Convert Gmsh → OpenFOAM polyMesh…** when needed. The M5 conversion helper stages an ASCII MSH 2.2 representation for Foundation 14 `gmshToFoam`, maps physical names and applies the configured patch contract.
4. Run **Mesh → Run OpenFOAM checkMesh…** and review the complete log. A case cannot run until a complete `constant/polyMesh` exists.

The Workbench may start the staged conversion/checkMesh automatically when Run Simulation is requested for a supported generated Gmsh case whose `polyMesh` has not yet been created. Review the output; do not treat automatic conversion as a substitute for reading the validation report.

### 6.2 2D mesh

The current 2D mesh-to-3D solver path uses a one-cell extrusion through the out-of-plane direction. Load the planar Gmsh mesh, configure and validate its Engineering Model, then use **Mesh → Convert 2D Mesh to 3D Extruded Mesh…** and provide the required extrusion thickness/direction options. The generated solver case uses the saved converted mesh. The front/back patches must be configured as appropriate for a 2D OpenFOAM case (typically `empty` for a one-cell-thick planar model).

### 6.3 Native OpenFOAM mesh

A mesh already containing `constant/polyMesh` can be imported through **Mesh → Import OpenFOAM polyMesh…**. Inspect the patch names and types. For current 3D single-phase/VOF/Eulerian workflows, configure the model and generate a solver case using the project-first case generation workflow.

## 7. Physics and boundary conditions

The Physics workflow configures the fluid model, material properties, boundary-condition roles and initial/reference values. The exact fields depend on whether the project uses single-phase, VOF or Eulerian physics.

### 7.1 Single-phase 3D engineering model

1. Load a supported 3D Gmsh mesh or a prepared native OpenFOAM mesh through the supported case workflow.
2. Expand **Physics** in the Simulation Tree. Configure its child tasks: **momentumTransport** for the fluid/turbulence model, **physicalProperties** for material properties, **Cell Zones** for volume-region assignments and **Boundary Conditions** for patch roles and field values. The Physics menu also exposes the Momentum Transport task.
3. Enter the fluid density `rho` in kg/m³ and dynamic viscosity `mu` in Pa·s. The kinematic viscosity is derived as `nu = mu/rho` in m²/s.
4. Select a supported laminar, RAS or LES model. Common RAS choices include k-epsilon variants and k-omega SST; use a model only when its required fields and settings are available for the selected case workflow.
5. Assign all physical volume regions to the intended fluid domain and assign every boundary patch exactly once.
6. For each patch, select the appropriate role and enter velocity inlet values (m/s), kinematic pressure outlet values (m²/s²), wall, symmetry or open/zero-gradient settings as appropriate.
7. Set initial velocity, initial pressure and reference values in the relevant Physics/Initialization task. For RAS, provide the turbulence initialization values requested by the editor.
8. Save the Engineering Model. Correct all validation messages before generating the solver case.

Boundary suggestions based on names such as `inlet`, `outlet`, `wall` and `symmetry` are only suggestions. Verify the physical meaning and orientation of every patch yourself.

### 7.2 VOF (two-phase free-surface flow)

The Foundation 14 VOF path uses `foamRun` with the `incompressibleVoF` solver module. Select the VOF project model and configure the two incompressible phases, their properties, surface tension/gravity and VOF/PIMPLE controls through the relevant Engineering Model and project setup dialogs.

Set the initial water/phase distribution using the available initial-region controls. Check the selected phase order and which phase is used for `alpha.<phase>`; verify the generated `0/alpha.*`, `0/U`, `0/p_rgh`, phase properties and boundary fields before solving. The alpha boundary condition must match the actual mesh patch topology/role. Do not copy a field condition from a different mesh without checking the patch types.

A successful case-generation check verifies structure, not the physical correctness or numerical stability of the free-surface setup. Begin with a small time-bounded case, monitor Courant number and interface behaviour, and verify mass conservation and time-step sensitivity.

### 7.3 Eulerian multiphase flow

The Foundation 14 Eulerian path uses `foamRun` with the `multiphaseEuler` solver module. Configure the phase list and per-phase properties, then review the generated phase fields and dictionaries before solving. Do not assume a single-phase boundary condition or turbulence setup is automatically valid for every phase.

The Eulerian feature remains dependent on the selected model configuration and the target OpenFOAM Foundation 14 build. Validate a small representative case before using it for engineering conclusions.

## 8. Solution and case generation

Project-level Solution settings are retained in the `.cfdw` project and written when the solver case is generated. They include available time/runtime controls, numerical schemes, solution controls, monitor/function-object setup and parallel/decomposition settings.

1. Open the Solution setup from **Solution → Project Simulation Setup…** or the corresponding Simulation Tree task.
2. Configure the solver/time controls. Review `startFrom`, `startTime`, `stopAt`, `endTime`, `deltaT`, write controls and any adaptive time-step controls that are exposed.
3. Configure the numerical schemes and linear/pressure-velocity solution controls for the selected solver model.
4. Configure monitoring and report definitions only for quantities that the case will actually write. Drag/lift coefficients require suitable force-coefficient function-object output; the monitoring panel does not invent missing data.
5. Save the project setup.
6. Select **Solution → Generate OpenFOAM Case…** and choose/confirm the case location and model-specific options.
7. Inspect the generated case folder. At minimum, review `system/controlDict`, `system/fvSchemes`, `system/fvSolution`, relevant dictionaries in `constant/` and all field files in `0/`.
8. Run **Mesh → Run OpenFOAM checkMesh…** for the final solver case and inspect its output.

The case generator performs structural checks and uses the current project configuration. It is not a complete OpenFOAM dictionary parser and it does not prove that all solver settings are physically appropriate. Foundation 14 `foamDictionary` and the actual OpenFOAM utilities/solver are authoritative.

### 8.1 Editing generated settings

The Workbench provides GUI editors for many common Physics and Solution values and writes the corresponding native OpenFOAM files. Not every OpenFOAM dictionary keyword or advanced setting is exposed in the GUI.

For settings not exposed by an editor, open the case directory and edit the relevant native files directly. Common locations are:

- `system/controlDict` — solver module, start/stop times, timestep, write settings and runtime controls.
- `system/fvSchemes` — time, gradient, divergence, interpolation and laplacian schemes.
- `system/fvSolution` — linear solvers, tolerances, PIMPLE/SIMPLE controls and relaxation.
- `constant/physicalProperties*` — phase/fluid material properties.
- `constant/momentumTransport` — turbulence/laminar/transport model selection.
- `constant/phaseProperties` and related phase dictionaries — multiphase properties.
- `0/` — initial fields and boundary conditions.
- `system/snappyHexMeshDict` and `system/blockMeshDict` — mesh generation controls for a ShipMesher workspace.

Stop the solver before editing dictionaries. Make a backup first. After manual edits, reopen/read the file and run the relevant preflight or OpenFOAM parser/mesh utility. Do not assume project metadata and a manually edited native dictionary remain synchronised: for advanced edits, treat the native case files as the final source of truth and avoid applying a GUI setting that would overwrite the same entries unexpectedly.

## 9. Run, monitor and stop a simulation

### 9.1 Pre-run checklist

Before selecting **Solution → Run Simulation…**, confirm:

- The selected case is the case you intend to run.
- The case contains a complete `constant/polyMesh` (points, faces, owner, neighbour and boundary files).
- `system/controlDict` names the correct Foundation 14 solver module and contains intended time/write controls.
- The `0/` fields match the chosen model and all field boundary conditions match actual mesh patches.
- The material, turbulence/transport, numerical schemes and solution controls are appropriate.
- `checkMesh` has been run and all warnings have been reviewed.
- The case directory is a dedicated directory for this independent simulation configuration (see Section 10).
- WSL2 Ubuntu and OpenFOAM Foundation 14 are detected by the GUI.

The Workbench solver preflight checks core files, including `system/controlDict`, `0/U`, `0/p`, `system/fvSchemes`, `system/fvSolution` and the OpenFOAM mesh boundary. Model-specific fields are validated by the corresponding case workflow. A preflight pass is not proof of convergence or physical validity.

### 9.2 Start and monitor

1. Select **Solution → Run Simulation…**.
2. Review the selected case and start mode. The runner respects the case's `controlDict` start setting or supports resuming from the latest time.
3. Confirm the run. The GUI launches Foundation 14 `foamRun` through WSL2 and streams stdout/stderr to the OpenFOAM Integration and solver output panels.
4. Monitor the observed `Time =` records, residuals, continuity information, Courant number and any available force/flow histories.
5. Use the Simulation Progress panel to see process state and parsed simulation time. A time-based percentage is an estimate, not a convergence metric.
6. Select **Solution → Stop Simulation** to request a stop. The runner sends SIGTERM and may attempt SIGKILL after its timeout if the supervised `foamRun` process remains alive.

The per-case Workbench log is written under:

```text
<case>/.cfdworkbench/foamRun.log
```

Review this log and the OpenFOAM output files even when the process reports completion. OpenFOAM solver errors and numerical divergence must be judged from the actual log and fields, not the GUI process status alone.

### 9.3 Resume behaviour

The runner supports starting from the configured start mode or from the latest time directory. `-latestTime` is a continuation mechanism for the same case and same intended physical/numerical setup. It is not a run-separation mechanism and must not be used to compare a new configuration against the previous one.

## 10. Running simulations safely

**IMPORTANT LIMITATION — RESULT ISOLATION**

The current application does **not** create a separate directory, run identifier or isolated results database for every solver launch. OpenFOAM writes numeric time directories and `postProcessing` files directly inside the selected case. The Workbench also writes a case-local `foamRun.log`.

For example, suppose you run a case with `deltaT = 0.001`, then change to `deltaT = 0.005` and run again in the same directory. The application does not automatically create `Run_001` and `Run_002`. Depending on `startFrom`, `startTime`, write intervals, `purgeWrite` and function-object settings, the second run may overwrite time folders with matching names, leave old time folders next to new ones, append/rewrite post-processing data, or otherwise create a time history that contains output from different configurations. The result viewer may then show directories from both executions as if they belonged to one case history.

**Required procedure: create a separate case directory for every independent simulation configuration.**

Use this rule when changing any of the following:

- timestep or adaptive timestep settings;
- mesh resolution, geometry or domain size;
- boundary conditions or initial conditions;
- laminar/turbulence model or turbulence parameters;
- physical properties or phase properties;
- numerical schemes or solver controls;
- single-phase, VOF or Eulerian model selection;
- any other setting intended for an independent comparison.

Recommended procedure:

1. Keep the original case directory unchanged as the first run's record.
2. Copy the complete case to a new directory, or regenerate a new case from the project into a new directory.
3. Give each case a descriptive name, for example `Case_Re100_dt001`, `Case_Re100_dt005` or `Case_SST_fineMesh`.
4. Change the settings in the new case only.
5. Run `checkMesh` and the required preflight on the new case.
6. Run the simulation and load results from that case separately.
7. Record the mesh, solver, model, boundary conditions and time-step details alongside the case.

Do not rely on **Clear Loaded Results** to separate runs. That action clears the currently loaded results view; it does not create an archive, restore overwritten time directories or isolate solver outputs.

## 11. Load and inspect results

1. Select **Results → Load OpenFOAM Results…**.
2. Select the case directory containing `system/controlDict`, `constant/polyMesh` and the written time directories.
3. Use the result workspace tabs to view fields and components available in that case. Common fields include `p`, `p_rgh`, velocity magnitude and velocity components; VOF cases may also expose phase fraction fields.
4. Choose a result time and representation (filled contours, slice, wireframe or boundary patches) where available.
5. Use the colour range, legend, camera and patch-isolation controls to inspect the field.
6. Refresh or follow the latest time when a simulation is running. Manual time selection and animation should be checked against the case's actual written directories.

### 11.1 Beta result views

- **Vectors (Beta):** velocity-vector glyph rendering is experimental. Sampling density and scale controls affect appearance, not physical values. Do not use the rendered arrows as a substitute for inspecting the underlying velocity field or for validated quantitative reports.
- **Streamlines (Beta):** streamline rendering is experimental. Available controls include integration direction, length and limited seed-location parameters. Seed placement is not a general arbitrary-boundary seed editor; results may be unreliable for flows that do not align with the current seeding assumptions or for complex recirculating/multidirectional flow. Validate streamline figures independently.

Pressure, velocity and scalar field displays should also be checked for correct field dimensions, units, time and range. A visually smooth contour does not establish mesh independence or solver convergence.

## 12. Monitoring and quantitative post-processing

The monitoring panels display actual data found in solver output and case `postProcessing` tables.

- **Residuals:** reads recognized solver residual records from the log.
- **Mass Balance / Continuity:** reads continuity-error information and reports boundary flux balance only when suitable synchronous inlet/outlet data exists.
- **Drag/Lift/Moment:** reads force-coefficient output when the relevant function objects and compatible `postProcessing` tables exist.
- **Flow rates:** reads configured boundary flow histories when available.
- **Data Reports / Post-processing:** reads OpenFOAM ASCII function-object tables and provides plots, statistics and exports.

The Workbench does not invent missing measurements. If drag/lift plots are empty, check whether the case is configured to write the required `forces` or `forceCoeffs` output and whether the patch names/reference values are correct. The same principle applies to flow rates, probes and sampled profiles.

A low residual does not guarantee a correct CFD solution. Review continuity, mass conservation, forces, mesh quality, convergence history, expected physics and independent reference data.

## 13. Project and case file locations

A Workbench project directory commonly contains:

```text
<Project>/
├── project.cfdw                 # project configuration/metadata
├── mesh/                        # imported/generated mesh assets and ShipMesher configs
├── geometry/                    # project geometry assets, where stored
└── case/                        # generated OpenFOAM cases
```

An OpenFOAM case contains standard directories such as:

```text
<Case>/
├── 0/                           # initial fields and boundary conditions
├── constant/                    # material/phase properties and polyMesh
├── system/                      # controlDict, fvSchemes, fvSolution, mesh dictionaries
├── postProcessing/              # OpenFOAM function-object output
└── .cfdworkbench/foamRun.log    # Workbench solver output log
```

Actual files vary with physics model and mesh-generation method. Retain all case dictionaries and logs when archiving a result.

## 14. Troubleshooting

| Symptom | Checks |
|---|---|
| GUI does not launch | Extract the complete Windows package; do not run a lone executable. Confirm the Qt `platforms/qwindows.dll` plugin and all runtime DLLs are present. Rebuild/redeploy with the Windows packaging workflow if the package is incomplete. |
| WSL distribution not found | Run `wsl --list --verbose`; confirm Ubuntu 24.04 is installed and uses WSL2. Start the distribution from a terminal before opening the GUI. |
| Ubuntu detected but OpenFOAM not ready | In Ubuntu, source `/opt/openfoam14/etc/bashrc`; check `WM_PROJECT_VERSION` is `14` and `command -v foamRun` succeeds. |
| ShipMesher Python validation fails | Install CPython x64 3.10–3.13, rerun `tools/ShipMesher/setup_python.ps1`, and check the managed venv. Do not mix packages into the system Python. |
| Gmsh executable not found | Install Gmsh and either add its directory to `PATH` or browse to `gmsh.exe` in the Gmsh dialog. STEP meshing needs a Gmsh build with OpenCASCADE support. |
| Gmsh mesh rejected | Inspect physical volume/surface groups, exterior-face coverage, duplicate or non-manifold surfaces and the ASCII MSH version. Use a valid closed solid for volume meshing. |
| ShipMesher fails on STEP | Confirm that the input STEP represents the fluid-domain solid and has the expected half-domain cut plane, correct scale and domain bounds. The current version does not merge/heal duplicate solids. |
| `snappyHexMesh` fails | Check that `blockMesh` completed, the STL exists in `constant/triSurface`, surface geometry is valid, inside/outside points are correct and the dictionary matches the actual geometry/patch names. Read `log.snappyHexMesh` and OpenFOAM Integration output. |
| `checkMesh` reports warnings | Inspect the full report. Review non-orthogonality, skewness, negative/invalid cells, patch coverage and mesh connectivity. Do not ignore warnings without engineering justification. |
| Solver preflight fails | Confirm a complete `constant/polyMesh`, `0/` fields and all required `system/` and `constant/` dictionaries exist. Confirm the solver module matches the generated model. |
| Solver exits but results look wrong | Read `.cfdworkbench/foamRun.log` and the OpenFOAM log; inspect residuals, continuity, Courant number, fields, boundary conditions and written time directories. A zero process exit code alone is not validation. |
| Results from separate settings appear together | The case has no per-run isolation. Stop using that directory for independent configurations; create a new case directory for each run. Existing mixed output may require restoring a clean case copy or regenerating the case. |
| Vector/streamline output looks odd | These are Beta tools. Check the actual velocity field and compare with an independent post-processor. |

## 15. Engineering verification checklist

Before accepting or reporting a simulation, record at least:

- geometry source, geometry units and any repair operations;
- mesh-generation method, mesh sizes/refinement, physical groups and mesh statistics;
- full `checkMesh` report and any accepted warnings;
- fluid/phase properties and model selection;
- all boundary and initial conditions;
- solver module, numerical schemes, linear solver tolerances, timestep and write controls;
- residual, continuity, Courant and mass/flow balance histories where available;
- force reference values and directions when using force coefficients;
- grid/time-step/domain sensitivity studies where relevant;
- a comparison with analytical, experimental or benchmark reference data where available.

The application is a workflow tool. Engineering acceptance remains the responsibility of the analyst.
