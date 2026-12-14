# Phase 2 — Project management completion report

**Version:** `0.3.0`
**Checkpoint tag:** `v0.3.0-phase2`
**Scope:** Create, open, save, project directory structure, configuration persistence, recent projects, autosave/recovery and missing-file handling.

## Implemented

### Project persistence core

- Added a Qt-independent `ProjectStore` in `src/core/project_store.h/.cpp`.
- Added a versioned UTF-8 `.cfdw` configuration format (`format_version=1`).
- Project creation creates `project.cfdw` and the `geometry`, `mesh`, `case`, `results`, `logs` and `autosave` directories.
- Project names are checked for Windows-invalid characters, reserved device names, empty names, trailing periods/spaces and excessive length.
- Existing project directories are never overwritten.
- Save uses a temporary file and replacement operation; the Windows path uses `MoveFileExW` with replace-existing/write-through flags.
- Open validates required metadata and directory definitions. A missing standard folder is recreated with a warning. Missing, malformed, invalid or future-version project files fail with descriptive `ProjectError` messages.
- Autosave writes a separate `project.autosave.cfdw` snapshot. Recovery is offered only when the snapshot is valid and has the same project ID. Recover commits the snapshot; discard removes it; later leaves it available.

### Qt interface integration

- File > New Project opens a dialog for project name, parent location and description.
- File > Open Project opens `.cfdw` files.
- Save Project and Ctrl+S save the active project.
- Project Properties edits project name and description and marks the project modified.
- The title bar, status bar, simulation-tree root and Properties panel reflect the active project.
- Recent projects are persisted in `QSettings`, with a maximum of 10 entries. Missing files appear disabled and marked as missing; the menu can be cleared.
- Project metadata edits write a recovery snapshot immediately; a two-minute timer remains as a retry/fallback for future dirty project data. A snapshot is written once per modification, not every timer tick.
- New/Open/close operations ask whether to save, discard or cancel when there are unsaved metadata changes. Discard reloads the last committed configuration and deliberately leaves a written recovery snapshot available.
- The startup UI contract checks the project actions, recent-project menu and autosave timer.

## Project layout

See [`PROJECT_FORMAT.md`](PROJECT_FORMAT.md) for the configuration and recovery contract.

```text
<ProjectName>/
├── project.cfdw
├── project.autosave.cfdw   # only while a recovery snapshot exists
├── geometry/
├── mesh/
├── case/
├── results/
├── logs/
└── autosave/
```

## Validation performed in this environment

This runtime is Linux and does not contain the Windows MSVC 2022 toolchain or the user's Qt 6.12 MSVC kit. Therefore the Linux C++ core and source contract tests were run; the Qt GUI binary, Windows-specific atomic replacement path and interactive UI were not compiled/executed here.

| Check | Debug | Release |
|---|---:|---:|
| Portable C++ core build | Passed | Passed |
| Core project-service tests | 34/34 passed | 34/34 passed |
| AddressSanitizer + UndefinedBehaviorSanitizer build/CTest | Passed (Debug) | Not run |
| Phase 1 source contract | Passed | Passed |
| Phase 2 source/handoff contract | Passed | Passed |
| Qt Widgets GUI compile/startup | Not run (Windows/MSVC only) | Not run (Windows/MSVC only) |

The Phase 2 C++ tests exercise:

- Project name validation, including Windows reserved names.
- Directory tree and configuration creation.
- Metadata round-trip, including equals signs, backslashes and multiline text.
- Save and reopen.
- Autosave detection and recovery.
- Snapshot removal after successful recovery.
- Missing standard-folder repair and warning.
- Missing/corrupt/unsupported project configuration rejection.
- Existing-project overwrite prevention.
- Protection against recovering a snapshot belonging to a different project ID.

The Python structure test verifies that the new service, Qt integration, report and handoff are present and registered in CMake. The Debug portable core was also rebuilt and tested with AddressSanitizer and UndefinedBehaviorSanitizer enabled; all three CTest targets passed.

## Windows verification

Run from PowerShell in the extracted project directory:

```powershell
.\scripts\verify-phase2.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -Launch
```

Use the actual Qt 6.12 MSVC 2022 kit root if it is installed elsewhere. This script configures the Visual Studio 2022 x64 preset, builds/tests Debug and Release, deploys Qt runtime dependencies and launches the Debug executable.

### Acceptance test — Windows GUI and manual workflow

1. Launch the application.
2. File > New Project; enter a name, parent folder and description.
3. Confirm the six standard folders and `project.cfdw` exist.
4. Edit Project Properties, save with Ctrl+S, close and reopen.
5. Confirm the metadata and recent-project entry persist.
6. Edit the description in Project Properties and confirm a recovery snapshot is created immediately (the timer remains a fallback for future dirty data).
7. Close and reopen the project; choose Recover and confirm the description is restored.
8. Delete a standard directory (for example `results`) while the application is closed; reopen and confirm it is recreated with a Console warning.
9. Temporarily remove/rename `project.cfdw`; confirm Open Project reports a useful error and does not crash.

## Known limitations

- Autosave currently covers project metadata only. There are no editable simulation objects yet, so geometry/mesh/physics changes are not in scope.
- The autosave fallback/retry timer is fixed at two minutes and is not user-configurable in this phase; metadata edits also write a recovery snapshot immediately.
- The recent-project list is per-user application settings, not per-project data.
- A project directory may keep its original folder name after the metadata project name is edited; the project is not moved or renamed on disk.
- There is no import/export, project migration UI, cloud sync or multi-user locking.
- The Qt GUI and Windows/MSVC-specific code still require the native Windows acceptance test described above.

## Handoff summary

Phase 0 and Phase 1 are preserved. Phase 2 adds a standalone project persistence service and connects its operations to the existing Qt window. The current repository is `CFDWorkbench`, source root `C:\CFDWorkbench` on the target Windows machine. Build with Qt 6.12 MSVC 2022 x64 and CMake using `scripts/verify-phase2.ps1`.

The next phase is Phase 3 — OpenFOAM integration: detect WSL2/Ubuntu/OpenFOAM Foundation 14, call `wsl.exe`, convert Windows/WSL paths, asynchronously capture stdout/stderr and expose process status. Do not start writing OpenFOAM dictionaries yet; that is Phase 4. Preserve the project format and the backend-neutral architecture.
