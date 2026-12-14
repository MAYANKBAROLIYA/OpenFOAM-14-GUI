# CFD Workbench — VTK/CAD build correction

**Date:** 29 November 2026  
**Project version:** 0.8.0  
**Source baseline:** uploaded `benchmarks(20261129-163821).zip`

## Problems addressed

1. The VTK CAD viewport and the VTK Results viewport instantiate `vtkLODActor`, but the application target did not request or link the VTK `RenderingLOD` module. This produced the Windows linker error `LNK2019: vtkLODActor::New()`.
2. The CAD viewport passed `std::vector::size()` values into `vtkCellArray::InsertNextCell(int)`, producing MSVC C4267 warnings at the CAD edge construction and edge-selection paths.
3. The geometry click handler now uses the `vtkSmartPointer<vtkRenderer>` by value (`auto renderer = ...`), not the invalid `auto*` deduction form. This correction was already present in the uploaded source and has been retained.

## Source changes

- Added `RenderingLOD` to the VTK components requested by `find_package(VTK ...)` in `CMakeLists.txt`.
- Added `VTK::RenderingLOD` to `_cfdw_vtk_modules`. This also includes the module in the existing VTK auto-initialisation and runtime-DLL deployment logic.
- Added a maximum-`int` range guard before calling `vtkCellArray::InsertNextCell(int)` and used an explicit `static_cast<int>` in both affected CAD paths.
- Added a regression assertion to `tests/large_mesh_viewport_performance_structure_test.py` so the LOD module must be both requested and linked in future builds.

VTK 9.4 documents `vtkLODActor` as part of the Rendering/LOD module and exports it through `VTKRENDERINGLOD`; the `vtkCellArray` API provides the one-argument `InsertNextCell(int)` overload used by the CAD polyline path.

## Validation performed in this environment

- CMake Release configuration: **passed**, with `CFDWORKBENCH_BUILD_GUI=OFF`.
- Portable C++ core/test build using GCC 14.2: **passed**.
- CTest: **65/65 passed**. The tests were run in bounded groups; the final mock-runner integration test was run separately and passed.
- Direct large-mesh viewport structure regression: **31/31 passed**.
- Direct VTK Results/viewport structure regression: **passed**.

## Validation not performed

This host does not provide Windows MSVC 2022, the Qt 6.12 MSVC kit, or the user's Qt-enabled VTK 9.4 SDK. Therefore this report does **not** claim that the native Windows GUI executable was compiled, linked, launched, or visually tested here. Real WSL2/OpenFOAM simulations and large-mesh GUI performance were also not run as part of this correction.

## Windows build and test

From a Visual Studio 2022 Developer PowerShell in the extracted project root, run:

```powershell
.\scripts\build-test-windows.ps1 -Parallel 2 `
    -QtRoot "C:/Qt/6.12.0/msvc2022_64" `
    -VtkDir "C:/VTK/install/lib/cmake/vtk-9.4"
```

Use the actual installed Qt and VTK package directories if they differ. The script configures the strict VTK build, builds the application **and all test executables**, then runs CTest. Add `-Launch` only after the build and tests pass if the application should be started automatically.

Do not delete the user's project/case data. The full-source archive is rooted at `CMakeLists.txt` and does not include a generated `build/` directory.
