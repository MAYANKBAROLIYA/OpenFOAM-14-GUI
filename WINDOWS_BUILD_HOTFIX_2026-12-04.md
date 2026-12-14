# CFDWorkbench M17.3 — Windows Build Hotfix

Date: 2026-12-04

## User-reported failure

The Windows MSVC 2022 / Qt 6.12 / VTK 9.4 build configured successfully and compiled the core library and most test/GUI translation units, but the `CFDWorkbench` target failed in `src/app/main_window.cpp` at the Physics case initialization call.

MSVC diagnostic:

```text
error C2664: cannot convert argument 1 from
'const std::filesystem::path' to 'const QString &'
```

## Root cause and correction

`configurePhysics()` already converts the selected Qt `QString` case directory into a `std::filesystem::path`:

```cpp
const auto casePath = fileSystemPath(caseDirectory);
```

The next line incorrectly passed that filesystem path through `fileSystemPath()` a second time. That helper accepts `const QString&`, so MSVC correctly rejected the call.

Corrected call:

```cpp
(void)cfdworkbench::openfoam::OpenFoamCaseScaffoldGenerator::ensureStandardCaseWorkspace(
    casePath);
```

No case-generation logic, dictionary content, solver algorithm, mesh generation, renderer, VOF/Eulerian implementation, monitoring, or post-processing behaviour was changed for this hotfix.

## Regression guard

Extended `tests/m17_3_windows_build_hotfix_structure_test.py` to assert that:

- `casePath` is created once from `caseDirectory`;
- `ensureStandardCaseWorkspace()` receives `casePath` directly;
- `fileSystemPath(casePath)` does not reappear in `configurePhysics()`.

## Validation performed

- Linux core Release configure: passed.
- Linux core Release build: passed.
- Full CTest suite: **70/70 passed** (`ctest --parallel 2`).
- Case-flow architecture Python regression test: passed.
- Windows hotfix structure regression test: passed.

## Validation not performed

This environment cannot run the user's Windows MSVC 2022 + Qt 6.12 + VTK 9.4 toolchain. Therefore the corrected source has **not** been recompiled on Windows here, and the interactive GUI / Physics Apply workflow has not been re-tested on Windows. The specific compiler type mismatch shown in the supplied log is corrected in source, but a successful Windows build still needs confirmation on the target machine.

OpenFOAM Foundation 14 runtime execution was not part of this hotfix validation.

## Recommended Windows verification

Extract this archive into a new directory (do not merge it over the old source tree), then run:

```powershell
Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass
.\scripts\build-test-windows.ps1 -Parallel 2
```

If build and tests succeed, launch with:

```powershell
.\scripts\build-test-windows.ps1 -Parallel 2 -Launch
```

Then test Physics Apply after generating a hex mesh, save, close/reopen the project, and verify that the same case dictionaries retain the selected settings.
