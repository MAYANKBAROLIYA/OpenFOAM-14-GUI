# Build and Release Guide

This guide describes how to build the Windows desktop application, run the registered tests and produce a portable package folder/ZIP. The source repository and Windows binary package are separate deliverables.

## 1. Supported Windows build environment

The primary GUI build is configured for:

- Windows 10/11 x64.
- Visual Studio 2022 with the MSVC v143 x64 toolset and C++ desktop workload.
- CMake 3.25 or newer.
- Qt 6.12 MSVC 2022 x64, including Widgets, OpenGL and OpenGLWidgets.
- VTK 9.2 or newer built for Qt 6; the project's configured target is VTK 9.4.
- OpenCASCADE C++ SDK compatible with the configured MSVC runtime (the project baseline used OCCT 7.9.3).
- Python 3 for repository scripts/tests; CPython 3.10–3.13 x64 and the ShipMesher requirements are needed only to test the ShipMesher workflow.

OpenFOAM Foundation 14 / WSL2 / Ubuntu 24.04 is a runtime dependency for actual meshing utilities and simulations, not a requirement for compiling the GUI. Gmsh is required for Gmsh workflows, not for compiling the app.

Do not substitute MinGW or a pip-installed Python VTK wheel for the native Qt/VTK C++ SDKs.

## 2. Configure the Windows toolchain

Open **Visual Studio 2022 Developer PowerShell** for x64. Confirm:

```powershell
cmake --version
ctest --version
cl
```

Confirm the Qt and VTK package files exist. Typical locations are:

```text
C:\Qt\6.12.0\msvc2022_64\lib\cmake\Qt6\Qt6Config.cmake
C:\VTK\install\lib\cmake\vtk-9.4\vtk-config.cmake
```

If your paths differ, pass them to the build script. The OpenCASCADE path can be supplied when CMake cannot discover it automatically.

## 3. Build and test the Windows Release target

From the repository root:

```powershell
Set-ExecutionPolicy -Scope Process Bypass
.\scripts\build-test-windows.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -VtkDir "C:\VTK\install\lib\cmake\vtk-9.4" `
  -Parallel 2
```

Add `-OpenCASCADEDir "C:\path\to\OpenCASCADE\lib\cmake\opencascade"` when required by the local SDK installation. The script configures the `windows-msvc2022` preset, builds all Release targets, runs the complete Release CTest suite with `-C Release`, and verifies that `build\windows-msvc2022\Release\CFDWorkbench.exe` exists.

After a successful build, launch the GUI from the build output using:

```powershell
.\scripts\build-test-windows.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -VtkDir "C:\VTK\install\lib\cmake\vtk-9.4" `
  -Parallel 2 `
  -Launch
```

Run the script from a normal writable local checkout. Do not build in a cloud-synchronised folder while diagnosing file-locking or WSL path issues.

## 4. Create the Windows package

After the full Windows Release build and CTest suite pass, run:

```powershell
.\scripts\package-windows.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -VtkDir "C:\VTK\install\lib\cmake\vtk-9.4" `
  -Parallel 2
```

The script calls the Windows build/test workflow, verifies that `CFDWorkbench.exe`, Qt's `platforms\qwindows.dll`, runtime DLLs and the bundled `tools\ShipMesher` sources are present, then creates:

```text
dist/CFDWorkbench-0.8.0-beta-windows-x64/
dist/CFDWorkbench-0.8.0-beta-windows-x64.zip
```

The ZIP contains the executable, required runtime DLLs, Qt plugin directories, ShipMesher source and a first-run note. It is a folder-based portable application package; do not publish only the executable by itself.

The package script intentionally fails when required runtime files are missing. Do not bypass those checks or distribute a package that has not launched successfully on a clean Windows account/machine.

## 5. Target-machine acceptance before publication

Run these checks on the actual Windows machine that has the configured dependencies:

1. Open the package extracted to a new local folder, not the build tree.
2. Launch `CFDWorkbench.exe` by double-clicking it.
3. Verify the main window, menus, geometry viewport, dock panels and Results viewport initialize without missing-DLL or Qt-platform-plugin errors.
4. Open or create a project and save/reopen it.
5. Select **Tools → Detect WSL / OpenFOAM** and confirm Ubuntu 24.04 / Foundation 14 readiness.
6. Run a small, known mesh conversion/checkMesh test.
7. Run a short, time-bounded solver case and check Start, Stop, log output and result loading.
8. Check the ShipMesher Beta workflow on a prepared supported fluid-domain STEP file, with Python dependencies installed. Run `blockMesh`, `snappyHexMesh` and `checkMesh`; do not accept based only on dictionary generation.
9. Verify Vectors (Beta) and Streamlines (Beta) are visibly labelled and compare their display with an independent result viewer.
10. Test separate case directories for distinct simulation configurations; do not reuse one case directory for independent configurations.

A passing Linux core build or source-structure test is not a substitute for this Windows GUI and OpenFOAM runtime acceptance.

## 6. Portable Linux core validation

On Linux, the GUI is deliberately disabled because the GUI target requires Windows/MSVC and Windows Qt/VTK/OpenCASCADE SDKs. The portable core can be built and tested using the supplied presets:

```bash
cmake --preset linux-core-release
cmake --build --preset linux-core-release --parallel 4
ctest --preset linux-core-release --output-on-failure
```

For Debug:

```bash
cmake --preset linux-core-validation
cmake --build --preset linux-core-validation --parallel 4
ctest --preset linux-core-validation --output-on-failure
```

These presets do not build or launch the Windows GUI and do not execute OpenFOAM.

## 7. Git repository and GitHub Release

Recommended repository contents:

- C++ source, tests, CMake configuration and scripts;
- `README.md` and `docs/USER_MANUAL.md`;
- `docs/BUILD_AND_RELEASE.md`;
- `tools/ShipMesher` source and setup instructions;
- engineering examples and test fixtures that are intended to be public.

Do not commit generated build folders, installed packages, large solver result directories, user projects, or local machine settings. The root `.gitignore` excludes build/install outputs and common compiler artifacts; review it before the first push.

Use GitHub Releases for the Windows package ZIP. Keep the source code in the repository and attach the tested Windows ZIP as a Release asset. Publish the package only after the Windows acceptance checks in Section 5 pass. Include the exact source commit/tag used to create the binary and the CTest/GUI validation summary in the release notes.

No license file is supplied by this baseline. Select and add a project license before inviting redistribution or external contributions; do not assume the third-party dependency licenses grant rights to redistribute the whole application under a chosen license.
