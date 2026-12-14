# CFDWorkbench project-first architecture — continuation R1

## Scope of this revision

This revision continues from the December 7 uploaded source baseline and tightens the new architecture boundary. It does not replace numerical solvers or rewrite the existing single-phase, VOF or Eulerian case serializers.

## Changes

### 1. One pre-generation preparation operation

Added `CaseGenerationWorkflow::prepare()` and `CaseGenerationPreparation`.

The backend now performs the combined preflight for both the planar Gmsh-extrusion route and the regular 3D route:

- validates the prepared mesh and selected physics model;
- merges the complete case-dialog controls into the saved project simulation configuration;
- validates the normalized project setup; and
- validates enabled monitor patch selections against the project engineering boundary contract.

The GUI persists the returned project setup only after `prepare()` succeeds. Disabled monitors no longer block case generation due to stale patch selections; the selections are validated again when the monitor is enabled. The public `generate()` boundary repeats the project-settings and active-patch checks so non-GUI callers cannot bypass the same invariant.

### 2. Monitor dictionary installation moved into the common generator

`CaseGenerationRequest` now carries the normalized `ProjectSimulationSetup`. `CaseGenerationWorkflow::generate()` installs configured Foundation 14 function objects after the selected physics serializer creates the base case.

The duplicated 2D and 3D GUI monitor-assembly/write blocks have been removed. Model-aware field names and force-field choices are produced centrally for single-phase, VOF and Eulerian physics.

Monitor dictionary installation is optional and non-fatal. `CaseGenerationWorkflowResult::postProcessingWarning` reports an optional monitor failure without invalidating a solver case that was otherwise generated successfully.

### 3. Tests updated to the new architecture

Source-contract tests now assert that GUI paths call `prepare()` and `generate()` and that monitoring is owned by the backend. They no longer require obsolete GUI-side validation or dictionary-writing statements.

The executable workflow test additionally checks:

- all three physics models after 2D Gmsh extrusion;
- native polyMesh dispatch without Gmsh conversion artifacts;
- complete project settings synchronization;
- active versus stale monitor patch selections;
- single-phase, VOF and Eulerian field/force monitor setup; and
- actual installation of the monitor dictionary during common case generation.

## Validation performed

- Linux CMake build of all configured core/test targets: passed.
- CTest suite: 72/72 passed in three batches (tests 1–24, 25–48, 49–72); the long runner integration test passed in the final batch.
- Targeted `unified_case_generation_workflow_contract`: passed after the final C++ changes.
- Source delimiter sanity check of `main_window.cpp`: passed.

## Validation not performed

This environment does not provide the Windows MSVC + Qt 6.12 + VTK 9.4 GUI toolchain, OpenCASCADE development setup, or OpenFOAM Foundation 14/WSL runtime. Therefore:

- the modified Qt GUI translation unit has not been compiled here;
- the Physics/FV Solution dialogs have not been interactively launched on Windows;
- CAD meshing, `blockMesh`, `snappyHexMesh`, `gmshToFoam`, `checkMesh` and Foundation 14 solver execution have not been run end-to-end here.

The Linux build and 72 tests are evidence for the configured core and source-level integration contracts; they are not a substitute for those target-machine checks.
