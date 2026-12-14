# Corrected Windows Phase 7 baseline

**Application version:** `0.8.0`
**Parent release:** `v0.8.0-phase7`
**Purpose:** Preserve the target-machine corrections documented in the 22 November 2026 Phase 7-to-Phase 8 handoff before reapplying Phase 8.

## Included baseline corrections

- `src/app/main_window.cpp`: Open Project QAction lambda explicitly calls `this->openProject()` to avoid the local QAction/member-function name collision.
- `CMakeLists.txt`: `CMAKE_AUTOMOC` is enabled before Qt target creation so Qt `Q_OBJECT` classes receive generated meta-object compilation.
- `src/ui/openfoam_panel.cpp`: the existing OpenFOAM Integration content is placed inside a named, resizable `QScrollArea`; the child group boxes are parented to the scroll content widget. The existing Help action still runs `foamRun -help`; the temporary `DEBUG: Help button clicked.` diagnostic is absent.
- `scripts/verify-phase3.ps1` through `scripts/verify-phase7.ps1`: the handoff's PowerShell encoding, named parameter forwarding, WSL output normalization and native exit-code handling repairs are included.

## Target-machine evidence carried forward from the handoff

The user reports that the Windows/MSVC 2022 + Qt 6.12 Debug GUI built and launched, WSL2 Ubuntu 24.04 and OpenFOAM Foundation 14 were detected, and the GUI-triggered `foamRun -help` command completed. The user also confirmed the OpenFOAM Integration panel scroll correction.

These are user-reported Phase 7 acceptance results, not tests executed in the present Linux build environment. A real OpenFOAM case and numerical benchmark were not reported as completed.

## Recovery

The original `v0.8.0-phase7` tag is retained unchanged. This checkpoint is a separate, additive baseline commit; later Phase 8 changes are layered on top of it.
