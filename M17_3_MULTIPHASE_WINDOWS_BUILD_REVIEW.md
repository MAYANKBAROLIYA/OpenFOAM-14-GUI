# M17.3 Multiphase Windows Build Review — 26 November 2026

## Baseline

This overlay is based on the supplied `CFDWorkbench_M17.3_Phases0-6_Multiphase_Development_Source.zip` (M17.3 / Workbench 0.8.0). It retains the existing single-phase path and the separate Foundation 14 VOF and Eulerian case-generation paths.

## Source fixes included

1. `src/app/main_window.cpp`: the 2D-to-extruded single-phase case-generation branch no longer references VOF/Eulerian variables that are declared only in the separate imported-3D branch. It continues to use the single-phase `p`/`U` monitor fields and existing force-coefficient configuration.
2. `src/app/main_window.cpp`: the `makeNumber` widget factory is declared before its first Eulerian use in `configurePhysics()`.
3. `src/ui/results_viewport_stub.cpp`: defines the opaque `ResultsViewport::VisualizationState` before its `unique_ptr` is constructed/destroyed in a no-VTK GUI build.
4. `src/ui/results_viewport_stub.cpp`: implements the declared `ResultsViewport::eventFilter(QObject*, QEvent*)`, which was the remaining MSVC LNK2001 unresolved external in the supplied latest build log.

## Validation performed for this overlay

- Source-diff and scope review against the supplied M17.3 archive.
- Automated assertions confirm the old out-of-scope references are absent from the 2D branch, `makeNumber` precedes its first use, and every `ResultsViewport` virtual declaration has a matching stub implementation.
- Portable C++ core Debug and Release configure/build/test results are recorded separately in `M17_3_MULTIPHASE_VALIDATION_RESULTS.txt` after execution.

## Important target-machine boundary

This environment does not provide the user's Windows MSVC 2022 + Qt 6.12 + VTK SDK or OpenFOAM Foundation 14/WSL2. Therefore this review cannot honestly certify the Windows executable link, GUI launch, VTK rendering, Foundation 14 case parsing, or VOF/Eulerian CFD runtime. Run the Windows GUI build with `CFDWORKBENCH_REQUIRE_VTK=ON` to prevent an accidental no-VTK build when full embedded result rendering is required.

## Recommended Windows build

Run from the extracted project root. Adjust `VTK_DIR` only if the SDK is installed elsewhere:

```powershell
cmake -S . -B build\windows-msvc2022 `
  -G "Visual Studio 17 2022" -A x64 `
  -DCFDWORKBENCH_BUILD_GUI=ON `
  -DBUILD_TESTING=ON `
  -DCFDWORKBENCH_ENABLE_VTK=ON `
  -DCFDWORKBENCH_REQUIRE_VTK=ON `
  -DCFDWORKBENCH_QT_ROOT="C:/Qt/6.12.0/msvc2022_64" `
  -DQt6_DIR="C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6" `
  -DVTK_DIR="C:/VTK/install/lib/cmake/vtk-9.4"

cmake --build build\windows-msvc2022 --config Release --target CFDWorkbench --parallel 2
ctest --test-dir build\windows-msvc2022 -C Release --output-on-failure
.\build\windows-msvc2022\Release\CFDWorkbench.exe
```

Do not use the old `build` cache to decide whether VTK is active. Confirm that CMake prints `embedded OpenFOAM visualization: VTK ... with Qt 6 enabled`, and that `results_viewport_vtk.cpp` is compiled rather than `results_viewport_stub.cpp`.
