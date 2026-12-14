# Project-first, mesh-source-independent OpenFOAM workflow

## Architectural intent

CFDWorkbench now treats geometry/mesh preparation and CFD case configuration as separate activities. CAD, Gmsh and native OpenFOAM meshes are allowed to have different preparation operations, but they must converge before solver-case generation.

The key contract is:

> A prepared three-dimensional mesh plus one saved project configuration produces one native OpenFOAM simulation case, regardless of where the mesh originated.

This is deliberately not an attempt to make Gmsh, blockMesh, snappyHexMesh and native polyMesh use identical mesh-generation code. Their file formats, topology and command-line utilities are different. They are source adapters whose outputs satisfy a common prepared-mesh contract.

## Lifecycle

1. **Create/open project.** Project metadata stores project assets and pre-generation CFD configuration.
2. **Prepare geometry and mesh.** Use CAD import/meshing, Gmsh import/meshing, or the OpenFOAM mesh tools. The viewport and mesh inspection remain independent from the simulation model.
3. **Complete source-specific mesh preparation.**
   - Gmsh planar mesh: save and validate the extrusion settings, create the 3D MSH mesh, and retain the source relationship.
   - Gmsh 3D mesh: validate the imported volume topology and physical groups.
   - CAD/ShipMesher: create a meshing-only workspace, then execute `blockMesh`, optional `surfaceFeatureExtract`, `snappyHexMesh`, and `checkMesh` as appropriate. Import the resulting native polyMesh.
   - Existing OpenFOAM mesh: import its native `constant/polyMesh` directly.
4. **Configure the project.** Save the selected physics model, mesh-bound engineering model, phases/materials, turbulence intent, patch and initial conditions, numerical schemes, solution controls, runtime, monitoring and parallel settings in project metadata. These dialogs do not create or update solver dictionaries.
5. **Generate OpenFOAM Case.** Validate the prepared mesh and the entire project configuration, then call the shared `CaseGenerationWorkflow` service. The service dispatches to a model-specific serializer for single-phase incompressible, VOF or Eulerian physics.
6. **Complete mesh conversion where required.** Gmsh-backed cases retain their source MSH and conversion helper. Run the Gmsh-to-OpenFOAM conversion and `checkMesh`. Native polyMesh cases already contain `constant/polyMesh`, so they do not require `gmshToFoam`.
7. **Run and post-process.** The generated case is a normal editable OpenFOAM case. Existing run/monitor/results and ParaView workflows remain separate from generation.

## Important components and responsibilities

### Mesh-source preparation

`MainWindow` keeps user interactions and invokes the appropriate meshing/import utility. Source-specific preparation must finish before the common case workflow is called. The 2D Gmsh extrusion remains a Gmsh-specific preparation step; it is not part of physics selection.

The CAD/ShipMesher output is registered as `ProjectMetadata::mesh_workspace`, never as `active_case` or `physics_case`. `OpenFoamCaseScaffoldGenerator::initializeMeshPreparationWorkspace` creates only the directories and minimum `system/controlDict` required by OpenFOAM mesh utilities. It must not create `fvSchemes`, `fvSolution`, `decomposeParDict`, simulation fields, material dictionaries or turbulence dictionaries.

### Project configuration

`ProjectMetadata::engineering_model`, `physics_model` and `simulation_setup` are pre-generation intent. VOF and Eulerian have separate optional serialized caches (`vof_model_setup` and `eulerian_model_setup`) so switching the selector does not destroy the inactive model's settings. The older `multiphase_model_setup` key is retained as a compatibility mirror and as a fallback when reading older v1 projects whose embedded model matches the selected model. All model state is serialized and validated before case generation. Mesh-bound engineering settings carry a mesh signature so boundary/region assignments can be reviewed when the mesh changes.

### Common case-generation boundary

`CaseGenerationRequest` is the backend request for case generation. It carries:

- the common `ThreeDCaseConfiguration` (case path/name, mesh source, material/engineering model, schemes, solution and runtime controls);
- the selected `PhysicsModelKind`;
- the model-specific multiphase configuration;
- the Eulerian reference pressure; and
- the normalized project simulation settings used for optional post-processing installation.

`CaseGenerationWorkflow::prepare` is the single pre-generation boundary. It validates the prepared mesh and selected physics model, merges all case-dialog controls back into `ProjectSimulationSetup`, validates the normalized project settings, and checks monitor patch references against the current engineering patch contract. It returns a `CaseGenerationPreparation`; the GUI persists the returned settings only when the result is valid. Disabled monitors do not block generation because of stale patch selections, but those selections are checked again when the monitor is enabled.

`CaseGenerationWorkflow::generate` is the single case-generation and optional monitor-installation boundary. It independently rechecks project settings and active monitor patches so a future caller cannot bypass `prepare()`, calls the existing serializer for the selected physics model, and then installs the project-configured Foundation 14 function objects. Function-object installation is non-fatal: a monitor-write error is returned as `postProcessingWarning` without invalidating an otherwise generated solver case. The 2D Gmsh and 3D/native-polyMesh GUI branches therefore differ only in source-specific mesh preparation, display messages and project UI updates—not in settings synchronization, solver dispatch or monitor dictionary generation.

The serializers remain separate because incompressible, VOF and Eulerian cases have genuinely different OpenFOAM fields and dictionaries. The GUI should not duplicate those differences or decide which generator is called. The same request shape is used for imported Gmsh meshes and native OpenFOAM polyMesh meshes; mesh-source-specific conversion is determined by the prepared mesh format, not by the selected physics model.

### Native case authority after generation

After successful generation, the generated native case is the source of truth. The Native OpenFOAM Directories browser/editor remains available for complete control over native dictionaries and fields. The project configuration dialogs do not automatically re-serialize over manually edited native files. Re-generation is an explicit operation and warns that generated entries may be rebuilt. The Generate OpenFOAM Case command no longer offers the old blank-scaffold-versus-Gmsh fork. The separate legacy scaffold promotion code remains only for existing manually created scaffold projects; it is not part of the normal project-first generation path.

### Project identity

`active_case` and `physics_case` identify a generated or externally selected simulation case. `mesh_workspace` identifies only a mesh-production workspace. They must not be interchanged. A standalone imported Gmsh mesh or polyMesh is stored as `mesh_asset` and does not inherit unrelated case identity.

## Adding a new mesh source

1. Implement import/mesh preparation in a source-specific adapter.
2. Make the adapter return a complete `mesh::MeshData` object with dimensionality, cells/faces, named patches and a valid source path.
3. Preserve the source file or workspace as appropriate for conversion/reproduction.
4. Add adapter tests for topology, patch mapping and conversion requirements.
5. Pass the prepared mesh into `CaseGenerationWorkflow`; do not add a second physics or case-generation path to `MainWindow`.

## Adding a new physics model

1. Add model data to the project-level physics configuration, with versioned serialization and validation.
2. Implement a model-specific OpenFOAM case serializer/generator.
3. Add validation and generation dispatch to `CaseGenerationWorkflow`.
4. Add executable contract tests that generate and structurally validate the model on both Gmsh and native polyMesh inputs where supported.
5. Verify the selected model never falls through to the single-phase serializer.

## Regression coverage

`unified_case_generation_workflow_contract` exercises the common workflow with single-phase, VOF and Eulerian cases on Gmsh, 2D-extruded Gmsh and native polyMesh inputs. It verifies native mesh copying, Gmsh conversion-helper preservation, correct model markers, generated fields, project-setting synchronization, active/stale monitor-patch validation, and installation of phase-aware function-object dictionaries by the common backend. `case_flow_architecture_structure` and the other architecture source contracts check that the GUI delegates to `prepare()` and `generate()`, rather than owning duplicate validation/monitor pipelines. `blank_case_scaffold_contract` retains tests for the legacy scaffold APIs; it does not authorize the Generate OpenFOAM Case command to create an unrelated empty solver scaffold.

## Compatibility and validation boundaries

Project metadata additions are optional keys in the existing v1 project format, so older project files without `mesh_workspace`, `vof_model_setup` or `eulerian_model_setup` remain readable. Existing model-specific case generators remain the serializers rather than being replaced by a new numerical implementation.

The Linux core build and CTest suite validate the backend, project persistence, source adapters, structural case output and source-level GUI integration contracts. They do not replace the Windows MSVC/Qt/VTK GUI build, visual dialog acceptance, or an actual OpenFOAM Foundation 14/WSL runtime test.
