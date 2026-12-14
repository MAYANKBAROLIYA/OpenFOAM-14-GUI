CFD WORKBENCH M13 — SOLUTION WORKFLOW UPDATE
============================================

This is a full source snapshot based on the supplied CFD Workbench release.
It preserves the existing project tree, CAD/mesh architecture, OpenFOAM
integration and previous milestone code, with the M13 changes described in
docs/MILESTONE_13_SOLUTION_WORKFLOW_DELIVERY.md.

IMPORTANT VALIDATION LIMIT
--------------------------
The portable Linux core and automated regression suite were tested here.
This environment does not contain the Windows MSVC/Qt/VTK/OCCT desktop toolchain
or the user's WSL2 OpenFOAM Foundation 14 installation. Therefore the native
Windows GUI build and actual Foundation 14 run are not claimed as verified.

INSTALLATION ON THE EXISTING WINDOWS MACHINE
--------------------------------------------
1. Close CFD Workbench.
2. Back up the complete existing project directory.
3. Extract this ZIP over the existing project directory, preserving its
   relative folder structure. Do not extract over a different project copy.
4. Open PowerShell in the project root.
5. Reconfigure if needed using the existing Windows preset and installation:

   cmake --preset windows-msvc2022 `
     -DCFDWORKBENCH_QT_ROOT="C:/Qt/6.12.0/msvc2022_64" `
     -DQt6_DIR="C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6" `
     -DCFDWORKBENCH_ENABLE_VTK=ON `
     -DCFDWORKBENCH_REQUIRE_VTK=ON `
     -DVTK_DIR="C:/VTK/install/lib/cmake/vtk-9.4"

6. Build Release (the supplied VTK runtime is Release):

   cmake --build .\build\windows-msvc2022 --config Release --target CFDWorkbench --parallel 2

7. Launch:

   .\build\windows-msvc2022\Release\CFDWorkbench.exe

If CMake is already configured with the same Windows preset and paths, step 5
can be skipped and step 6 can be run directly. Do not delete the existing
build directory unless you have a separate reason to reconfigure it.

M13 WORKFLOW CHANGES
--------------------
- Simulation tree tasks are separated into Geometry, Mesh, Physics, Solution
  and Results responsibilities. The Solution tree has an explicit Generate
  OpenFOAM Case task; Numerical Schemes and Solution Controls are separate.
- Numerical Schemes and Solution Controls are separate tasks and editors.
- Physics setup uses separate pages for models/materials, schemes, boundary
  conditions and initialization.
- Reference Values and Flow Rates open their own post-processing setup pages.
- Monitors are separated into Residuals, Force Coefficients, Mass Balance and
  Flow Rates entries.
- The transient 3D PIMPLE generator includes the final velocity solver entry
  UFinal; RAS transported fields receive the corresponding final entry.
- On solver failure, staged fvSolution/fvSchemes/controlDict and a failure
  record are retained under .cfdworkbench/failed-runs. The UI reports failure
  and does not label it as a successful run.
- Foundation 14 incompressible scheme profiles are provided as editable
  starting presets. See docs/FOUNDATION14_INCOMPRESSIBLE_SCHEME_GUIDE.md.

FIRST TARGET-MACHINE VALIDATION
-------------------------------
1. Open a known existing steady SIMPLE case and confirm it remains runnable.
2. Generate a transient PIMPLE case and inspect system/fvSolution for UFinal,
   pFinal and the expected PIMPLE block.
3. Run the transient case and confirm the staged files match the intended case.
4. Select each Simulation Tree item and verify its dedicated task/editor opens.
5. Configure a Re=100 2D cavity, run it, sample centreline profiles, and run:

   python scripts/compare_ghia_cavity.py --u-profile <u.csv> --v-profile <v.csv>

6. Verify Force Coefficients by selecting the intended wall patches and
   reference density, velocity, area, length and directions. Confirm that the
   generated forceCoeffs output contains Cd, Cl and Cm time histories.

Do not treat a source build or case-generation test as proof that an actual
OpenFOAM run or a Ghia benchmark passed. Retain the generated case and logs
when reporting any failure.
