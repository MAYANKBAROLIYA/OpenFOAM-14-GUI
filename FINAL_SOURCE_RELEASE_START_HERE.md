# CFDWorkbench integrated source release — start here

This package is based on the supplied previous Workbench archive, with the current persistent-case, GUI settings synchronization, and ShipMesher features carried forward. It does not replace the solver or rewrite the prior renderer implementation; its only viewport source changes control the default visibility and asynchronous preparation of newly loaded meshes.

## 1. ShipMesher Python setup (uses Python already installed)

The setup detects installed 64-bit CPython versions in this order: 3.13, 3.12, 3.11, then 3.10. It creates an isolated environment under:

`%LOCALAPPDATA%\CFDWorkbench\ShipMesher\venv`

For Python 3.11–3.13 it installs CadQuery 2.8.0; Python 3.10 uses CadQuery 2.6.1. The Workbench checks this managed environment before searching `py.exe` or PATH.

From the extracted project root, in PowerShell:

```powershell
Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass
powershell.exe -NoProfile -ExecutionPolicy Bypass -File ".\tools\ShipMesher\setup_python.ps1"
```

The script validates CadQuery, NumPy, trimesh, and `pyparsing.DelimitedList` before reporting success. It does not install another base Python interpreter.

## 2. Windows GUI build and tests

Use Visual Studio 2022 Developer PowerShell. The project documents the default Qt and Qt-enabled VTK SDK locations as:

- Qt 6.12 MSVC x64: `C:/Qt/6.12.0/msvc2022_64`
- VTK 9.4 Qt 6 + MSVC 2022 C++ SDK: `C:/VTK/install/lib/cmake/vtk-9.4`

Run:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File ".\scripts\build-test-windows.ps1" -Parallel 2 -Launch
```

The script configures the Windows preset with VTK required, builds all Release targets, runs the full CTest suite with `--test-dir build/windows-msvc2022`, and launches the executable only after successful tests.

The VTK package directory may contain either `VTKConfig.cmake` or `vtk-config.cmake`; both are valid CMake package-config filenames. The supplied Windows build and verification scripts accept both. If your SDK is elsewhere, pass `-VtkDir` with the directory containing one of those files. This must be a Qt 6 + MSVC 2022 VTK **C++ development SDK**. `pip install vtk` installs Python bindings and does not provide the required CMake SDK targets.

The previous `build\windows-msvc2022` cache reported `CFDWORKBENCH_ENABLE_VTK=OFF`, which selects the painter fallback and changes the CAD viewport appearance. The supplied build script explicitly reconfigures the Windows preset with VTK ON and required. Do not switch this build to VTK OFF when you want the smooth VTK viewport.

A fresh normal Windows GUI configuration now requires the VTK frontend. The painter fallback remains available only by explicit opt-out (`-DCFDWORKBENCH_REQUIRE_VTK=OFF`) for users who intentionally accept its different appearance.

## 3. What is retained

- Existing CFDWorkbench modules, solver workflows, results processing, and prior VTK viewport implementation.
- Blank persistent OpenFOAM case scaffold without requiring a mesh.
- Case generation from the Workbench and registration of the generated case as the active case.
- GUI Solution controls that update the active working case's native OpenFOAM dictionaries, with backups and scoped page writes.
- ShipMesher STEP import, hull STL export, background/snappyHexMesh dictionary generation, and case registration.
- Gmsh-generated meshes and successful OpenFOAM mesh-writing utilities automatically import their mesh into the viewport; the new mesh is displayed by default. CAD remains separately selectable, avoiding coincident CAD/mesh surface overlays.
- The Poiseuille analytical reference as a regression test only; its GUI generation choices are removed.

## 4. Validation boundary

The source release was clean-built and tested on Linux with the portable C++ core. All 69 CTest tests passed (68-test main batch plus the long runner integration test run separately), the ShipMesher pytest suite passed 9/9, and a bundled STEP smoke run generated a 944-triangle hull STL plus the mesh dictionaries. This environment cannot execute the Windows MSVC 2022 + Qt 6 + VTK desktop build. The Windows script above is the required target-machine acceptance step; do not treat the Linux core build as proof that the Windows GUI runtime has passed.
