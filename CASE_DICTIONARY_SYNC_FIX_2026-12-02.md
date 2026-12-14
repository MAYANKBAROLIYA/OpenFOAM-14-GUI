# CFDWorkbench — Incremental OpenFOAM Case Dictionary Synchronization

Date: 2 December 2026

## Intended workflow

A mesh-generated case is a valid case before solver dictionaries exist. Workbench now recognises a case from its mesh boundary/scaffold evidence rather than requiring `system/controlDict` to exist before configuration can begin.

The mesh-generation and rendering workflow is unchanged. This change concerns the configuration-to-native-case path.

## What changed

- **Mesh-only case detection:** Physics and Solution configuration can target a case containing `constant/polyMesh/boundary` (or an existing Workbench scaffold/mesh dictionary) even when `controlDict`, `fvSchemes`, and `fvSolution` have not yet been created.
- **First Solution Apply:** the existing project-settings writer is now reachable for that mesh-only case. Applying the relevant pages creates or updates `system/controlDict`, `system/fvSchemes`, `system/fvSolution`, and `system/decomposeParDict` when parallel setup is enabled.
- **Boundary fields:** applying boundary conditions creates/updates `0/U` and the pressure field appropriate to the case. Single-phase cases use `0/p`; marked Foundation 14 VOF cases use `0/p_rgh` with pressure dimensions in Pa. Existing field internal values and unrelated patch entries are preserved when only boundary conditions are edited.
- **Turbulence selection:** applying a fluid-model change updates `constant/momentumTransport`, any required turbulence initial fields that are missing, and the model-specific convection and linear-solver entries in `system/fvSchemes` and `system/fvSolution`. Unrelated scheme/solver entries are retained. Saved Workbench turbulence metadata is kept in sync.
- **VOF model edits:** applying Physics Model Selection to an existing Workbench VOF case incrementally updates its alpha field and patch values, phase properties, surface tension, gravity, `p_rgh` initial pressure, `maxAlphaCo`, alpha interface-compression scheme, alpha solver controls, diagnostics field reference, and VOF metadata. The existing case is not regenerated. Existing files touched by this operation are backed up first.
- **Native settings are re-read:** when the Solution editor opens for a recognised case, supported values are read from the current native dictionaries so a later GUI edit starts from the case's current settings rather than stale project metadata. Unmanaged dictionary entries remain in the native files.
- **Case-path recovery:** editors validate remembered paths and fall back to a valid case path saved in project metadata when a session path is stale.
- **Force/monitor setup:** the existing monitor Apply path is now reachable for mesh-only cases recognised by the updated case check. It writes the configured function-object/post-processing files into the active case's `system/` directory.

## Backups

The physics and dictionary writers keep timestamped backups under the active case's `.cfdworkbench-backups/` directory. VOF model edits use a `vof-model-*` backup subdirectory. Existing native files are backed up before replacement.

## Scope and validation

- No free-surface-height initialization changes were made; region/box initialization remains as before.
- No mesh-generation or viewport-rendering implementation files were changed.
- Linux Release core build completed successfully with `CFDWORKBENCH_BUILD_GUI=OFF`.
- All 69 registered CTest tests passed on the final core source state.
- The Qt desktop GUI was not compiled in this environment, and no Windows build or live OpenFOAM solver run was performed. Those require validation on the target Windows/WSL installation.

## Files changed

- `src/app/main_window.cpp`
- `src/backends/openfoam/physics_configuration.cpp`
- `src/backends/openfoam/vof_case_generator.cpp`
- `src/backends/openfoam/vof_case_generator.h`
- `src/ui/physics_setup_dialog.cpp`
- `tests/milestone7_physics_scope_routing_test.py`
- `tests/multiphase_vof_tests.cpp`
- `tests/openfoam_project_settings_tests.cpp`
- `tests/physics_configuration_tests.cpp`

This patch does not change solver discretization defaults or introduce new turbulence-model recommendations; it makes the selected GUI settings persist into the active native case.
