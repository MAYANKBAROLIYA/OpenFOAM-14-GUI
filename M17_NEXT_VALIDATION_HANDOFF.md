# CFD Workbench 0.8.0 — current source handoff (M17.1 corrective release)

The current source baseline is M17.1, built on the user-supplied M17 integrated monitoring source ZIP. The application version remains 0.8.0; M17.1 is the corrective package label.

## User environment and target

- Source/project root: `C:\\CFDWorkbenchM17`
- Windows 10/11 x64, Visual Studio 2022 / MSVC v143
- Qt 6.12.0: `C:\\Qt\\6.12.0\\msvc2022_64`
- VTK 9.4.2: `C:\\VTK\\install`
- OpenCASCADE 7.9.3
- WSL2 Ubuntu 24.04, OpenFOAM Foundation 14
- Release build directory: `build\\windows-msvc2022`

## User's original unresolved symptoms addressed in M17.1 source

1. `fvSchemes` opened an unrelated Monitor page and settings had to be entered again. Fixed route index and focused project editor selection. Project metadata remains the source of truth before case generation; case generation serializes it into OpenFOAM dictionaries.
2. Cd/Cl/Cm files were written during a solver run but only appeared in the GUI after stopping. For paths with whitespace, the wrapper ran from `/tmp` staging and only copied output back at solver exit. M17.1 mirrors `.dat` files while active and publishes complete result-time directories after stability checks.
3. Play/Pause/Previous/Next controls lost their enabled-state updates after their parent widget was moved into Animation. The widget retains the actual QPushButton pointers. After the solver stops, controls and slider operate over saved result time directories. During the solver run, the workspace live-follows the latest complete written snapshot instead of trying to read an incomplete time folder.
4. `foamPostProcess` reported `Unknown function type readFields`. New post-processing dictionaries no longer inject a standalone `readFields` object; relevant field lists remain on their function objects. Legacy Workbench-owned entries are stripped during monitor update.
5. CAD/mesh viewport had no direct axis views. Standard Isometric/Front/Back/Left/Right/Top/Bottom selection added.

## Important limitation on live animation

OpenFOAM only exposes a complete field image when a result time is written. The visualiser follows the latest completed written time directory and does not display a partially written field. If a case has a large `writeInterval`, the live image advances only at that write frequency. Cd/Cl/Cm `.dat` histories are mirrored as they are written, with approximately one-second wrapper polling plus the Workbench monitoring scan interval.

## Current portable validation

- GCC 14.2 Release portable C++ core build passed, GUI disabled.
- 52/52 CTest tests passed across 3 bounded batches (20 + 20 + 12).
- 10/10 focused corrective regression tests passed.
- Production WSL Bash wrapper syntax check passed.
- Production WSL wrapper tested with a fake running solver on a path containing spaces; coefficient `.dat` row and complete U/p time folder appeared in the original case before fake solver exit.

## Not yet target-machine validated

Native Windows Qt/VTK/OCCT GUI build and startup, real WSL2/OpenFOAM Foundation 14 solver run, real Cd/Cl/Cm values, interactive animation/camera controls, and `foamPostProcess` execution. See `M17_1_NEXT_VALIDATION_HANDOFF.md` for the complete Windows build and acceptance checklist. Do not rewrite solver numerics or remove existing features while validating these GUI/backend corrections.
