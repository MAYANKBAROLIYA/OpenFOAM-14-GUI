# CFD Workbench — Phase 9 Verification Report

## Summary

**Portable validation:** complete for the non-Qt core and source/structure contracts.

Phase 9 portable C++ builds/tests passed in four independent configurations. The portable matrix deliberately disables the Qt GUI. The current host does not have Qt6 or VTK development packages, so VTK GUI compilation, rendering, Windows deployment and real OpenFOAM data loading were not performed here.

## Build and CTest matrix

| Configuration | Compiler | Build | CTest |
|---|---|---:|---:|
| Debug | GCC 14.2 | Passed | 18/18 passed |
| Release | GCC 14.2 | Passed | 18/18 passed |
| Debug + ASan/UBSan | GCC 14.2 | Passed | 18/18 passed |
| Debug | Clang 17 | Passed | 18/18 passed |

The suite includes earlier Phase 0–8 core, mesh, physics, solver execution, process-control and monitoring regression tests plus Phase 9 visualization-case and source/UI structure tests.

## Direct contract checks

| Contract | Checks passed |
|---|---:|
| Core / project / backend | 104/104 |
| Mesh I/O | 32/32 |
| Physics configuration | 51/51 |
| Solver execution | 35/35 |
| Solver monitoring | 27/27 |
| Visualization case inspection | 15/15 |

The visualization-case tests cover a valid case, numeric (rather than lexicographic) time ordering, latest time selection, field discovery order, pressure-only fields, read-only inspector behavior, missing controlDict, missing numeric time directories, missing supported result fields, missing polyMesh boundary and nonexistent paths.

## Synthetic benchmark

Command:

```bash
./build/linux-core-release/cfdworkbench_visualization_case_benchmark 1000 100
```

Fixture: 1,000 numeric time directories; latest time directory contains `p` and `U`; the case contains a synthetic `controlDict` and five required polyMesh placeholder files. Each run repeats the portable case inspector 100 times.

| Run | Iterations | Elapsed | Scans/second |
|---|---:|---:|---:|
| 1 | 100 | 0.073353 s | 1,363.27 |
| 2 | 100 | 0.075241 s | 1,329.07 |
| 3 | 100 | 0.071283 s | 1,402.85 |

Median: **1,363.27 scans/second**. Across three runs: **1,329–1,403 scans/second**.

This only measures filesystem metadata/time-directory and supported-field discovery. It excludes VTK reader load, data transfer, contours, glyphs, streamlines, rendering, UI refresh, and OpenFOAM solving. It is not a CFD benchmark.

## Source/architecture checks

The Phase 9 structural test confirms the optional VTK CMake gates, Qt6 OpenGL surface setup, reader and field-selection code, contour/glyph/streamline pipeline tokens, explicit reader cache refresh, coalesced follow-up refresh, all VTK control object names, About dialog phase labels, QPainter fallback, MainWindow actions, portable case inspector, benchmark tool and Windows verifier. It also verifies preservation of `this->openProject()`, `CMAKE_AUTOMOC ON`, the `QScrollArea` OpenFOAM panel fix and removal of the temporary Help debug print.

This is a source/structure test. It does **not** compile or execute `src/ui/viewport_placeholder_vtk.cpp`.

## Not run / pending target Windows acceptance

| Check | Status |
|---|---|
| Windows MSVC 2022 Debug VTK target build | Not run |
| Windows MSVC 2022 Release VTK target build | Not run |
| Qt6/VTK DLL deployment | Not run |
| Native GUI startup with VTK-enabled widget | Not run in this host |
| Actual `vtkOpenFOAMReader` load of Foundation 14 results | Not run |
| Pressure/velocity contours visually inspected | Not run |
| Glyph vectors visually inspected | Not run |
| Streamline path visually inspected | Not run |
| Legend, camera and five-second refresh visually inspected | Not run |
| Real OpenFOAM run or CFD reference comparison | Not performed |

The Windows validation script is:

```powershell
.\scripts\verify-phase9.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -VtkDir "C:\VTK\lib\cmake\vtk-9.4" `
  -VtkBin "C:\VTK\bin" `
  -Launch
```

Use a VTK 9.2+ build compiled for MSVC 2022 x64 and the same Qt 6 kit. The script requires `VTK_QT_VERSION=6`, builds/tests/deploys both configurations through the Phase 0–8 chain, copies non-Qt VTK runtime DLLs into both installed configurations and starts each deployed executable with `--self-test`. After it passes, open a real Foundation 14 case using **Results → Load OpenFOAM Results** and manually verify each rendering control.

## Final assessment

Phase 9 portable case discovery, structure integration, and regressions are validated. The VTK rendering source is implemented and reviewed but remains a **Windows/Qt6/VTK release candidate pending native compile and real-case visual acceptance**. No claim of GUI rendering success, OpenFOAM numerical validation, solver benchmark or mesh benchmark is made.
