# CFD Workbench 0.8.0 — M17.3 Multiphase Corrective Release

**Release date:** 27 November 2026  
**Source baseline:** `CFDWorkbench_LargeMesh_Performance_FULL_SOURCE(2).zip` supplied in this conversation  
**Release type:** Full source package and source-overlay patch  
**Validation status:** Portable GCC 14.2 Release core build and CTest suite passed; Windows GUI and live Foundation 14 solver validation remain target-machine acceptance items.

## Scope

This release is a targeted corrective update to the uploaded M17.3 / Workbench 0.8.0 source. It retains the existing single-phase case-generation route and extends the separate Foundation 14 VOF and Eulerian workflows. It does not replace the Workbench's numerical solver workflow: the application continues to generate and execute native OpenFOAM cases.

## Fixes and changes

### 1. C++ viewport initializer

- Replaced the malformed nested `std::array` edge initializer in `src/ui/viewport_placeholder.cpp` with a fixed 12-edge C array.
- A source lexical scan of the changed GUI source files found no ordinary C++ string literal spanning an unescaped newline. The `QStringLiteral` diagnostics/instruction strings in the supplied source use valid adjacent literals and explicit `\n` escapes.
- The Qt GUI translation unit was not compiled in this host; the user's Windows MSVC build is still required to confirm the reported GUI compile/link errors are gone in the target configuration.

### 2. Symmetry patch and field consistency

- Normalized legacy Engineering Model values such as `symmetry` to the OpenFOAM field patch type `symmetryPlane` whenever the mesh boundary patch is `symmetryPlane`.
- Applied the mapping to the shared 3D physics writer and the VOF/Eulerian generated field files.
- Covered the velocity, pressure, phase-fraction and phase-energy/turbulence scalar field paths in generator regression tests.
- The mesh patch itself remains `symmetryPlane`; the change is to the field boundary condition, not a patch rename.

### 3. VOF `p_rgh` dimensions and project compatibility

- Corrected VOF `0/p_rgh` to pressure dimensions `[1 -1 -2 0 0 0 0]` (Pa), matching Foundation 14's `dimensions::pressure` construction for the buoyant `p_rgh` field.
- Changed the VOF Physics dialog label/input units to Pa.
- Retained project compatibility: the old serialized `vof.initialKinematicPressure` key is read when the new Pa key is absent and migrated using the initial/background mixture density. New projects serialize `vof.initialPressurePa`.
- Preserved the existing kinematic-pressure values in Engineering Model patch setup for backward compatibility; the VOF generator converts those values to Pa using the phase fraction assigned to each alpha boundary.
- Eulerian `p_rgh` is independently validated as pressure in Pa; no common kinematic/dynamic pressure assumption is applied across solvers.

### 4. Drag/lift monitoring for VOF and Eulerian

- Removed the UI/generator gate that prevented multiphase force coefficients from being enabled.
- Routed saved Monitor Manager settings into native Foundation 14 `forces` and `forceCoeffs` function objects for both 3D and extruded-2D multiphase cases.
- Both multiphase solvers use the reconstructed static pressure field `p` for hull pressure integration. Their reduced pressure `p_rgh` is retained separately in result-field monitoring and for pressure-drop settings.
- VOF selects mixture `U`/`rho` plus a configured phase selector; Foundation 14 applies the selected `alpha.<phase>` weighting to the integrated load.
- Eulerian selects phase-qualified `U.<phase>`/`rho.<phase>` plus the phase selector; its static pressure `p` is common to the phases.
- Emits `rhoInf` for `forceCoeffs` reference dynamic-pressure normalisation. Plain `forces` only emits `rhoInf` when the density selector is explicitly `rhoInf`.
- This selection follows the Foundation 14 `forcesBase` implementation: the function object directly looks up the requested pressure field and applies its phase selector through `alpha.<phase>`. The VOF solver defines `p = p_rgh + rho*gh`, and `multiphaseEuler` exposes a common static pressure field in addition to `p_rgh`. References: [Foundation 14 forcesBase](https://cpp.openfoam.org/v14/forcesBase_8C_source.html), [incompressibleVoF](https://cpp.openfoam.org/v14/incompressibleVoF_8C_source.html), [multiphaseEuler class](https://cpp.openfoam.org/v14/classFoam_1_1solvers_1_1multiphaseEuler.html).
- Corrected post-processing field validation to accept legal phase-qualified field names such as `U.water`, `rho.water`, and `alpha.water`; patch names remain validated as simple OpenFOAM words.
- The selected force patch list must be non-empty and the direction/CofR vectors must parse as finite three-component vectors before the monitor dictionary is written.

### 5. Turbulence model support

- Removed the previous laminar-only restriction on the VOF and Eulerian paths.
- The Engineering Model dialog now presents separate solver-appropriate turbulence selections for VOF and Eulerian projects.
- VOF uses the incompressible mixture transport path and writes its selected `constant/momentumTransport` configuration and required turbulence fields/schemes/solver entries.
- Eulerian writes phase-specific `constant/momentumTransport.<phase>` files and the required phase-suffixed turbulence initial fields, along with matching `fvSchemes` and `fvSolution` entries.
- Eulerian-only model names are kept out of the generic VOF/single-phase list and are validated by an explicit whitelist before generation.
- Regression tests iterate over every exposed non-laminar model and assert the required dictionaries/fields are generated. This is generator validation, not a completed turbulence-model CFD benchmark.

### 6. Windows build/test workflow handoff

- Updated `START_HERE_M17_3_MULTIPHASE_BUILD_FIX.txt` with the correct full-target Windows build/test sequence.
- Important: when running CTest, build all targets first. Building only `--target CFDWorkbench` does not build the separate test executables and can cause CTest to report tests as `Not Run`.

## Modified source and test files

- `src/app/main_window.cpp`
- `src/backends/openfoam/eulerian_case_generator.cpp`
- `src/backends/openfoam/physics_configuration.cpp`
- `src/backends/openfoam/physics_configuration.h`
- `src/backends/openfoam/post_processing.cpp`
- `src/backends/openfoam/post_processing.h`
- `src/backends/openfoam/three_d_case_generator.cpp`
- `src/backends/openfoam/vof_case_generator.cpp`
- `src/physics/engineering_model_setup.cpp`
- `src/physics/multiphase_model.cpp`
- `src/physics/multiphase_model.h`
- `src/ui/engineering_model_setup_dialog.cpp`
- `src/ui/engineering_model_setup_dialog.h`
- `src/ui/viewport_placeholder.cpp`
- regression tests under `tests/` for VOF, Eulerian, post-processing, 3D generation, shared workflow, project metadata and UI source contracts

## Portable validation actually executed

Environment: Linux container, GCC 14.2.0, CMake/Ninja, Release configuration.

Configure/build:

```bash
cmake -S . -B build-release -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCFDWORKBENCH_BUILD_GUI=OFF \
  -DCFDWORKBENCH_ENABLE_VTK=OFF \
  -DCFDWORKBENCH_REQUIRE_VTK=OFF
cmake --build build-release --parallel 6
```

Test command:

```bash
ctest --test-dir build-release --output-on-failure --parallel 6
```

**Result: build passed; CTest 63/63 passed (100%).** The 63 tests include core contracts, mesh/case generation, VOF and Eulerian generator contracts, post-processing, solver execution/monitoring, the multiphase UI source-structure checks, Foundation 14 validation-script syntax/mock tests, and existing milestone regression guards.

## Not validated in this host — required before calling this a target-machine acceptance release

- Windows 10/11 MSVC 2022 + Qt 6.12 full GUI compilation/link and launch.
- User's Qt-enabled VTK 9.4 Results renderer and OpenCASCADE 7.9.3 CAD integration. The portable build was deliberately configured with GUI/VTK disabled; CMake reported OpenCASCADE unavailable in this host.
- WSL2 Ubuntu + actual OpenFOAM Foundation 14 `foamRun`, `foamPostProcess`, `gmshToFoam` or `checkMesh` execution on generated VOF/Eulerian dictionaries.
- Runtime verification that the selected `forces`/`forceCoeffs` function objects load and produce hull histories on the user's exact multiphase case and patch geometry.
- VOF dam-break/hydrostatic validation, Eulerian reference-case validation, conservation/mesh/time-step convergence, or ship resistance/free-surface benchmark runs.

Do not interpret the 63/63 portable tests as proof of Windows GUI or CFD runtime correctness.

## Recommended Windows target-machine acceptance

From `C:\CFDWorkbench_Multiphase`, in Visual Studio 2022 Developer PowerShell, use the actual SDK paths already installed on the machine:

```powershell
cmake -S . -B build\windows-msvc2022 `
  -G "Visual Studio 17 2022" -A x64 `
  -DCFDWORKBENCH_BUILD_GUI=ON `
  -DCFDWORKBENCH_ENABLE_VTK=ON `
  -DCFDWORKBENCH_REQUIRE_VTK=ON `
  -DCFDWORKBENCH_QT_ROOT="C:/Qt/6.12.0/msvc2022_64" `
  -DQt6_DIR="C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6" `
  -DVTK_DIR="C:/VTK/install/lib/cmake/vtk-9.4"

# Build ALL targets so CTest executables exist:
cmake --build build\windows-msvc2022 --config Release --parallel 2

ctest --test-dir build\windows-msvc2022 -C Release --output-on-failure

.\build\windows-msvc2022\Release\CFDWorkbench.exe
```

The uploaded Windows logs show that OpenCASCADE 7.9.3 was already detected by CMake. The `OpenCASCADE_DIR` override is therefore omitted rather than guessing the location of its package-config file; use `-DOpenCASCADE_DIR=...` only if auto-detection fails, and point it to the actual directory containing `OpenCASCADEConfig.cmake`. Retain the Qt and VTK SDK paths that were already found on the target machine. Then test in WSL with a small VOF case and a small Eulerian case: `checkMesh`, run the selected Foundation 14 solver, inspect `postProcessing/cfdwForces` and `postProcessing/cfdwForceCoeffs`, and confirm the phase-filtered hull histories are written. Keep the first real case backup and do not overwrite an existing user-edited case during acceptance.
