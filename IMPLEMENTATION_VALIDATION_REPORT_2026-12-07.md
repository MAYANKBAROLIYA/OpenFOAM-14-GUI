# CFDWorkbench project-first unified architecture — implementation and validation

## Baseline

Implemented against the user-supplied `benchmarks(20261207-111114).zip`. This package is not based on the earlier M17.3 assistant-generated archive.

## Architecture changes

- Added `CaseGenerationWorkflow` as the common backend validation and dispatch boundary for single-phase incompressible, VOF and Eulerian cases.
- The workflow accepts a prepared 3D `mesh::MeshData` object and a common case configuration. It dispatches to the existing Foundation 14 model serializers only after common validation succeeds.
- Gmsh and native OpenFOAM `polyMesh` are source adapters to that common request. Gmsh source preservation and the post-generation `gmshToFoam` helper are retained; native polyMesh is copied directly into `constant/polyMesh` and does not create Gmsh conversion artifacts.
- Preserved the Gmsh-specific 2D-to-3D extrusion operation before case generation. The generated Gmsh case is then converted through the existing Gmsh-to-OpenFOAM/checkMesh workflow.
- Preserved CAD/ShipMesher mesh preparation as a distinct workspace. The workspace is not recorded as the active simulation case and does not receive solver dictionaries or initial fields. Its resulting polyMesh is imported and then uses the common physics/case-generation flow.
- Removed the blank-scaffold-versus-Gmsh choice from the primary Generate OpenFOAM Case path. Legacy manually created scaffold APIs and promotion support remain for backward compatibility, but are not used by the normal generation command.
- Project-level physics, engineering, numerical, solution, runtime, monitoring and parallel settings are collected before generation. Project settings are not continuously synchronized to OpenFOAM dictionaries.
- Native OpenFOAM case directories remain editable and become authoritative after generation. Re-generation is explicit and warns that generated dictionaries/fields may be replaced.
- Added independent project metadata caches for VOF and Eulerian configuration. `multiphase_model_setup` remains a legacy active-model mirror so older v1 projects can still be opened. Switching physics models no longer needs to discard the other model's saved phase configuration.
- Added explanatory comments to the new service and its mesh-source/physics-model boundaries, and added architecture documentation in `ARCHITECTURE_PROJECT_FIRST_CASE_WORKFLOW.md`.
- Preserved numerical solver implementation, mesh preparation algorithms, existing model-specific OpenFOAM serializers, native directory editing, monitoring, visualization and post-processing paths. No SIMPLE/PISO/PIMPLE or VOF/Eulerian solver algorithm was rewritten as part of this change.

## Regression coverage

The `unified_case_generation_workflow_contract` verifies:

- single-phase generation from Gmsh and native OpenFOAM polyMesh;
- VOF generation from Gmsh and native OpenFOAM polyMesh;
- Eulerian generation from Gmsh and native OpenFOAM polyMesh;
- native polyMesh copied directly with no Gmsh conversion artifacts;
- Gmsh cases retain the source MSH and conversion helper;
- an unsupported physics model is rejected rather than silently falling back to single-phase.

Project persistence tests verify that VOF and Eulerian settings both survive save/reopen independently. Structural checks cover the single Generate OpenFOAM Case route, the Gmsh 2D extrusion/conversion stages, CAD/ShipMesher workspace separation, native case authority, and the FV Solution editor's scrollable layout.

## Validation performed

- Linux CMake configure: GUI disabled, testing enabled, Debug build.
- Linux core build: passed, including a rebuild after the final project metadata and multiphase cache changes.
- Targeted CTest: 4/4 passed for core persistence, unified generation, 3D generator and VOF configuration.
- Full CTest suite: all 72 tests passed in batches. Tests 1–71 passed in three batches; test 72 (`milestone10_runner_mock_integration`) passed when isolated (20.04 s). The 61–72 combined command exceeded the execution window while waiting for test 72, so the final test was run separately rather than counted as a pass from that timed-out batch.
- Source-structure checks: project-first workflow, case-flow architecture, and multiphase GUI integration passed.
- ZIP integrity: checked with `unzip -t` after packaging.

## Not validated in this environment

- Windows MSVC 2022 + Qt 6.12 + VTK 9.4 compilation and interactive GUI execution. This host has no Qt 6 Widgets development package, and the Linux validation build explicitly disabled the GUI.
- Windows FV Solution dialog visual acceptance at different display scaling factors. The source retains the responsive screen sizing and scrollable editor structure, but visual confirmation requires the Windows GUI build.
- Native CAD import using OpenCASCADE. CMake reported that OpenCASCADE was unavailable on this host, so that optional backend was not compiled here.
- OpenFOAM Foundation 14 / WSL runtime validation. No actual `gmshToFoam`, `blockMesh`, `snappyHexMesh`, `checkMesh`, `foamRun` or solver execution was performed.

The passing Linux tests validate the compiled core and the structural GUI integration contracts; they are not a substitute for Windows GUI acceptance or a real Foundation 14 case run.
