# CFD Workbench — current development handoff

> This document is the durable cross-chat handoff. Read it before changing the source tree. It supersedes older handoff status summaries while preserving their architecture and environment decisions.

**Current checkpoint: Phase 2 — Project management**
**Application version:** `0.3.0`
**Git tag:** `v0.3.0-phase2`
**Earlier tags:** `v0.1.0-phase0`, `v0.2.0-phase1`
**Target source directory on Windows:** `C:\CFDWorkbench`

## Project objective

Develop a native Windows C++/Qt desktop CFD workbench inspired by ANSYS Fluent. It is a graphical engineering frontend around OpenFOAM initially, not a rewritten CFD solver, terminal UI or web application. The architecture must remain open to a future native C++ solver backend.

## Verified user development environment (from the supplied project handoff)

- Windows 11; target Windows 10/11 x64.
- Visual Studio 2022 Build Tools 17.14.45.
- MSVC 19.44.35230, x64; v143 toolset.
- Qt 6.12.0, MSVC 2022 64-bit, installed under `C:\Qt`.
- Qt Creator 20.0.2.
- CMake available (previously system 4.5.0-rc3; Qt Creator detected 3.30.5). Prefer a stable CMake build for Windows verification.
- Ninja 1.12.1 and Git 2.56.0.
- WSL2, Ubuntu 24.04.5 LTS and OpenFOAM Foundation 14 already installed and verified.
- Gmsh and ParaView already installed. **Do not reinstall them.**
- Qt Creator has a Desktop Qt 6.12.0 MSVC2022 64-bit kit. A yellow warning/missing debugger was reported, but the compiler was verified separately. Do not switch to MinGW.

### Existing WSL/OpenFOAM installation (do not reinstall)

- WSL2 distribution: `Ubuntu-24.04` (previously shown Running, WSL version 2).
- Ubuntu: `24.04.5 LTS`.
- OpenFOAM: Foundation 14, installed under `/opt/openfoam14`.
- Shell setup in Ubuntu `~/.bashrc`: `. /opt/openfoam14/etc/bashrc`.
- Previously verified version variable: `WM_PROJECT_VERSION=14`.
- Previously verified solver launcher: `/opt/openfoam14/platforms/linux64GccDPInt32Opt/bin/foamRun`.
- `foamRun -help` and `paraFoam` were available; `paraFoam` was `/opt/openfoam14/bin/paraFoam`.
- Gmsh and ParaView are installed Windows applications and must be reused.
- Phase 3 should discover actual `wsl.exe -l -q` distribution IDs and verify the commands again rather than relying only on these historic paths.

## Architecture decisions to preserve

| Area | Decision |
|---|---|
| OS | Windows 10/11 x64 |
| Language | C++17 |
| GUI | Qt 6 Widgets |
| Compiler | MSVC 2022 x64 / v143 |
| Build | CMake; Visual Studio generator preset; Debug and Release |
| Version control | Git |
| First CFD backend | OpenFOAM Foundation 14 in Ubuntu 24.04 via WSL2 |
| Meshing | Gmsh and OpenFOAM utilities |
| Embedded visualization | VTK integrated with Qt, investigate `QVTKOpenGLNativeWidget` later |
| Optional post-processing | Existing ParaView installation |
| Future backend | User's own C++ CFD solver |

Keep GUI, project services, backend integration, monitoring and visualization separate. Do not put WSL/OpenFOAM command details in generic UI widgets. Do not rewrite already working modules unnecessarily.

The complete remaining 12-phase scope and benchmark criteria are preserved in [`ROADMAP.md`](ROADMAP.md).

## Completed phases

### Phase 0 — Development foundation

- CMake project, Qt Widgets target, MSVC 2022 x64 configuration, Debug/Release presets, Git and dependency structure.
- Basic C++ core and portable tests.
- Historical report: `docs/PHASE_00_REPORT.md`.

### Phase 1 — Main application interface

- Qt `QMainWindow`, full menu set, toolbar, simulation tree, custom-painted viewport placeholder, properties panel and output/monitoring docks.
- Dock resizing, floating, closing, tabbing, layout persistence/reset, preferences/theme.
- Phase 1 UI structure/startup smoke tests.
- Historical report: `docs/PHASE_01_REPORT.md`.

### Phase 2 — Project management

- Qt-independent `cfdworkbench::core::ProjectStore` in `src/core/project_store.h/.cpp`.
- New/Open/Save, Project Properties, project title/status/tree updates, recent projects, missing recent-file handling, and save/discard/cancel prompts. Discard reloads the last committed project metadata but leaves an existing autosave snapshot recoverable.
- Versioned `.cfdw` format; standard project folders; atomic save; metadata autosave/recovery; create/open validation and useful errors.
- Qt project dialog in `src/ui/project_dialog.*`.
- Report: `docs/PHASE_02_REPORT.md`; format spec: `docs/PROJECT_FORMAT.md`; versioned handoff: `docs/handoffs/PHASE_02_HANDOFF.md`.

## Phase 2 project format

Every project root contains:

```text
<ProjectName>/
├── project.cfdw
├── project.autosave.cfdw    # only if a recovery snapshot exists
├── geometry/
├── mesh/
├── case/
├── results/
├── logs/
└── autosave/
```

`project.cfdw` stores `format_version=1`, a project ID, name, description, created/modified UTC timestamps and fixed relative directory definitions. Metadata fields support `\\`, `\n` and `\r` escaping. Directory keys are fixed to prevent path traversal. See `docs/PROJECT_FORMAT.md` before changing serialization.

## Build and test

Windows (PowerShell, project root):

```powershell
.\scripts\verify-phase2.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -Launch
```

This configures the `windows-msvc2022` CMake preset; builds Debug and Release; runs CTest; deploys the Qt application into `install/phase2-debug` and `install/phase2-release`; then launches Debug if `-Launch` is supplied.

Portable C++ checks (Linux validation environment):

```bash
cmake --preset linux-core-validation
cmake --build --preset linux-core-validation --parallel
ctest --preset linux-core-validation

cmake --preset linux-core-release
cmake --build --preset linux-core-release --parallel
ctest --preset linux-core-release
```

At the time this handoff is written, the `ProjectStore` C++ core has been compiled and its 34 contract checks have passed in Debug and Release. All three CTest targets (`core_contract`, `phase1_source_structure`, `phase2_project_structure`) pass in both configurations. The Debug portable core was also run with AddressSanitizer and UndefinedBehaviorSanitizer enabled (3/3 CTest targets passed). The current execution environment is Linux and has no Qt Widgets SDK or MSVC, so the actual Windows desktop GUI build/launch and Windows `MoveFileExW` branch have **not** been verified here. Do not claim that Windows acceptance passed until the supplied PowerShell script succeeds on the user's Windows machine.

## Current files to know

- `CMakeLists.txt`, `CMakePresets.json` — build targets/presets.
- `cmake/ProjectSettings.cmake` — shared core library and compiler flags.
- `src/core/project_store.*` — project filesystem/configuration service.
- `src/app/main_window.*` — application shell and UI-to-project service wiring.
- `src/ui/project_dialog.*` — create/edit metadata dialog.
- `src/ui/simulation_tree_widget.*` — project root label updated from active project.
- `tests/core_tests.cpp` — executable core contract tests.
- `tests/phase1_structure_test.py`, `tests/phase2_project_structure_test.py` — source contract tests.
- `scripts/verify-phase2.ps1` — Windows Debug/Release build/test/deploy/launch.

## Known limitations and cautions

1. Metadata autosave is currently the only autosaved content; geometry, mesh, solver and simulation configuration are not yet editable objects.
2. Metadata changes are autosaved immediately; the 120-second timer acts as a fallback/retry and writes once per dirty change.
3. Editing the project display name does not rename/move its containing directory.
4. Recent projects are persisted in per-user `QSettings`, limited to ten entries.
5. A missing standard project subdirectory is recreated with a warning; a missing/corrupt `.cfdw` file is rejected.
6. GUI source is not compiled in this Linux runtime. Native MSVC/Qt compile and launch must be verified on Windows. Do not conflate the portable-core pass with Windows GUI acceptance.
7. Avoid adding large dependencies in early phases. Existing OpenFOAM, Gmsh and ParaView installations should be reused.

**Next phase: Phase 3 — OpenFOAM integration**

Implement a backend-neutral process/execution interface and a Windows `wsl.exe` adapter. Initial bounded deliverables:

1. Detect `wsl.exe` and list installed distributions.
2. Verify Ubuntu-24.04 availability and query OpenFOAM Foundation 14 version/path inside it.
3. Run harmless read-only test commands (`echo`, `foamVersion` or `foamRun -help`) from the Windows application/service.
4. Capture stdout and stderr asynchronously without blocking the Qt event loop.
5. Surface exit code, process state, cancellation/termination and useful errors.
6. Implement explicit Windows↔WSL path conversion tests.

Acceptance: press a GUI action and see the OpenFOAM 14 command result in the Console/Solver Output. **Do not start Phase 4 dictionary generation in Phase 3.**

## Instructions to the next chat

Continue from this repository and handoff. Inspect Git status and current files before editing. Preserve Phase 0–2 source and tags. Run the existing Debug/Release portable tests after changes. Keep each phase bounded, write a completion report and update this handoff after every phase. Clearly distinguish implemented, compiled, unit-tested, integration-tested, Windows-verified and benchmark-validated. Never claim unrun Windows or CFD tests passed.
