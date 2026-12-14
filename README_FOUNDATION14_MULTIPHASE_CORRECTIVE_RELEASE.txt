CFD WORKBENCH 0.8.0 — FOUNDATION 14 MULTIPHASE CORRECTIVE RELEASE
Date: 27 November 2026

SOURCE BASELINE
  CFDWorkbench_LargeMesh_Performance_FULL_SOURCE(2).zip

CONTENTS
  - Full source archive, rooted at CMakeLists.txt.
  - Source overlay patch archive containing only changed source/test/docs files.
  - Detailed validation report:
      docs/M17_3_CORRECTIVE_RELEASE_VALIDATION.md

PRIMARY FIXES
  1. Correct symmetryPlane field patch mapping.
  2. Correct VOF p_rgh dimensions to pressure (Pa), including migration from
     the earlier serialized kinematic-pressure value.
  3. Enable multiphase drag/lift monitoring and emit Foundation 14 forces and
     forceCoeffs dictionaries with phase-qualified fields, static pressure p,
     and rhoInf reference normalisation.
  4. Accept legal dotted phase-field names in the post-processing validator.
  5. Add separate VOF mixture and multiphaseEuler per-phase turbulence options
     and case generation.
  6. Fix the malformed viewport box-edge initializer.
  7. Update Windows build instructions so ALL test targets are built before CTest.

INSTALL AS OVERLAY
  1. Close CFD Workbench and Visual Studio/CMake builds.
  2. Back up C:\CFDWorkbench_Multiphase (at least src/, tests/, CMakeLists.txt,
     and the preset files).
  3. Extract the ZIP CONTENTS directly into C:\CFDWorkbench_Multiphase.
     Allow source files to be overwritten. Do not extract into a nested folder.
  4. The archive intentionally omits build/, install/, generated results and
     local project data. Your local CMake cache is not replaced.

WINDOWS BUILD/TEST
  In Visual Studio 2022 Developer PowerShell:
    cd C:\CFDWorkbench_Multiphase
    .\scripts\build-test-windows.ps1 -Parallel 2 -QtRoot "C:/Qt/6.12.0/msvc2022_64" -VtkDir "C:/VTK/install/lib/cmake/vtk-9.4"

  OpenCASCADE was already auto-detected in the supplied Windows logs; only pass
  -OpenCASCADEDir when auto-detection fails, using the actual directory that
  contains OpenCASCADEConfig.cmake.

  The script configures a fresh dedicated Windows build, builds ALL application
  and test targets, runs CTest, checks for CFDWorkbench.exe and optionally
  launches it with -Launch.

PORTABLE VALIDATION
  GCC 14.2 Release core build: PASS
  Release CTest: 63/63 PASS (100%)

VALIDATION LIMIT
  The portable build was compiled with the GUI and VTK disabled because this
  host does not provide the user's Windows Qt/VTK/OCCT toolchain. No actual
  OpenFOAM Foundation 14 runtime or WSL2 case run was performed here. The report
  lists exact acceptance steps and unverified runtime items. Do not treat the
  portable 63/63 test result as a Windows GUI or CFD solver runtime certificate.
