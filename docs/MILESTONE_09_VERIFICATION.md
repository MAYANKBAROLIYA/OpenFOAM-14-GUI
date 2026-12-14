# Milestone 9 — Verification Record

**Date:** 23 November 2026  
**Environment:** Linux portable validation container; GCC 14.2, CMake/Ninja; Qt GUI disabled

## Build results

| Configuration | Result |
|---|---|
| Debug configure | Passed |
| Debug build | Passed |
| Debug full CTest | 35/35 passed |
| Release configure | Passed |
| Release build | Passed |
| Release CTest batch 1 (tests 1–22) | 22/22 passed |
| Release CTest batch 2 (tests 23–35) | 13/13 passed |
| Release total suite coverage | 35/35 passed |
| Release boundary tests rerun | 2/2 passed individually |

Release CTest was split into two bounded invocations because one full invocation exceeded the runner's execution window; the complete test index range was covered with no failures. This is full suite coverage, not a single successful all-at-once Release CTest invocation.

## M9 tests

`post_processing_contract` covers the Qt-independent M9 core, including:

- point/line/surface/volume/force/force-coefficient/flow output parsing;
- vector component expansion;
- actual M6 `foamRun.log` residual and continuity parser format;
- pressure drop and inlet/outlet flow balance from matching time samples;
- minimum/maximum/mean/RMS and trapezoidal integral;
- exact-time comparison with no fabricated interpolation;
- selected/all CSV output and HTML engineering report;
- Foundation 14 function-object dictionary creation;
- no overwrite of existing `controlDict` or user function-object config;
- force-only setup and optional flow field handling;
- bounded reader limits and invalid/missing-case behavior.

`milestone9_post_processing_structure` verifies M9 source/UI/build integration and protects the M8 ResultsViewport time-navigation API. The complete 35-test regression suite retains M0–M8 checks.

## Script checks

The Bash runner emitted by `renderPostProcessingRunner()` passed `bash -n`. The M9 structure test also executes the emitted runner with a fake `foamPostProcess` executable against a case path containing spaces; it verifies Linux `/tmp` staging, copies back only `cfdw*` outputs, preserves pre-existing postProcessing data, and leaves `controlDict` unchanged. This is a mock runner test, not a real OpenFOAM execution. Existing WSL wrapper syntax and process-control tests remain registered. `git diff --check` is required before packaging.

## Environment limitations

No Qt6/VTK/OCCT C++ SDK, Windows/MSVC, WSL2 or OpenFOAM Foundation 14 executable was available. The GUI target was not compiled here. The actual `foamPostProcess` invocation was not run. No real solver case was newly computed and no physical CFD validation is claimed.

## Required Windows/WSL validation

Run from a Visual Studio 2022 x64 Developer PowerShell in a clean extracted folder:

```powershell
.\scripts\verify-milestone9.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -VtkDir "C:\path\to\VTK\lib\cmake\vtk-<version>" `
  -VtkBin "C:\path\to\VTK\bin" `
  -OpenCASCADEDir "C:\path\to\opencascade\cmake" `
  -OpenCASCADEBinDir "C:\path\to\opencascade\bin"
```

Then test the 2D `examples/PoiseuilleChannel` case and one real 3D solved case using the UI instructions in `docs/MILESTONE_09_POST_PROCESSING_REPORT.md` and `docs/handoffs/MILESTONE_09_HANDOFF_NEW_CHAT.md`.
