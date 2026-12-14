# Milestone 8 — Verification Record

## Portable test environment

- OS: Linux container (not the target Windows 10/11 desktop).
- Compiler: GNU C++ 14.2.0.
- CMake: 3.31.6.
- Generator: Ninja 1.12.1.
- Qt 6 Widgets/OpenGL SDK: not installed.
- VTK Qt6 SDK: not installed.
- OpenFOAM Foundation 14 / WSL2: not available in this environment.
- OpenCASCADE C++ SDK: not available; CMake explicitly warned that native CAD import is disabled for these portable core builds.

## Executed checks

### Debug portable build

```bash
cmake -S . -B build-m8-linux -G Ninja \
  -DCFDWORKBENCH_BUILD_GUI=OFF \
  -DCMAKE_BUILD_TYPE=Debug \
  -DBUILD_TESTING=ON
cmake --build build-m8-linux --parallel 4
ctest --test-dir build-m8-linux --output-on-failure
```

Result: **33/33 CTest tests passed**.

### Release portable build

```bash
cmake -S . -B build-m8-release -G Ninja \
  -DCFDWORKBENCH_BUILD_GUI=OFF \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=ON
cmake --build build-m8-release --parallel 4
ctest --test-dir build-m8-release --output-on-failure --parallel 4 --timeout 45
```

Result: **41/41 build steps completed; 33/33 CTest tests passed**.

### M8-specific checks included in both suites

- Existing OpenFOAM result inspection and latest-time discovery.
- Deterministic available-field discovery for `p`, `p_rgh` and `U`.
- Standard 3D case is not incorrectly classified as 2D.
- OpenFOAM `empty` front/back patch is classified as 2D.
- Commented-out `type empty;` text does not cause false 2D detection.
- Numeric time directories are ordered numerically.
- Pressure-only result cases are accepted; missing control dictionary, mesh boundary, time directories or supported fields are rejected with actionable errors.
- Source/UI contract validates the separate Geometry/Mesh and Results tabs, VTK reader/render pipeline, 2D view logic, selectable patches, vector/streamline controls, theme integration and custom tree icons.
- Existing M0–M7 portable tests also pass in the 33-test suite.

## Not verified here — do not represent as passed

1. MSVC 2022 compilation of the Qt desktop application.
2. Compilation/linking against VTK 9.2+ built with Qt 6 and MSVC 2022.
3. Deployed native GUI startup with VTK runtime DLLs.
4. Real `vtkOpenFOAMReader` parsing of OpenFOAM Foundation 14 output.
5. Actual display correctness of `p`, `p_rgh`, `U`, `Ux`, `Uy`, `Uz`, vectors, streamlines and boundary-only mode.
6. Native 2D and 3D time switching and live refresh against real solver outputs.
7. M7 solver-completion-to-Results-refresh on the user's WSL/OpenFOAM installation.
8. Physical CFD accuracy or benchmark agreement.

The structural test is not a substitute for compiling or running the VTK GUI. The portable 2D case inspector test proves only the `empty`-patch classification. It does not prove that a VTK build can render a real 2D case.

## Required Windows acceptance

Use the dedicated script:

```powershell
.\scripts\verify-milestone8.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -VtkDir "C:\path\to\VTK\lib\cmake\vtk-9.3" `
  -VtkBin "C:\path\to\VTK\bin" `
  -Launch
```

The VTK package must be built for x64, Qt 6, and a compatible MSVC 2022 v143 toolset. The script requires VTK for configuration, builds/tests Debug and Release, deploys the Qt application, copies the VTK runtime DLLs and runs `--self-test`. It is a GUI startup smoke test, not a real-case rendering test.

Then perform manual result acceptance:

### 2D case

Use the repository's `examples/PoiseuilleChannel` (400 × 40 × 1 cells; one-cell extrusion; `frontAndBack` is `empty`). In WSL Ubuntu 24.04 with Foundation 14 configured:

```bash
. /opt/openfoam14/etc/bashrc
cd <path-to-repository>/examples/PoiseuilleChannel
./Allrun
```

Load that case using **Results → Load OpenFOAM Results…**. Confirm the status identifies a 2D case, top view is selected, and pressure/velocity magnitude and components render. Test vectors, streamlines, time selection, colour range, legend, wireframe and boundary-only patch isolation.

### 3D case

Load an already converted and solved M5/M6 case. Confirm 3D classification and isometric view. Repeat field, time, vector, streamline and patch checks.

For both cases, compare displayed min/max field values to an independent OpenFOAM/ParaView or sampled-field reference. Record case path, time, OpenFOAM version, VTK version, mesh cell count and observed values. Do not infer numerical validity from a successful load or process exit code.
