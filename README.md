## Development and AI Assistance

This project was developed through an AI-assisted
engineering software prototyping process.

Most of the application architecture and code
implementation were generated with AI tools.
My involvement focused on defining engineering
requirements and workflows, making design decisions,
directing iterative development, testing builds,
investigating issues and reviewing functionality.

This is a development prototype, not a validated
commercial CFD solver. OpenFOAM Foundation 14
provides the underlying numerical simulation engine.

# CFD Workbench

**CFD Workbench 0.8.0** is a Windows desktop frontend for preparing, running and reviewing computational-fluid-dynamics cases using **OpenFOAM Foundation 14** through **WSL2 / Ubuntu 24.04**.

The application brings project management, CAD and mesh inspection, case generation, physics and solution setup, solver execution, monitoring and results viewing into one workspace. OpenFOAM remains the numerical solver; CFD Workbench does not replace or independently validate the underlying CFD algorithms.

> **Development release:** this is an engineering workbench under active development. Read the [User Manual](docs/USER_MANUAL.md), especially the known limitations and the separate-case rule, before running simulations.

## Features

- Windows Qt desktop workbench with project save/reopen, Simulation Tree, central geometry/results workspace, properties and monitoring panels.
- CAD import and geometry inspection for STEP, IGES, BREP and STL through the bundled OpenCASCADE build.
- Gmsh mesh generation/import, MSH 2.2/4.x (including ASCII MSH 4.1) handling, physical-group inspection and OpenFOAM mesh conversion.
- Ship-specific CAD meshing workspace generation through **ShipMesher (Beta)**.
- Foundation 14 case generation and configuration for supported single-phase incompressible, VOF and Eulerian workflows.
- WSL2 solver execution through `foamRun`, live output, stop control and case-based monitoring.
- Embedded OpenFOAM result viewing, quantitative post-processing and reporting.

## Feature maturity

| Feature | Status | Important note |
|---|---|---|
| ShipMesher | **Beta** | Preliminary ship-specific mesh preparation; inspect and validate the generated mesh. It does not create a complete solver-ready CFD case by itself. |
| Vectors | **Beta** | Experimental velocity-vector rendering. Do not treat the display as validated quantitative post-processing. |
| Streamlines | **Beta** | Experimental streamline rendering with limited seed placement support. Check against the velocity field and an independent viewer. |
| Core case generation and solver workflow | Development | Requires correct user inputs and OpenFOAM validation; a successful GUI action is not proof of physical accuracy. |

## Before using the application

The ready-to-run Windows package requires:

- Windows 10 or Windows 11, 64-bit.
- A complete CFD Workbench package folder. Do not copy or distribute only `CFDWorkbench.exe`; Qt, VTK and OpenCASCADE runtime DLLs and Qt platform plugins are also required.
- WSL2 with Ubuntu 24.04.
- OpenFOAM **Foundation 14** installed in Ubuntu and available from `/opt/openfoam14/etc/bashrc`, with `foamRun` available after sourcing that file.
- Gmsh for workflows that generate a mesh from CAD or a `.geo` script. The GUI can use a `gmsh` executable found on `PATH` or one selected in the meshing dialog.
- For ShipMesher only: 64-bit CPython 3.10–3.13 and the bundled Python dependencies. Run `tools/ShipMesher/setup_python.ps1` once from PowerShell.

See [Installation and prerequisites](docs/USER_MANUAL.md#1-installation-and-prerequisites) for setup and verification commands.

## Download and run

Download the Windows x64 package from the project's GitHub Releases page (when published), extract the **entire** package folder, and launch `CFDWorkbench.exe`. Keep the folder structure intact. Then follow the [User Manual](docs/USER_MANUAL.md) from first launch through post-processing.

The source repository and the packaged Windows application are separate deliverables. The executable package is produced on Windows using the supplied packaging script; see [Build and release](docs/BUILD_AND_RELEASE.md).

## Documentation

- [Complete User Manual](docs/USER_MANUAL.md) — prerequisites, first launch, geometry, meshing, physics, case generation, simulation, monitoring, results and troubleshooting.
- [Build and Release Guide](docs/BUILD_AND_RELEASE.md) — MSVC/Qt/VTK/OpenCASCADE build and Windows package creation.
- [ShipMesher technical guide](tools/ShipMesher/README.md) — ShipMesher inputs, file outputs, Python setup, CLI and engineering limits.
- [Architecture](docs/ARCHITECTURE.md) — source structure and component boundaries.
- [OpenFOAM integration](docs/OPENFOAM_INTEGRATION.md) — WSL and OpenFOAM backend details.
- [OpenFOAM solver execution](docs/OPENFOAM_SOLVER_EXECUTION.md) — run, stop, restart and log behaviour.
- [Foundation 14 physics configuration](docs/OPENFOAM_PHYSICS_CONFIGURATION.md) — materials, models and boundary conditions.

## Critical simulation-management limitation

CFD Workbench does **not** currently create an independent results folder or run ID for each simulation. OpenFOAM writes numeric time directories and `postProcessing` data into the selected case. Re-running the same case with different settings can overwrite matching time directories, leave older directories beside newer results, or otherwise make the result history ambiguous. The application does not automatically separate those runs.

**Use a separate case directory for every independent simulation configuration.** This includes changes to timestep, schemes, mesh, turbulence model, boundary conditions, physics model or other solver settings. Do not use one case directory to compare independent configurations. The complete procedure is in [Running simulations safely](docs/USER_MANUAL.md#10-running-simulations-safely).

## Known limitations

- ShipMesher is Beta. Its supported STEP input represents the fluid domain with outer-box faces and internal hull faces; a plain hull-only STEP is not supported by this version. Only the first STEP solid is processed. Geometry healing/merging of duplicate solids is not performed automatically.
- ShipMesher creates a **mesh-preparation workspace**, not a complete solver-ready case. Run the mesh utilities, review `checkMesh`, then configure Physics and Solution and generate the final OpenFOAM case.
- ShipMesher's geometry, domain and mesh-preset inputs are not a live editor for an existing workspace. After generation, adjust the native files in the case directory where needed; the manual explains which files to inspect.
- The Gmsh GUI does not expose a complete boundary-layer/inflation workflow. Local mesh checks are preliminary; OpenFOAM Foundation 14 `checkMesh` is mandatory.
- Vectors and Streamlines are Beta visualisation tools. Streamline seeds are limited and may not represent arbitrary inlet directions or complex flow configurations.
- Live monitoring reads solver output and available `postProcessing` tables. Missing force, flow-rate or other function-object output is not fabricated; configure the appropriate OpenFOAM function objects when needed.
- The application does not currently preserve multiple independent simulation runs in isolated per-run output directories.
- A generated case passing structural checks or `checkMesh` does not establish mesh independence, convergence, conservation, or physical accuracy. Perform suitable verification and validation for the engineering problem.

## Source build and validation status

The Windows GUI target is designed for **MSVC 2022 x64**, **Qt 6.12**, a Qt 6-enabled **VTK 9.2+** C++ SDK (the project's configured target is VTK 9.4), and the OpenCASCADE C++ SDK. The portable C++ core can be built on Linux with the GUI disabled. These are different validation targets: a Linux core test pass does not prove that the Windows GUI package launches or that OpenFOAM runs correctly on the target workstation.

Use the exact validation commands and acceptance boundaries in [Build and Release](docs/BUILD_AND_RELEASE.md). Do not treat historical milestone test counts elsewhere in the repository as a test result for a later source edit.

## License

No license file is included in this source baseline. Add a license only after the project owner has selected the terms under which the source and bundled components may be redistributed. Third-party components remain subject to their respective licenses.
