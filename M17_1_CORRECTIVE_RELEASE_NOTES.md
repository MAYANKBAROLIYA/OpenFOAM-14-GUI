# CFD Workbench 0.8.0 — M17.1 corrective source release

## Delivery status

This is a **full source-tree archive** based on the supplied M17 source ZIP. It is not a prebuilt Windows executable. It is intended to be extracted directly into the existing `C:\\CFDWorkbenchM17` project root, preserving the archive's relative paths.

## Corrective changes

### 1. Live outputs from staged WSL runs

- Foundation 14 cases whose physical Windows/WSL path contains whitespace are staged into `/tmp/cfdw-m6-run.*` before `foamRun` starts.
- M17 copied the staged result data back only after the solver exited. That made the Workbench's live readers scan an unchanged original project directory while the solver wrote to the staging directory.
- M17.1 starts a live synchronizer for staged runs. It atomically mirrors OpenFOAM `.dat` files under `postProcessing/` into the original case while the solver is still active.
- Numeric result-time directories are published only after their file fingerprints remain stable across two polling passes and a complete `U` plus `p`/`p_rgh` field set is present. The GUI therefore reads a completed snapshot, not a partially written directory.
- Final copy-back and staged-run failure-dictionary preservation remain in place.
- Added `scripts/test-wsl-solver-live-sync.py`, which executes the actual production Bash wrapper with a fake long-running `foamRun` in a path containing spaces and verifies that coefficient rows and a complete field time directory appear in the original case before the fake solver exits.

### 2. Animation transport and live-follow behaviour

- The Previous/Play/Pause/Next controls are reparented from Data Reports into the Animation workspace. Their enabled-state updater previously relied on child lookup after that reparenting, so it could no longer reach the actual buttons.
- The widget now retains the actual button pointers and updates those controls directly; existing button signals continue to drive the shared ResultsViewport time selector.
- The Animation workspace remains accessible while the solver runs.
- During a solver run, manual playback controls are paused and the ResultsViewport follows the latest complete, published OpenFOAM time snapshot. It does not open a time folder while its `U` and `p`/`p_rgh` fields are still being written.
- After the solver stops, Play/Pause/Previous/Next and the slider are available for the saved transient time sequence.

**Write-frequency note:** live field animation follows completed OpenFOAM *written* time directories, not every internal solver iteration. `writeInterval` / `writeControl` in `system/controlDict` determine how often new fields are available to display. Cd/Cl/Cm tables are mirrored when OpenFOAM writes/updates their `.dat` files.

### 3. Foundation 14 post-processing dictionary

- Removed the standalone `cfdwReadFields { type readFields; ... }` entry from generated `foamPostProcess -dict` dictionaries and bundled M10 examples.
- The selected Foundation 14 function objects keep their own `fields` lists; field requirements are associated with the relevant probes/sampling/field-value objects.
- Legacy Workbench-owned `cfdwReadFields` blocks are stripped when updating an existing live function-object dictionary.
- Updated the M9 report and handoff so future configuration does not reintroduce this incompatible entry.

### 4. Independent project-level configuration editors

- Corrected the pre-case Simulation Tree route: `fvSchemes` now opens the focused `fvSchemes` page, not the Monitor page.
- `fvSolution` / project Solution controls open the focused Solution page; Monitor Manager, Reference Values and project monitor setup open the focused Monitor page.
- Focused dialogs remove unrelated tabs while retaining the already-loaded project setup values for serialization.
- Applying/saving one focused page saves the project setup without forcing the user through unrelated editor pages. Only Monitor/combined setup synchronizes function-object definitions into an existing case.
- Case generation continues to read the serialized project setup and writes the configured dictionaries.

### 5. CAD / mesh viewport orientation

- Added one-click Isometric, Front, Back, Left, Right, Top and Bottom camera presets to the Geometry/Mesh viewport.
- The presets are also available in the viewport context menu.
- The camera selector is labelled with its Cartesian viewing direction; the viewport's XYZ orientation triad remains visible.

## Portable verification completed

Environment: Linux, GCC 14.2, Release, GUI disabled (`CFDWORKBENCH_BUILD_GUI=OFF`).

- Release portable C++ core configure/build: **passed**.
- CTest suite: **52/52 passed**, run in three bounded index batches (20 + 20 + 12).
- Focused regression set: **10/10 passed**, including project-editor routing, animation/live-result structure, Foundation 14 post-processing contract, WSL wrapper syntax and live synchronization.
- Actual production Bash wrapper syntax check: **passed**.
- Actual production Bash wrapper live-sync simulation with fake long-running solver on a spaced path: **passed**.
- Python structure scripts byte-compiled.

The live-sync test is a wrapper integration simulation using a fake solver. It is not a real OpenFOAM solver validation.

## Not validated in this environment

- Native Windows MSVC 2022 + Qt 6.12 + VTK 9.4.2 + OpenCASCADE 7.9.3 GUI build/startup.
- Actual GUI clicking/visual confirmation of the Animation transport controls or camera presets.
- A real WSL2 Ubuntu 24.04 / OpenFOAM Foundation 14 cylinder run producing live Cd/Cl/Cm.
- Real Foundation 14 `foamPostProcess` execution.
- Numerical correctness of force coefficients or physical CFD benchmark values.

Therefore this is a **portable-tested corrective source release**, not a Windows/WSL-validated executable release. Use the target-machine acceptance checklist in `M17_1_NEXT_VALIDATION_HANDOFF.md` after building on Windows.
