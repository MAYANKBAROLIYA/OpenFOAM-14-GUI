# CFD Workbench — VOF Free-Surface Initialisation and Alpha Patch Roles

**Date:** 9 December 2026  
**Application version:** 0.8.0  
**OpenFOAM target:** Foundation 14  
**Working baseline:** user-uploaded `benchmarks(20261208-203042).zip`  
**Baseline SHA-256:** `bb7a0dd2ac5a68f3112cede3c6c265f2269311d302c230839d92a50e7936da04`

## 1. Baseline decision

The attached 8 December ZIP was a complete application source tree and was used as the implementation baseline. Its SHA-256 differs from the 7 December source package named in the handoff; the newly uploaded 8 December package was preferred as the latest source provided in this conversation. The existing solver implementations and project-first unified case-generation architecture were retained.

Only these implementation files were changed, plus the new documentation file:

- `src/physics/multiphase_model.h`
- `src/physics/multiphase_model.cpp`
- `src/backends/openfoam/vof_case_generator.cpp`
- `src/app/main_window.cpp`
- `tests/multiphase_vof_tests.cpp`
- `docs/VOF_FREE_SURFACE_INITIALISATION_AND_ALPHA_ROLES_2026-12-09.md`

No SIMPLE/PISO/PIMPLE, VOF or Eulerian solver algorithm was rewritten.

## 2. What was implemented

### 2.1 Free-surface initialisation

The VOF initialisation selector now includes:

1. **Uniform** — retained unchanged.
2. **Box region** — retained unchanged.
3. **Horizontal free-surface level** — enter a single `Z` level; no box coordinates are required.
4. **Arbitrary plane** — enter a plane point `(x, y, z)` and normal `(nx, ny, nz)`.

Both plane modes expose the water-side convention: negative or positive signed-distance side. The normal is normalized internally and inverted as needed so the selected side contains phase 1 (water). Zero-length and non-finite normals are rejected by configuration validation; the free-surface level and plane coordinates are also checked for finite values.

The generated alpha `internalField` uses the Foundation 14 `DimensionedFieldFunctions::Surfaces` plane initializer. Foundation documents this as a searchable-surface field initializer that assigns a default value away from surfaces and uses geometric cutting to produce fractional values in elements intersected by the surface. Thus, cells cut by the initial free surface receive geometric fractional alpha values rather than centre-only binary classification.

For a conventional horizontal free surface, the plane point is `(0, 0, Z)` and the normal is `(0, 0, 1)`. With water selected on the negative side, cells below the plane initialize as water and cells above as air.

The GUI includes a mesh-point-bounds preview warning when the plane does not cross the current mesh bounds. This is a warning, not an exact cell-by-cell intersection proof.

### 2.2 Project and case persistence

- Multiphase project configuration schema was advanced to version 2, with version-1 deserialization/migration retained.
- Horizontal level, plane point, plane normal, water-side convention, alpha values, patch role, alpha BC override and lower/upper bounds are serialized and restored.
- `system/cfdw-vof.properties` records initialisation mode, alpha values, free-surface level, plane point, plane normal and water-side convention for case traceability.
- Existing native dictionary edits are not continuously overwritten. A user-triggered Physics Model update updates the owned VOF field/dictionary entries and preserves unrelated dictionary content.

### 2.3 Role-based `alpha.water` boundary conditions

The VOF boundary editor now separates semantic patch role from the actual OpenFOAM alpha-field boundary condition. Patch rows are derived from Engineering Model / mesh patches; no generic patch name such as `hull`, `inlet`, `outlet`, or `top` is assumed.

| Role | Generated alpha condition | Default value behaviour |
|---|---|---|
| Water inlet | `fixedValue` | `uniform 1` |
| Air inlet | `fixedValue` | `uniform 0` |
| Mixed-height inlet | `fixedValue` | Mesh-face nonuniform values computed from the free-surface plane and face-area fractions |
| Outlet | `variableHeightFlowRate` | User lower/upper bounds; default 0 and 1 |
| Atmosphere | `inletOutlet` | Reverse-flow alpha is 0 |
| Wall | `zeroGradient` | No fixed alpha imposed |
| Symmetry | `symmetry` or `symmetryPlane` | Must match actual polyPatch constraint |
| Wedge | `wedge` | Must match actual polyPatch constraint |
| Empty | `empty` | Must match actual polyPatch constraint |
| Cyclic | `cyclic` | Must match actual polyPatch constraint |
| Generic / Automatic | Engineering Model and mesh-topology fallback | Explicit alpha BC override remains available |

The alpha editor exposes `value`, `inletValue`, `lowerBound`, and `upperBound`. Constraint-type mismatches are rejected. Phase-specific roles are never inferred from a patch name. The earlier stale-monitor issue involving a saved `hull` name is not reintroduced into this feature.

The role mapping is a configurable starting point, not a universal boundary-condition law. In particular, a mixed-height inlet should not be assigned a uniform water alpha value over its full height. The user must select roles and conditions appropriate to the actual flow and patch topology.

### 2.4 Mesh-source handling

- Plane internal-field initialization is evaluated by OpenFOAM against the active mesh and is independent of whether the mesh came from Gmsh, native polyMesh or ShipMesher/snappyHexMesh.
- The mixed-height face profile uses native polyMesh contiguous patch-face ranges for native meshes and reconstructed Gmsh face-to-physical-patch associations for Gmsh meshes.
- Updating an existing case reads `constant/polyMesh` when available, otherwise the retained `constant/geometry/source.msh`.
- Updating an existing case now rejects alpha patch names absent from the saved Engineering Model before writing any files.
- A stale patch update is covered by a regression test that verifies the pre-existing `0/alpha.water` is unchanged after rejection.

## 3. Validation performed

### Core build

Configured and built with the repository's `linux-core-validation` CMake preset. The preset builds the core library with the Qt GUI disabled. The final core build completed successfully.

### CTest suite

All 73 registered tests passed in three invocations after the final source/test changes:

- Tests 1–50: 50/50 passed.
- Tests 51–72: 22/22 passed.
- Test 73 (`milestone10_runner_mock_integration`): 1/1 passed when run separately.

The targeted post-change tests also passed:

- `multiphase_vof_contract`
- `multiphase_eulerian_contract`
- `multiphase_ui_integration_structure`

VOF tests cover configuration round-trip, arbitrary plane persistence, side inversion and normal normalization, horizontal plane field generation, arbitrary plane field generation, role mapping, mixed-height values on test meshes, Gmsh physical-patch face association, native-polyMesh case updates, and stale-patch rejection without file modification.

The milestone-10 runner integration test uses fake Foundation tools; it is a mock integration test and is not evidence of a real CFD run.

## 4. Not validated in this environment

The following have **not** been demonstrated and must not be treated as passed:

- Windows MSVC + Qt GUI compilation or application launch. Qt 5/6 development headers were not available in this Linux environment; the GUI target was disabled in the core validation preset.
- Actual OpenFOAM Foundation 14 parsing/execution of a generated case with `foamRun`. Neither `foamRun` nor `foamVersion` was installed in this environment.
- A real Gmsh-to-OpenFOAM conversion followed by a `foamRun` using a mixed-height inlet face-value list. The mixed profile is generated in the reconstructed Gmsh face order; its exact face-order correspondence after the target Foundation 14 `gmshToFoam` conversion still requires target-machine validation.
- A GUI interaction/runtime test of the new fields. The structural UI integration test passed, but this does not replace a Windows Qt build and GUI test.

The internal cut-cell plane initializer is based on the Foundation 14 documented API, but a real solver run is still required for end-to-end proof in the user's WSL2 installation.

## 5. Target-machine smoke-test sequence

After installing the updated source and building the Windows application with its Qt 6.12/MSVC toolchain:

1. Open a project with a Gmsh or native polyMesh VOF mesh.
2. Select **Horizontal free-surface level**, enter `Z = 4.0 m`, keep water on the negative side, and generate the case.
3. Inspect `0/alpha.water` and confirm `internalField` uses `type surfaces;`, `point (0 0 4);`, and `normal (0 0 1);`.
4. Run the case using Foundation 14 `foamRun` and inspect initial alpha values / interface location.
5. Repeat with an arbitrary plane, non-unit normal, and water on the positive side.
6. Test water-only, air-only, outlet, atmosphere, wall and constraint roles on patches with arbitrary names.
7. For a mixed-height Gmsh inlet, run mesh conversion and confirm the number/order of nonuniform alpha values matches the converted patch faces before launching `foamRun`.
8. Save/reopen the project and confirm mode, plane and patch roles are restored.

## 6. Foundation 14 references

- `DimensionedFieldFunctions::Surfaces` namespace/class description and Foundation 14 API:  
  https://cpp.openfoam.org/v14/namespaceFoam_1_1DimensionedFieldFunctions.html
- `Surfaces` class source and plane example (documents `type plane`, `point`, `normal`, and geometric fractional cutting):  
  https://cpp.openfoam.org/dev/Surfaces__DimensionedFieldFunction_8H_source.html
- Foundation 14 `variableHeightFlowRate` alpha patch-field API:  
  https://cpp.openfoam.org/v14/classFoam_1_1variableHeightFlowRateFvPatchScalarField.html
- Foundation 14 `inletOutlet` API:  
  https://cpp.openfoam.org/v14/classFoam_1_1inletOutletFvPatchField.html

---

**Release status:** source implementation and core regression validation complete; Windows GUI and Foundation 14 runtime smoke testing remain outstanding.
