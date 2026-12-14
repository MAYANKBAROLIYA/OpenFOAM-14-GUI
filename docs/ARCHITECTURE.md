# Architecture notes

Phase 0 established a dependency-light C++ core and the CMake/Qt application target. Phase 1 adds a Qt Widgets presentation shell. Phase 2 introduces a Qt-independent project persistence service. Phase 3 adds a backend-neutral process contract, a WSL/OpenFOAM process adapter and an OpenFOAM Integration dock. Phase 4 adds a Qt-independent case generator and its GUI settings dialog. Phase 5 adds Qt-independent mesh readers/statistics, Gmsh and OpenFOAM mesh actions, boundary patch inspection and a Qt wireframe viewport. Phase 6 adds a Qt-independent incompressible physics-configuration service and a Qt Widgets setup dialog.

## Current presentation structure

```text
MainWindow (QMainWindow)
    ├── Menus and top toolbar
    ├── SimulationTreeWidget (left dock)
    ├── ViewportPlaceholder (central widget; Phase 5 mesh wireframe + patch highlight)
    ├── PropertiesPanel (right dock)
    └── Output docks (tabified at bottom)
          ├── Console
          ├── Solver Output
          ├── Residuals
          ├── Force Monitoring
          ├── Mass Balance
          ├── Simulation Progress
          ├── OpenFOAM Integration (Phase 3)
          └── Generate OpenFOAM Case dialog (Phase 4)
```

The Phase 1 interface now hosts the Phase 2 project workflow, Phase 3 OpenFOAM integration dock, Phase 4 case-generation action, Phase 5 mesh workflows and Phase 6 physics configuration dialog. The central viewport draws imported mesh wireframes and highlights selected boundary patches. Field visualization and monitoring remain future phases.

## Target service and backend boundaries

Future phases should preserve the intended dependency direction:

```text
Qt desktop UI
    │
    ▼
Application services
    ├── Project and configuration services (Phase 2: ProjectStore)
    ├── Backend-neutral process interfaces (`src/backends/common`)
    │       ├── OpenFOAM / WSL process adapter (`src/backends/openfoam`)
    │       └── Native C++ solver backend (future)
    ├── Case-generation service (`src/backends/openfoam/case_generator.*`)
    ├── Independent CAD kernel service (OpenCASCADE, `src/geometry/cad_geometry.*`)
    ├── Qt-independent mesh model/readers/statistics (`src/mesh/mesh_io.*`)
    ├── Meshing adapters (Gmsh CLI now; blockMesh/snappyHexMesh as separate future adapters)
    ├── Foundation 14 `gmshToFoam` / `checkMesh` integration
    ├── Monitoring and data readers
    └── Visualization services (VTK/Qt)
```

Keep OpenFOAM-specific process, case and dictionary details inside `src/backends/openfoam` and its supporting services when those phases are implemented. Do not expose OpenFOAM-specific types in general application/UI headers. The OpenFOAM Integration view owns its runner privately; general project and properties widgets remain unaware of WSL APIs.

## Layout persistence

`QMainWindow::saveState()` / `restoreState()` persist the dock and toolbar layout. The object name of each `QDockWidget` and `QToolBar` is therefore stable and unique. The saved layout is a local application preference, not project data. The state format version is currently 1.

## Planned backend interfaces

The backend-neutral boundary should eventually cover:

- Environment detection and backend capabilities.
- Case creation and validation.
- Mesh import/generation.
- Solver launch, stop and restart.
- Process output and status events.
- Monitoring data streams.
- Result/time-directory discovery and field metadata.

The OpenFOAM implementation translates case settings into Foundation 14 case files and WSL commands. The Phase 6 physics service validates case/patch compatibility and writes initial fields and model/boundary dictionaries independently of Qt. A native solver adapter can later implement the same process/application boundary.

Phase 3 implements process execution, Phase 4 implements the first case template, and Phase 5 implements mesh import/conversion. The carried-over Phase 5.1 CAD foundation uses OCCT to import/retain CAD BREP and create display tessellation without a mesher. The renderer currently uses Qt QPainter projection; replacing this with a high-performance OpenGL pipeline is still a future visualization enhancement. Gmsh is launched only for an explicit mesh-generation action; mesh parsing remains an independent service. Broader physics configuration, monitoring and field results remain separate services.

## Project service boundary (Phase 2)

`src/core/project_store.*` is intentionally independent of Qt. It owns the `.cfdw` format, project folder creation, validation, save, autosave and recovery. `MainWindow` owns user interaction (dialogs, recent-project menu, save prompts and autosave timer) and calls this service. Keep filesystem/serialization logic out of widgets. The `.cfdw` format is documented in `docs/PROJECT_FORMAT.md`; change its version and add migration tests when its persisted schema changes.

The current metadata model is deliberately small. Later features should add typed project configuration data through the core/application service boundary rather than writing arbitrary widget state directly to project files.

## Backend execution boundary (Phase 3)

`src/backends/common/process_backend.h` defines a deliberately small `BackendCommand` / `IProcessBackend` contract. A backend advertises its name, reports whether it is running, launches an executable plus argv and working directory, and supports a termination request. It contains no Qt or WSL types, so a future in-process or native C++ solver adapter can implement it.

`WslProcessRunner` implements this contract and is the OpenFOAM-specific Qt adapter. It locates `wsl.exe`, parses `wsl.exe --list --verbose`, verifies an Ubuntu WSL2 distribution, sources the known OpenFOAM Foundation 14 bashrc, and runs the requested command through `QProcess`. The command is passed as argv elements; the shell wrapper only sources the environment, changes directory and calls `exec \"$@\"`. Output and status are emitted asynchronously.

`OpenFoamPanel` is a presentation widget that owns the runner privately; its public header exposes only UI signals and methods. General project and properties widgets remain unaware of the WSL-specific APIs.

Generic utility commands retain best-effort `wsl.exe` termination. Solver runs use a dedicated supervised WSL wrapper: it records the `foamRun` child PID in `<case>/.cfdworkbench/foamRun.pid`, waits for/reaps the child, propagates its exit code and removes the marker on exit. A separate WSL stop command validates the PID command line begins with `foamRun` or its executable path before sending SIGTERM; after an eight-second timeout the runner attempts SIGKILL. The runner captures stdout/stderr to the UI and `<case>/.cfdworkbench/foamRun.log`, and parses `Time =` lines. This mechanism has passed a local Linux wrapper smoke test, but its actual behaviour through `wsl.exe` and Foundation 14 is still a target-machine acceptance requirement.


## Case-generation service (Phase 4)

`src/backends/openfoam/case_generator.*` is a Qt-independent service that validates a typed configuration and generates a Foundation 14 laminar incompressible 2D channel case. The Qt dialog only collects settings; it does not render dictionaries. The generator owns case-file writing, the marker that protects unrelated directories, regeneration and local structural validation.

The initial supported boundary modes are velocity-inlet/pressure-outlet and pressure-driven. The service writes `blockMeshDict` but does not execute `blockMesh`; mesh execution/import and patch visualization are Phase 5. Do not treat local delimiter/header/keyword validation as a full OpenFOAM parser. Foundation 14 `foamDictionary`, `blockMesh` and `checkMesh` are the authoritative checks, with `foamRun` needed for solver execution.


## Geometry and mesh service (Phase 5)

`src/mesh/mesh_io.*` is a dependency-free data model and parser layer. It accepts ASCII Gmsh 2.2/4.x and standard ASCII OpenFOAM `constant/polyMesh` files. Mesh data stores points, Gmsh elements or polyMesh faces, cell count and boundary patches; statistics include bounds, connectivity, edge lengths and degenerate polygons. It intentionally contains no Qt or WSL types.

`MainWindow` owns the imported mesh snapshot and passes it to the central `ViewportPlaceholder` and `SimulationTreeWidget`. The viewport draws a fit-to-view isometric wireframe with `QPainter`; boundary patch selection highlights the associated edges and the Properties panel displays patch metadata. The current viewport is not VTK and does not display solution fields.

Gmsh geometry meshing is delegated to an existing Gmsh executable through `QProcess` argv. Gmsh-to-OpenFOAM conversion is delegated to Foundation 14 `gmshToFoam` through `OpenFoamPanel`, which privately owns the existing WSL process runner. `checkMesh` is invoked in the selected case using the same adapter. The mesh service itself remains backend-neutral. Local geometry checks do not replace OpenFOAM's quality checks.


## Physics configuration service (Phase 6)

`src/backends/openfoam/physics_configuration.*` is the Qt-independent configuration service used by the legacy case-based workflow. The UI collects density and dynamic viscosity and derives kinematic viscosity `nu = mu/rho`. The separate M5 3D generator writes `viscosityModel constant` and `nu` in Foundation 14 `physicalProperties`; density and dynamic viscosity remain in Workbench model metadata. The pressure field remains kinematic pressure. Model selection is laminar, RAS `kEpsilon` or RAS `kOmegaSST`. For RAS, the service derives initial/inlet turbulence values from velocity, intensity and length scale, writes the required `k`, `epsilon` or `omega` and `nut` fields, adds turbulence convection/solver entries, and uses compatible wall functions.

The dialog obtains the actual patch list from OpenFOAM `constant/polyMesh/boundary` or pre-mesh `system/blockMeshDict`, requires a role for every patch, and rejects stale, unassigned and unsupported coupled patches. It can update physical patch types for inlet/outlet/open, wall, symmetry and 2D empty roles. The service stores original files below `.cfdworkbench-backups/phase6-*` before writing replacements. It does not launch the solver. Foundation 14's `foamDictionary` and `checkMesh` remain the target-machine acceptance tests; portable C++ tests do not substitute for them.


## Solver execution service (Phase 7)

`src/backends/openfoam/solver_execution.*` is a Qt-independent preflight/parser layer. It reads the `solver`, `startFrom`, `stopAt`, `startTime` and `endTime` entries from a bounded `system/controlDict`, strips line and block comments, rejects unsafe/missing solver names and inconsistent time bounds, and creates the supported `foamRun` time-selection argv. It is intentionally not a complete OpenFOAM dictionary parser: Foundation 14 `foamDictionary` is authoritative.

`OpenFoamPanel` checks that the case contains the primary U/p fields, fvSchemes/fvSolution and OpenFOAM polyMesh boundary before launching. The user can preserve `controlDict` selection or resume with `-latestTime`. The app does not rewrite the case's dictionaries in either mode. UI process state and progress are presentation only; when the latest-time mode is selected, percentage progress remains indeterminate because the exact initial simulation time is not pre-read.

The WSL wrapper receives all user-controlled values as argv data; its fixed script sources the Foundation 14 environment, changes to the selected case, starts `foamRun`, writes its PID marker and waits. The stop helper accepts only numeric markers and verifies the current process command line before signalling it. `foamRun.log` appends captured standard output and error. No pause, arbitrary-time restart, residual monitoring, mass conservation calculation or force coefficient calculation is included in Phase 7.

## CAD and mesh separation (Phase 5.1)

`src/geometry/cad_geometry.*` is the CAD-kernel boundary. It owns STEP/IGES/BREP/STL import, native OCCT BREP retention, topology counts and display triangulation. It must not include Qt, WSL, `QProcess`, Gmsh APIs or MSH readers. The viewport receives a plain `CadGeometryModel` snapshot for display and selection.

`src/mesh/mesh_io.*` remains the independent mesh data/parser boundary for ASCII Gmsh MSH 2.2/4.x and OpenFOAM polyMesh. The UI's **Generate Gmsh Mesh** action launches the selected Gmsh executable, reads its output with `readGmsh`, and updates the mesh object. This operation is separate from **Import Geometry**. A CAD display tessellation is never treated as a CFD volume mesh. The existing native BREP is retained after display tessellation so future CAD operations do not depend on the display triangles.

The current model stores CAD source path and topology IDs in session memory only. It does not yet serialize CAD entities into `.cfdw`, and the current face IDs are not yet associated with the boundary elements generated by a mesher. Those are future geometry/meshing association features.
