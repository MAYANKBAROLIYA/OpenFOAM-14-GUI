# Integration validation handoff

Use `FINAL_SOURCE_RELEASE_START_HERE.md` for the current supported Windows setup and build sequence.

Important:
- ShipMesher setup uses an already-installed 64-bit CPython 3.13/3.12/3.11/3.10 and creates an isolated venv under `%LOCALAPPDATA%\CFDWorkbench\ShipMesher\venv`.
- The normal Windows GUI build requires the Qt 6 + MSVC 2022 VTK C++ SDK so the original VTK viewport frontend is selected. The Python `vtk` package alone is not sufficient.
- Default paths from the existing project docs: Qt `C:/Qt/6.12.0/msvc2022_64`; VTK `C:/VTK/install/lib/cmake/vtk-9.4`. VTK CMake preflight accepts both `VTKConfig.cmake` and `vtk-config.cmake`, matching the installed 9.4 package.
- The Windows preset requires VTK. Do not set `CFDWORKBENCH_ENABLE_VTK=OFF` when validating the smooth VTK CAD viewport; the previous cache showed VTK disabled and selected the painter fallback.
- Successfully generated Gmsh/OpenFOAM meshes automatically import into the viewport; OpenFOAM mesh-writing utilities trigger reload after `constant/polyMesh` is complete.
- The Windows build script runs CTest with `--test-dir build/windows-msvc2022`; do not run CTest from the source root.

The Linux core and ShipMesher validations recorded in `FINAL_REVIEW_AND_VALIDATION_2026-12-02.md` do not certify a Windows Qt/VTK desktop build. Complete the Windows build script on the target machine before treating the GUI release as accepted.
