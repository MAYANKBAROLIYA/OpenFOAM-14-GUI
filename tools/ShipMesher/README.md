# ShipMesher (Beta) — CFD Workbench integration

ShipMesher is a preliminary ship-specific **direct snappyHexMesh mesh-workspace generator** bundled with CFD Workbench. Its GUI entry is **Mesh → Create CAD Mesh Workspace (ShipMesher — Beta)…**.

> **Beta status:** generation of geometry and mesh dictionaries is available, but the workflow is not a validated general-purpose ship mesher. Review the geometry, generated dictionaries, mesh and full OpenFOAM `checkMesh` output before using the mesh for CFD. The generator does not execute OpenFOAM when launched from the GUI and does not create the final solver-ready physics case.

For the complete start-to-finish workflow, including the transition from a ShipMesher workspace to a final OpenFOAM solver case, see the [CFD Workbench User Manual](../../docs/USER_MANUAL.md#5-generate-a-ship-mesh-with-shipmesher-beta).

## Input requirements

- The STEP model is expected to represent the **fluid-domain solid**, including its outer-box faces and internal hull faces. A plain hull-only STEP is not supported by this version.
- Only the first STEP solid is processed. Coincident duplicate solids are not automatically merged or healed.
- The current half-domain setup expects the open hull edge to coincide with the configured Y-min symmetry plane.
- Geometry scale must be converted to metres correctly.
- Coarse/medium/fine presets are initial settings, not grid-independence or ITTC acceptance criteria.

## Python requirements and setup

ShipMesher uses an isolated **64-bit CPython 3.10, 3.11, 3.12 or 3.13** environment. Run this once from PowerShell:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\ShipMesher\setup_python.ps1
```

The script chooses an already installed compatible interpreter, creates/repairs the managed virtual environment at `%LOCALAPPDATA%\CFDWorkbench\ShipMesher\venv`, and installs the packages in `requirements.txt`. It does not install Python itself or modify system Python. Use `py -0p` to list launcher-managed Python installations.

## GUI workflow

1. Open/create a CFD Workbench project.
2. Select **Mesh → Create CAD Mesh Workspace (ShipMesher — Beta)…**.
3. Select the fluid-domain STEP file and a new output workspace directory.
4. Confirm the Python executable, STEP scale, domain X/Y/Z bounds, waterline Z, refinement preset and optional hull prism-layer inputs.
5. Generate the workspace. The GUI launches `main.py` asynchronously and displays JSON progress and stderr in the Workbench console.
6. Run `blockMesh`, run `surfaceFeatureExtract` only when a valid dictionary and workflow require it, run `snappyHexMesh`, then run `checkMesh`.
7. Inspect the full mesh and quality report. The resulting mesh is imported into the Workbench viewport after successful completion.
8. Configure Physics and Solution in the project and use **Solution → Generate OpenFOAM Case…** to create the final solver case. The ShipMesher mesh workspace and final solver case are separate directories.

## Generated workspace files

```text
<workspace>/
├── Allrun
├── constant/triSurface/hull.stl
├── geometry_report.json
├── meshgen_config.json
├── meshgen_report.json
└── system/
    ├── blockMeshDict
    └── snappyHexMeshDict
```

CFD Workbench adds the standard mesh-workspace folders and baseline case files used by the common project workflow, but this does not make the directory a complete solver case. Physics-specific fields and dictionaries are created later by the final case-generation workflow.

## Editing after generation

The GUI does not provide a live editor for the ShipMesher geometry/domain/refinement inputs after a workspace has been generated. To tune the existing mesh workspace:

- edit `system/blockMeshDict` for the background mesh;
- edit `system/snappyHexMeshDict` for castellated mesh, snapping, refinement and layers;
- inspect `constant/triSurface/hull.stl` and `geometry_report.json` for the prepared hull surface;
- edit the relevant native files directly, then rerun the required mesh utilities in order.

`meshgen_config.json` records the input configuration, but editing it does not automatically regenerate the OpenFOAM dictionaries. Changes to the STEP source, scale, domain or generator-level inputs should normally be made by generating a separate workspace and comparing the result.

## Engineering limitations

- The generator creates `blockMeshDict`, hull STL and `snappyHexMeshDict`; the GUI sets `run_openfoam` to false. It does not run OpenFOAM during workspace generation.
- The generated outer `side`, `bottom` and `top` patches are `wall` polyPatches. Field boundary conditions are separate: current Engineering Model defaults use no-slip velocity on `side` and `hull`, and slip on `top` and `bottom`; pressure handling must be checked in the final field files.
- The generated workspace does not contain a validated solver-ready set of physics fields, phase fields or all solver-specific dictionaries.
- The hull surface is intentionally open at the half-domain symmetry cut on Y-min; that plane is configured as `symmetryPlane`.
- Domain-clearance checks are advisory. Perform domain sensitivity studies and mesh refinement/independence studies.
- Prism layers and local refinement must be inspected on the actual mesh. Poor geometry or insufficient local spacing can cause snappyHexMesh failures.
- The Python unit tests cover geometry/configuration and dictionary generation; they do not replace Foundation 14 `blockMesh`, `surfaceCheck`, `snappyHexMesh` or `checkMesh` execution.

## CLI

Generate dictionaries without running OpenFOAM:

```powershell
python .\tools\ShipMesher\main.py `
  --config .\tools\ShipMesher\configs\current_ship.json `
  --output-dir D:\CFD\ShipWorkspace `
  --json-events
```

From an initialized OpenFOAM Foundation 14 shell, `Allrun` in the generated workspace runs the scripted meshing pipeline. Inspect each log and run/check `checkMesh` before using the mesh.

## Tests

From the repository root:

```powershell
Push-Location .\tools\ShipMesher
python -m pytest -q tests
Pop-Location
```

See `benchmarks/benchmark_report.md` for the original generator benchmark and its limits.
