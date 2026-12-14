# Installing the Phase 3 + Phase 4 overlay

This overlay is built against the uploaded Phase 2 baseline (`benchmarks(20261130-103058).zip`, CFD Workbench 0.8.0).

1. Close CFD Workbench and Visual Studio.
2. Make a full backup of your existing project folder (for example, `C:\CFDWorkbench_Multiphase`).
3. Extract `CFDWorkbench_Phase3_Phase4_Overlay.zip` directly into that existing project root. Preserve the folder structure and allow the listed source, test, CMake and documentation files to overwrite their baseline versions.
4. The overlay does not contain `build/`, `install/`, your project cases, or result directories. Do not delete or replace those local folders.
5. Open **Visual Studio 2022 Developer PowerShell** in the project root and run:

```powershell
cmake --preset windows-msvc2022
cmake --build --preset windows-release --parallel 2
ctest --test-dir .\build\windows-msvc2022 -C Release --output-on-failure --parallel 4
```

6. Launch the GUI build:

```powershell
.\build\windows-msvc2022\Release\CFDWorkbench.exe
```

The Windows preset requires the configured Qt 6 / MSVC and VTK toolchain. It sets `CFDWORKBENCH_REQUIRE_VTK=ON`; a missing dependency should be fixed in the local toolchain rather than silently disabling the GUI or VTK.

For a clean installation of the entire updated tree, use `CFDWorkbench_Phase3_Phase4_Complete_Source.zip` instead of the overlay. It is still a source package; generated build directories are intentionally excluded and must be configured on the target machine.

After the Windows build, run the acceptance tests in `docs/PHASE34_TURBULENCE_AND_TEMPORAL_DISCRETIZATION.md` and the Phase 2 live-results checks on your large ship case. The portable tests in this package do not replace that target-machine validation.
