# Phase 1 — Main application interface

**Project:** CFD Workbench
**Checkpoint:** Phase 01 / `0.2.0`
**Date:** 2026-11-21

## Objective

Create the initial Qt Widgets workbench shell without starting project persistence, OpenFOAM execution, meshing, physics setup, solver execution or result visualization.

## Delivered

### Main window and navigation

- Resizable `QMainWindow` sized for a desktop engineering workspace.
- File, Edit, View, Geometry, Mesh, Physics, Materials, Boundary Conditions, Solution, Results, Tools and Help menus.
- Top toolbar with New/Open/Save, Import Geometry, Generate Mesh, Setup, Run, Stop and Results actions.
- Phase-specific actions that are not implemented yet write a clear explanation to the Console and status bar.
- About dialog and application status bar with backend connection state.

### Workbench panels

- Left Simulation Tree containing Geometry, Mesh, Physics, Solution, Run Calculation and Results branches.
- Central custom-painted viewport placeholder with drafting grid, wireframe model glyph, coordinate triad and clear Phase 9 label.
- Right Properties panel that updates its title, description and placeholder properties as tree items are selected.
- Bottom tabified docks: Console, Solver Output, Residuals, Force Monitoring, Mass Balance and Simulation Progress.
- All eight docks are closable, movable and floatable and can be shown/hidden from the View menu.
- Reset Window Layout command.

### Preferences and state

- Preferences dialog with System/Light/Dark interface theme choice.
- Restore window layout on startup setting.
- Persisted main-window geometry and dock/tool-bar layout using `QSettings` and `QMainWindow::saveState()` / `restoreState()` with state version 1.
- Stable object names for docks and toolbar, required by Qt's save/restore layout mechanism.

### Tests

- Extended `--self-test` UI contract checks: required menus, central viewport, toolbar, simulation tree, properties panel, all eight docks, dockability flags and assignment to dock areas.
- Layout save/restore round-trip check: move Properties dock, restore a saved state and verify its original dock area.
- Main-window geometry save/restore round-trip check.
- Portable C++ core contract test.
- Python source-structure test for the declared Phase 1 UI elements and configuration hooks.
- Windows PowerShell verification helper to build/test Debug and Release, deploy Qt runtime dependencies, and optionally launch the Debug application.

## Verification in this execution environment

This runtime is Linux x86-64 and has CMake 3.31.6, Ninja 1.12.1 and GNU C++ 14.2.0. It does not contain the Qt C++ SDK or MSVC. The GUI target is deliberately Windows/MSVC-only, so the actual Qt target cannot be compiled or launched here.

| Check | Result | Evidence |
|---|---|---|
| CMake preset listing / JSON parse | Passed | CMake preset parser and Python JSON parser |
| Phase 1 source/UI structure contract | Passed | `tests/phase1_structure_test.py` |
| Linux Debug core configure/build | Passed | `linux-core-validation` preset |
| Linux Debug CTest | Passed | 2/2 tests |
| Linux Release core configure/build | Passed | `linux-core-release` preset |
| Linux Release CTest | Passed | 2/2 tests |
| Git Phase 1 checkpoint | Created | `v0.2.0-phase1` tag |
| Windows MSVC 2022 Qt GUI compile | Not run here | Requires Windows + MSVC v143 + Qt 6.12 MSVC kit |
| Qt Widgets startup smoke test | Not run here | Requires Windows Qt runtime; part of Windows CTest |
| Real interactive docking/undocking | Not run here | Must be visually exercised on the Windows desktop |

## Acceptance status

**Phase 1 source implementation: delivered.**
**Portable Debug and Release checks: passed.**
**Windows/Qt GUI build and runtime acceptance: pending.**

Do not mark the Windows acceptance test as passed until `scripts/verify-phase1.ps1` successfully builds and tests both configurations on the target Windows installation, and the user manually confirms that panels can be docked, floated, resized, hidden and restored.

## Scope not implemented in Phase 1

- Project creation, project save/load, recent project history and autosave (Phase 2).
- WSL/OpenFOAM detection, process launch and output capture (Phase 3).
- OpenFOAM case generation (Phase 4).
- Geometry/mesh import, Gmsh integration and patch selection (Phase 5).
- Physical models and boundary-condition configuration (Phase 6).
- Solver process control (Phase 7).
- Live residual, force and mass-balance monitoring (Phase 8).
- Embedded VTK visualization (Phase 9).
- Result animation and export (Phase 10).

## Next phase

Implement Phase 2 project management behind this UI. Preserve the established dock layout and the UI component boundaries; do not replace the Phase 1 main window.
