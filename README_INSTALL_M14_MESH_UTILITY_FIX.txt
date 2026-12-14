CFD WORKBENCH — M14 FOUNDATION 14 MESH UTILITY FIX
===================================================

This source update is based on the supplied M13 full-source snapshot. It is a
cumulative source package; preserve the existing project and build directory.

FIXES
-----
1. blockMesh is now launched without the unsupported Foundation 14
   -overwrite option.
2. blockMesh, snappyHexMesh, surfaceFeatureExtract and other case-scoped
   utilities stage whitespace-containing Windows case paths into WSL /tmp.
   The generated outputs are copied back only after a successful utility run.
3. A failed staged mesh utility preserves the previously committed polyMesh
   and retains diagnostic files under .cfdworkbench/failed-runs.
4. snappyHexMesh checks for STL/OBJ/VTK geometry and refuses 2-D meshes that
   contain an OpenFOAM 'empty' patch. snappyHexMesh requires a fully 3-D
   background mesh; the generated 2-D cavity case is not compatible.
5. snappyHexMesh is invoked without -overwrite. Foundation 14 accepts
   -noOverwrite (not -overwrite) and overwrites the existing mesh by default;
   the GUI asks for confirmation before starting it.
6. The GUI does not generate a snappyHexMeshDict or automatically export CAD
   surfaces. Supply a valid Foundation 14 dictionary and STL/OBJ/VTK surface.
   In Foundation 14 the geometry entry uses `type triSurface;` and a `file`
   entry (not the OpenCFD `triSurfaceMesh` spelling). Make sure its
   `locationInMesh`/`locationsInMesh` lies inside the fluid region.

INSTALL
-------
1. Close CFD Workbench and back up the project directory.
2. Extract this ZIP over the exact existing source project root.
3. Use the existing Windows preset and installed Qt/VTK paths. Do not delete
   the existing build directory.
4. Build incrementally from PowerShell:

   cmake --build .\build\windows-msvc2022 --config Release --target CFDWorkbench --parallel 2

5. Launch CFDWorkbench.exe and verify the target-machine acceptance checks
   listed below.

TARGET-MACHINE ACCEPTANCE
------------------------
- Select the existing OneDrive case path containing spaces; run blockMesh.
  Confirm that the log reports the WSL /tmp staging copy, blockMesh completes,
  and constant/polyMesh is populated in the original Windows case.
- Run checkMesh and inspect the complete output.
- For a genuine 3-D test case, place a triangulated surface under
  constant/triSurface, verify the Foundation 14 `type triSurface` geometry
  entry references the correct file and the inside point is in the fluid region,
  then run snappyHexMesh. Confirm a successful exit,
  copy-back message, updated constant/polyMesh, and a clean subsequent
  checkMesh result.
- Confirm the GUI refuses to run snappyHexMesh on the 2-D lid-driven cavity
  case because its frontAndBack patch is 'empty'.

The portable mock regression does not prove a real snappyHexMesh run. A real
Foundation 14 run and native Windows Qt GUI build are still required before
calling the feature target-machine validated. See
 docs/MILESTONE_14_OPENFOAM_MESH_UTILITY_STAGING.md.
