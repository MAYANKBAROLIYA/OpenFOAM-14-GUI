# Milestone 16 — 2D conversion contract and project-first editor routing

## Scope

This update is based on the source ZIP supplied after the user's Windows/WSL run.
It addresses the two defects visible in that run:

1. Foundation 14 `checkMesh` accepted the 2D extrusion and reported `Mesh OK`,
   but Workbench's physical-group validator rejected the generated `frontAndBack`
   patch as an unexpected physical boundary.
2. Simulation Tree actions could open a folder picker for an OpenFOAM case even
   when the project had no geometry, mesh, or generated case.

## Changes

### 2D physical-group contract

`ThreeDCaseGenerator::validateConvertedMesh` now accepts an explicit
`allowGeneratedEmptyFrontAndBack` argument. The GUI supplies `true` when the
source mesh is topological dimension 2.

When enabled, the validator treats exactly the generated `frontAndBack` patch
as a synthetic dimensionality patch. It validates that the patch type is
`empty` and that it has faces, but does not compare it against the Gmsh physical
curve list or count it as an unexpected physical group. All original physical
patches still have their names, mesh types, and face counts checked. Other
unexpected patches remain errors. Genuine 3D validation keeps the default
`false` and still rejects an unsolicited `frontAndBack` patch.

### Project-first editor routing

- `momentumTransport` and other patch-dependent physics actions now explain
  that geometry/mesh is required when neither a mesh nor an active generated
  case exists. They no longer open a case-folder picker as a fallback.
- `fvSchemes` no longer asks the user to select a case before one exists. It
  routes to the project-level simulation setup, which persists steady/transient
  and pressure-velocity coupling/time-control intent. Native `fvSchemes`
  dictionary editing remains case-backed and is available after generation.
- `controlDict` routes to project-level simulation setup before case generation.
- `fvSolution` already routed to project-level simulation setup when no case
  existed; that behaviour is retained.
- Native OpenFOAM dictionary actions no longer implicitly request an existing
  case. They explain that native dictionary editing becomes available after
  case generation.

This deliberately preserves the distinction between project intent and
case-native dictionary editing. The project-level setup is not a full arbitrary
pre-case editor for every `fvSchemes` entry; the case generator still writes
its supported defaults. A dedicated project-persisted numerical-scheme editor
is a separate remaining feature, not claimed as completed here.

## Validation

- Linux Release portable C++ foundation build completed.
- The 2D extrusion contract test passed.
- The converted-mesh validator and existing 3D contract test passed.
- The updated Simulation Tree/editor routing structure test passed.
- All 50 registered tests passed when the slow benchmark and mock-runner tests
  were executed separately; the complete single `ctest` invocation repeatedly
  timed out while reaching test 49 in this environment. The remaining tests
  passed individually.
- The Qt GUI was not compiled in this Linux environment. The Windows/MSVC
  Release build and live Foundation 14 conversion must still be performed on
  the user's machine.

## Target-machine acceptance

1. Rebuild Windows Release using the existing Qt 6.12 / VTK 9.4.2 / OCCT
   installation.
2. Open a project with no geometry and click `momentumTransport`, `fvSchemes`,
   `fvSolution`, `controlDict`, and a native dictionary entry. Confirm that
   none opens a case-folder picker. Project-level setup should be offered where
   applicable; patch-dependent physics should explain the geometry/mesh
   prerequisite.
3. Open the existing 2D cylinder project and rerun conversion/checkMesh.
4. Confirm that the original physical patches are validated and
   `frontAndBack` is accepted as the synthetic `empty` patch.
5. Run a solver only after the case dictionaries and boundary assignments
   have been inspected.
