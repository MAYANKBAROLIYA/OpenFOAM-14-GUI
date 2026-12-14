# CFD Workbench 0.8.0 — Windows Bash Test Compatibility Fix

## Problem
The Windows CTest run reported 43/46 passing. The three failures were caused by
native Windows paths being passed directly to Bash. Bash interpreted paths such
as `C:\CFDWorkbenchNEW\scripts\...` as malformed Unix paths.

## Changes
- M9 mock-runner test: converts temporary script paths using `cygpath -u`
  for Git Bash or `wslpath -a` through WSL.
- M10 benchmark harness test: performs the same conversion before `bash -n`.
  If no compatible Bash path converter exists on Windows, it skips only this
  shell syntax check with an explicit reason.
- M10 mock integration test: converts the runner script path before invoking
  Bash. The runner logic and CFD benchmark definitions are unchanged.

## Validation performed
- M9 post-processing structure/mock-runner test: PASS.
- M10 benchmark harness: 12/12 PASS.
- M10 runner mock integration: PASS.
- Full portable CTest suite: 48/48 PASS.

These tests validate the harness and mock integration. They do not constitute
a real OpenFOAM CFD run or a Windows Qt/VTK GUI runtime validation.

## Installation
Extract this ZIP into `C:\CFDWorkbenchNEW`, preserving relative paths and
overwriting the three test files. No C++ source, CMake configuration, solver,
or GUI files are changed.

Then run from the project root:
```powershell
cd C:\CFDWorkbenchNEW
ctest --preset windows-release --parallel 2
```

If your Bash installation is WSL, `wsl.exe` and `wslpath` must be available.
If it is Git Bash, `cygpath` must be available.

## Rollback
Restore the three test files from your pre-installation backup.
