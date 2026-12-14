# M14 — Foundation 14 mesh-utility execution and snappyHexMesh preflight

## Scope

This is a targeted correction to the supplied M13 source snapshot. It does not
change the CFD solver, M5 Gmsh conversion algorithm, M12 boundary-condition
model, or M13 workflow/task structure.

## Corrections

- `blockMesh` is invoked without `-overwrite`. Foundation 14's `blockMesh`
  utility does not expose that option; it cleans/rebuilds `constant/polyMesh`
  by default (and provides `-no-clean` for the opposite behaviour).
- `snappyHexMesh` is invoked without `-overwrite`. The Foundation 14 source
  registers `-noOverwrite` (not `-overwrite`) and, by default, writes the
  refined mesh back to the existing mesh location. The GUI retains an explicit
  overwrite confirmation before starting it.
- Case-scoped OpenFOAM utilities now use a dedicated WSL launcher. When the
  selected Windows case path contains whitespace, the runner copies the case
  to an ext4 `/tmp/cfdw-mesh-utility.*` staging directory, invokes the utility
  there with argv-preserved arguments, and copies only utility-owned outputs
  back.
- Mesh copy-back is transactional: the newly generated `constant/polyMesh`
  is copied to a candidate path first, the old mesh is kept as a rollback
  directory until the replacement succeeds, and utility failure leaves the
  original mesh in place. Failed staged runs retain the utility log, relevant
  dictionary and partial mesh under `.cfdworkbench/failed-runs`.
- `surfaceFeatureExtract` synchronizes `constant/triSurface`; `foamPostProcess`
  synchronizes post-processing and numeric time outputs; `foamToVTK`
  synchronizes VTK results. Mesh utilities synchronize `constant/polyMesh`.
- The GUI checks that `constant/triSurface` contains STL, OBJ or VTK surface
  geometry and rejects a mesh containing an `empty` boundary patch before
  launching snappyHexMesh. It also requests confirmation because Foundation 14
  overwrites the existing mesh by default. Foundation snappyHexMesh requires a fully 3-D
  background mesh; the planar 2-D lid-driven-cavity mesh is not a valid input.
- The GUI does not yet generate a `snappyHexMeshDict` or automatically export
  arbitrary CAD into STL/OBJ. The user must supply the surface and a valid
  Foundation 14 dictionary. For Foundation 14, a triangulated-surface entry
  uses `type triSurface;` plus `file "body.stl";` (not the OpenCFD-style
  `triSurfaceMesh` spelling). The dictionary must also contain valid
  `castellatedMeshControls`, `snapControls`, `addLayersControls`, and
  `meshQualityControls`, with a correct `locationInMesh`/`locationsInMesh`.
  The GUI verifies that a supported surface file exists, but the utility itself
  remains the authority on dictionary and geometry validity.

## Validation

- A C++ regression exercises the actual generated Bash wrapper using a mock
  `snappyHexMesh` executable and a path containing spaces. It verifies success
  copy-back, preservation of original CAD/Workbench files, argument passing,
  non-zero exit propagation, rollback of the original mesh and retained
  failure diagnostics.
- A Python source-structure test verifies GUI command options, the 3-D
  preflight, the staged utility runner and copy-back/rollback paths.
- These tests do not replace execution against the user's installed OpenFOAM
  Foundation 14. Native Windows Qt GUI build and live WSL/OpenFOAM mesh runs
  remain target-machine acceptance items.
