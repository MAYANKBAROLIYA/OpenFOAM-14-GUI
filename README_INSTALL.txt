CFD WORKBENCH 0.8.0 — M17.1 CORRECTIVE SOURCE RELEASE
====================================================

PACKAGE
-------
CFDWorkbench_0.8.0_M17.1_LiveResults_Animation_Corrective_Release.zip

This is the full cumulative source tree based on M17, not a prebuilt Windows
EXE. All source files are at the ZIP root (there is no extra wrapper folder).
The package does not include build output, generated user cases, Qt/VTK/OCCT
SDKs, WSL distributions, OpenFOAM or Gmsh binaries.

1. INSTALL SAFELY
-----------------
1. Close CFD Workbench.
2. Make a complete backup of C:\CFDWorkbenchM17.
3. Extract the contents of this ZIP directly into C:\CFDWorkbenchM17.
   Do not create or extract into C:\CFDWorkbenchM17\CFDWorkbench_...
4. Allow matching files to be overwritten.
5. Keep the existing build\windows-msvc2022 directory, generated cases and
   project data. Do not use git reset/checkout/revert to install this package.

2. BUILD THE WINDOWS GUI
------------------------
Use the existing Windows 10/11 + Visual Studio 2022 x64 + Qt 6.12 + VTK 9.4.2
+ OpenCASCADE 7.9.3 environment. Build Release to match the installed Qt/VTK.

Open PowerShell at C:\CFDWorkbenchM17 and run:

cmake --preset windows-msvc2022 `
  -DCFDWORKBENCH_QT_ROOT="C:/Qt/6.12.0/msvc2022_64" `
  -DQt6_DIR="C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6" `
  -DCFDWORKBENCH_ENABLE_VTK=ON `
  -DCFDWORKBENCH_REQUIRE_VTK=ON `
  -DVTK_DIR="C:/VTK/install/lib/cmake/vtk-9.4"

cmake --build .\build\windows-msvc2022 --config Release --target CFDWorkbench --parallel 2

Launch:

.\build\windows-msvc2022\Release\CFDWorkbench.exe

If `vtkGUISupportQt-9.4.dll` is missing next to the Release executable:

Copy-Item "C:\VTK\install\bin\vtkGUISupportQt-9.4.dll" `
  ".\build\windows-msvc2022\Release\" -Force

Do not switch this configuration to Debug unless Qt and VTK are both deployed
as Debug builds.

3. VERIFY EXISTING WSL / OPENFOAM
---------------------------------
Do not reinstall the user's existing WSL2/Ubuntu/OpenFOAM/Gmsh environment.
From PowerShell:

wsl.exe -d Ubuntu-24.04 -- bash -c "source /opt/openfoam14/etc/bashrc; foamVersion"
wsl.exe -d Ubuntu-24.04 -- bash -c "foamRun -help >/dev/null && echo foamRun-ready"

Expected distribution: Ubuntu-24.04; OpenFOAM Foundation 14.

4. FIRST VALIDATION ORDER
-------------------------
Use a copy of the cylinder project first, not the only project copy. Then follow
`M17_1_NEXT_VALIDATION_HANDOFF.md` in order:

- Confirm fvSchemes, Solution and Monitors open as independent focused editors.
- Apply a setting, reopen the project and confirm it persists before generation.
- Generate a case and confirm project settings appear in system dictionaries.
- Run a short transient test on the existing whitespace-containing project path.
- Observe live Cd/Cl/Cm .dat rows and updated graphs before stopping foamRun.
- Confirm Animation follows complete written fields while running, then test
  Previous/Play/Pause/Next and slider after the run.
- Run OpenFOAM post-processing and confirm no `Unknown function type readFields`.
- Test CAD/mesh camera presets and the XYZ triad.

5. VALIDATION BOUNDARY
----------------------
Portable Linux GCC 14.2 Release core build passed; all 52 CTest tests passed
across three bounded batches. The production WSL wrapper passed bash syntax
and a fake-solver live-sync integration test on a whitespace-containing path.

This build host did not have the Windows MSVC/Qt/VTK/OCCT toolchain or WSL2 /
OpenFOAM Foundation 14 runtime. Therefore the native Windows GUI build/startup,
actual OpenFOAM live coefficient run, interactive Animation/camera controls
and actual foamPostProcess execution remain target-machine acceptance tests.
Do not treat portable tests as those target-machine checks.

Details: `M17_1_CORRECTIVE_RELEASE_NOTES.md` and
`M17_1_NEXT_VALIDATION_HANDOFF.md`.
