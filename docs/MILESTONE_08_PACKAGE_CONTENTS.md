# CFD Workbench 0.8.0 — M8 Source Package

This archive is a source checkpoint of the cumulative M0–M8 working tree supplied for this task. It preserves the supplied Git branch/history and intentional M5/M6/M7 working-tree changes, and adds M8 visualization work.

## Included

- Complete C++17/Qt 6 application source and CMake configuration.
- Existing OpenCASCADE/Gmsh/OpenFOAM integration and cumulative M5–M7 changes.
- Embedded M8 Results viewport implementation and VTK-disabled fallback.
- OpenFOAM case inspector and 2D/3D classification tests.
- Simulation Tree engineering icon set.
- Existing examples, scripts, test fixtures, project documentation and handoffs.
- Dedicated M8 report, verification record and next-chat handoff.
- Git repository metadata (`.git`) from the supplied source snapshot.

## Not included

- Generated build directories and compiled binaries/libraries.
- Local CMake caches, IDE intermediate files or deployment output.
- Qt, VTK, OpenCASCADE, Gmsh or OpenFOAM third-party SDK/runtime files. Those remain external prerequisites.

## Checkpoint and validation status

- Project version: 0.8.0.
- Working branch preserved: `milestone-7-solver-monitoring`.
- Portable Debug: 33/33 CTest tests passed.
- Portable Release: 33/33 CTest tests passed.
- M8 case-inspection executable: 18/18 checks passed in Debug and Release.
- M8 source/UI structure test passed.
- WSL solver-wrapper syntax test passed.
- `git diff --check` passed.

The Linux validation environment did not include Windows/MSVC, Qt 6, VTK, the OpenCASCADE C++ SDK or WSL/OpenFOAM Foundation 14. Native Windows Qt/VTK compilation, deployed GUI startup and actual 2D/3D OpenFOAM rendering are therefore not yet accepted. Follow `docs/MILESTONE_08_VERIFICATION.md` and the PowerShell verifier to finish those checks on the target machine.
