# Phase 0 — Completion and verification report

**Project:** CFD Workbench
**Checkpoint:** Phase 00 / `0.1.0`
**Date:** 2026-11-21

## Delivered

- CMake 3.25+ project with explicit C++17 settings.
- Qt 6.12+ Widgets application target.
- Windows-only enforcement of MSVC and 64-bit architecture when building the GUI.
- MSVC 2022 v143 toolset range check.
- Visual Studio 17 2022 x64 configure preset.
- Debug and Release build/test presets.
- Optional Qt root override and conventional Qt installation auto-detection.
- Git metadata rules (`.gitignore`, `.gitattributes`, `.editorconfig`).
- GUI-independent core library and contract test.
- Qt Widgets startup smoke test (`--self-test`) for Windows/Qt builds.
- PowerShell configure/build/test/deploy helper.
- Versioned Git source checkpoint.
- Build and scope documentation.

## Verification performed in this environment

This execution environment is Linux x86-64 and does not contain the Qt C++ SDK or MSVC. Therefore it cannot compile or launch the Windows Qt GUI here. The following checks were run against the delivered source (toolchain: CMake 3.31.6, Ninja 1.12.1, GNU C++ 14.2.0):

| Check | Result | Evidence |
|---|---|---|
| CMake preset JSON parsing | Passed | `cmake --list-presets` and JSON parser |
| Git repository/checkpoint | Passed | Initial Phase 0 commit and `v0.1.0-phase0` tag |
| Linux Debug core configure | Passed | `linux-core-validation` preset |
| Linux Debug C++ core compilation | Passed | Ninja build |
| Linux Debug core contract test | Passed | CTest: 1/1 |
| Linux Release core configure | Passed | `linux-core-release` preset |
| Linux Release C++ core compilation | Passed | Ninja build |
| Linux Release core contract test | Passed | CTest: 1/1 |
| Non-Windows GUI guard | Passed | GUI configuration exits with the explicit Windows/MSVC requirement |
| Windows MSVC 2022 GUI compile | Not run here | Requires Windows + MSVC + Qt 6.12 MSVC kit |
| Windows Qt runtime deployment | Not run here | Uses Qt 6.12 `qt_generate_deploy_app_script()` during install |
| PowerShell Windows verification script | Not run here | PowerShell is not available in this Linux runtime |
| Qt GUI startup smoke test | Not run here | Requires Qt Widgets runtime/plugin |
| Interactive Windows desktop launch | Not run here | Requires a Windows desktop session |

## Known limitations / required Windows verification

1. The Windows Debug and Release builds have not been executed in this Linux environment.
2. The Qt Creator yellow kit warning and missing debugger cannot be inspected remotely from this repository. The command-line Visual Studio generator does not require Qt Creator's debugger setting to compile; a debugger is required only for interactive debugging.
3. Windows 10 compatibility has not been directly exercised. The project targets Windows 10/11 using Qt 6.12 and MSVC 2022; the Windows verification script should be run on the target machine, with Windows 10 testing added to CI if it remains a supported deployment target.
4. The smoke test checks Qt application startup and main-window construction in offscreen mode. It is not a substitute for visually inspecting the application on a real desktop.

## Acceptance status

**Phase 0 source foundation: delivered.**
**Portable C++ foundation: compiled and tested.**
**Windows/Qt acceptance: pending execution on the user's Windows machine.**

Do not mark Phase 0 fully accepted until `scripts/verify-phase0.ps1` passes on the Windows/MSVC/Qt environment and the GUI has been manually opened.

## Follow-up status

The user elected to proceed with Phase 1 using this source checkpoint. Phase 1 has now been delivered separately as version `0.2.0` (`v0.2.0-phase1`). The Windows/MSVC/Qt acceptance checks for Phase 0 remain outstanding on the target Windows machine; proceeding to Phase 1 did not retroactively validate them.
