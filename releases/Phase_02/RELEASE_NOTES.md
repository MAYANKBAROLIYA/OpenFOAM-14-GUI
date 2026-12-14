# Phase 2 source checkpoint — v0.3.0

- Git tag: `v0.3.0-phase2`
- Scope: project creation/open/save, configuration serialization, directory structure, recent projects, metadata autosave/recovery and missing-file handling.
- Archive: `CFDWorkbench_Phase_02.zip` (delivered separately; includes the Git repository/history; excludes build/install outputs).
- Portable validation: Debug and Release each pass all 3 CTest targets; 34 core contract checks in each configuration. Debug AddressSanitizer/UndefinedBehaviorSanitizer run also passes all 3 CTest targets.
- Windows Qt/MSVC GUI build and launch: pending execution on the user's Windows installation. Run `scripts/verify-phase2.ps1`.
- Detailed report: `docs/PHASE_02_REPORT.md`.
- Versioned handoff: `docs/handoffs/PHASE_02_HANDOFF.md`.

Do not describe the Qt application as Windows-verified until the PowerShell verification script succeeds on Windows 10/11 with Qt 6.12 MSVC 2022 x64.
