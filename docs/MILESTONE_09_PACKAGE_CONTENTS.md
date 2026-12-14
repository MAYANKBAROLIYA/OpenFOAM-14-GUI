# M9 Source Package Contents

Package: `CFDWorkbench_M9_PostProcessing_Source.zip`  
Project files are at the archive root (extract directly into a new project folder).  
Checkpoint: cumulative M0–M8 source + additive M9 implementation; application version retained as 0.8.0.

## Included

- Full C++17 / CMake / Qt project source.
- Existing Git repository and earlier checkpoint history/tags.
- All inherited M0–M8 files and the current uncommitted cumulative changes from the uploaded M8 checkpoint.
- M9 backend: `src/backends/openfoam/post_processing.h/.cpp`.
- M9 Qt interface: `src/ui/post_processing_widgets.h/.cpp` and MainWindow/OpenFOAM panel integration.
- M9 unit and structure regression tests.
- Existing examples, including 2D `examples/PoiseuilleChannel` and analytical reference profile.
- Existing M5/M6/M7/M8 documentation and handoffs.
- M9 report, verification, current handoff, target Windows verifier, metadata and README updates.

## Excluded

- `build-m9-baseline/` and `build-m9-release/` portable build outputs.
- Any other generated `build/`, `install/`, Visual Studio `.vs/`, temporary object/library/executable files and test-generated outputs.
- User's external Windows project folders and WSL cases. The package does not overwrite any of them.

## Rebuild and validation

- Portable Linux core: use `cmake --preset linux-core-validation` and `cmake --preset linux-core-release`.
- Native Windows + Qt/VTK: use `scripts/verify-milestone9.ps1` with actual Qt, VTK and OpenCASCADE directories.
- Actual Foundation 14 execution and real 2D/3D case acceptance remain target-machine tasks; see `docs/MILESTONE_09_VERIFICATION.md` and `docs/handoffs/MILESTONE_09_HANDOFF_NEW_CHAT.md`.

This is a source package, not a prebuilt Windows installer. Native GUI acceptance is deliberately not claimed from the portable core-only build.
