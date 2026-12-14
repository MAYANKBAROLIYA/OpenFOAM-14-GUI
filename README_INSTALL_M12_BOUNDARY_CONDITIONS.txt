CFD WORKBENCH — M12 INCOMPRESSIBLE BOUNDARY-CONDITION UPDATE
===========================================================

This is a full source-project archive based on the uploaded M11 project.
It includes the independent U/p boundary-condition model, Foundation 14
field-dictionary writers, GUI controls for imported 3D engineering models,
and regression tests. It does not include compiled Windows binaries or
third-party Qt/VTK/OCCT/OpenFOAM installations.

INSTALL SAFELY
--------------
1. Close CFD Workbench.
2. Back up the entire existing project folder.
3. Extract this archive over the existing project ROOT, preserving the
   relative directory structure. Allow files to be replaced.
4. Do not delete the existing build directory, generated cases, or other
   user data. Do not reset/revert the project.

The original M5 Gmsh-to-OpenFOAM conversion correction is retained, including
both foamDictionary readbacks using -value and the existing-case helper refresh.

NATIVE WINDOWS RELEASE BUILD
----------------------------
Use the existing VS 2022 x64 + Qt 6.12 + VTK 9.4.2 + OCCT 7.9.3 environment.
Build Release; do not switch to Debug because the recorded VTK deployment is
Release.

From PowerShell at the project root, configure only if needed:

cmake --preset windows-msvc2022 `
  -DCFDWORKBENCH_QT_ROOT="C:/Qt/6.12.0/msvc2022_64" `
  -DQt6_DIR="C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6" `
  -DCFDWORKBENCH_ENABLE_VTK=ON `
  -DCFDWORKBENCH_REQUIRE_VTK=ON `
  -DVTK_DIR="C:/VTK/install/lib/cmake/vtk-9.4"

Build incrementally; do not clean/delete the existing build tree:

cmake --build .\build\windows-msvc2022 --config Release --target CFDWorkbench --parallel 2

Run:

.\build\windows-msvc2022\Release\CFDWorkbench.exe

If vtkGUISupportQt-9.4.dll is missing beside the Release executable:

Copy-Item "C:\VTK\install\bin\vtkGUISupportQt-9.4.dll" `
  ".\build\windows-msvc2022\Release\" -Force

BOUNDARY-CONDITION WORKFLOW
---------------------------
1. Import a 3D Gmsh MSH 4.1 mesh containing separately named physical surface
   groups and at least one physical fluid volume.
2. Open the existing 3D Engineering Model Setup dialog.
3. For every boundary patch, set its geometric Mesh patch type independently
   from U and p field conditions.
4. Select the U condition and its vector/gradient/freestream value, then select
   the p condition and its scalar value.
5. Save the Engineering Model and generate the Foundation 14 case.
6. Inspect 0/U and 0/p in the generated case before running the solver.
7. Run checkMesh and then the selected incompressible solver.

For a stationary-grid lid-driven cavity, use a wall polyPatch, set U to
fixedValue on topWall with (1 0 0), set U to noSlip on the stationary walls,
and use a compatible pressure condition (commonly zeroGradient on the walls).
The existing dedicated 2D cavity generator provides front/back empty patches.
The 3D imported-mesh dialog intentionally does not permit empty patches.

CONDITION COMPATIBILITY NOTES
-----------------------------
- U and p are independent field conditions; the writer does not derive one
  from the other.
- movingWallVelocity is a moving-mesh boundary condition: it derives the wall
  velocity from mesh motion. Its value entry is an initial value. For a lid
  moving relative to a stationary mesh, use fixedValue with the lid velocity.
- freestream writes the Foundation 14 freestreamValue entry.
- totalPressure writes the mandatory p0 entry for this incompressible p field.
- symmetry and wedge are coordinated with the matching geometric polyPatch
  types. A wedge is a paired geometric constraint.
- empty is supported by the genuine 2D cavity workflow, not imported 3D cases.
- prghPressure and prghTotalPressure are displayed as p_rgh-only choices and
  are rejected by this incompressibleFluid kinematic-p case generator. They
  require a buoyant/p_rgh solver path and must not be silently written into 0/p.

PORTABLE VALIDATION
-------------------
This source snapshot was built and tested with the portable Linux core preset:

cmake --preset linux-core-validation
cmake --build --preset linux-core-validation --parallel 4
ctest --test-dir build/linux-core-validation --output-on-failure -j 4

The package validation reported 40/40 CTest tests passing. That includes the
Milestone 5 conversion-script mock and the new Milestone 12 boundary-condition
scope test. This is not a native Windows GUI build or a real OpenFOAM solver
run. The target machine still needs the native Release build above and an
actual Foundation 14 checkMesh/solver run for runtime validation.
