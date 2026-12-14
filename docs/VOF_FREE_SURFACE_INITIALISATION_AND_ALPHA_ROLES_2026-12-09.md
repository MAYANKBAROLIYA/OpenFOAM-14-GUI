# VOF free-surface initialisation and alpha boundary roles

## Overview

The VOF Physics Model supports four internal-field initialisation modes:

- **Uniform**: one alpha value throughout the mesh.
- **Box region**: the existing axis-aligned box-region initialiser.
- **Horizontal free-surface level**: water/phase-1 below or above a specified `Z` level.
- **Arbitrary plane**: water/phase-1 on the selected signed-distance side of a plane defined by a point and normal.

The horizontal-level mode is a shortcut for a plane through `(0, 0, Z)` with normal `(0, 0, 1)`. For both plane modes, the user selects whether water occupies the negative or positive signed-distance side. The normal is normalized before output; a zero normal is rejected by configuration validation.

Coordinates are interpreted in the active mesh coordinate system. The current controls label coordinates in metres and the application workflow is SI-oriented; imported geometry must therefore be scaled to metres before case generation if it is not already in SI units.

## Geometric cut-cell initialisation

The plane modes write Foundation 14's `DimensionedFieldFunctions::Surfaces` form in the `internalField` entry of the alpha field. It uses a searchable plane, assigns the phase-1 value on the selected side, assigns the background value on the other side, and uses geometric cutting to produce fractional alpha values in cells intersected by the plane. This is not cell-centre-only classification.

For example, with a +Z normal and water on the negative side, cells below the plane start as water, cells above as air, and cells crossed by the free surface receive fractional values. A horizontal level of `Z = 4.0 m` does not require a box min/max input.

The application stores the mode, level/plane point, plane normal, water-side convention and alpha values in project multiphase configuration. It also writes the active initialisation parameters to `system/cfdw-vof.properties` for case traceability. Updating the existing case writes the generated alpha field only when the user explicitly applies the Physics Model update; it does not continuously overwrite native dictionary edits.

## Alpha patch roles

The alpha boundary table is populated from the current Engineering Model / mesh patch list. The semantic role is independent of the patch name. No generic `hull`, `inlet`, `outlet`, or `top` name is assumed.

| Role | Generated Foundation 14 alpha condition | Initial value behaviour |
|---|---|---|
| Water inlet | `fixedValue` | `uniform 1` |
| Air inlet | `fixedValue` | `uniform 0` |
| Mixed-height inlet | `fixedValue` | Nonuniform face values computed from the selected free-surface plane and face polygon area fractions |
| Outlet | `variableHeightFlowRate` | User lower/upper bounds, defaulting to 0 and 1 |
| Atmosphere | `inletOutlet` | Reverse-flow alpha is 0 |
| Wall | `zeroGradient` | No fixed alpha value is imposed |
| Symmetry | `symmetry` or `symmetryPlane` | Must match the mesh constraint type |
| Wedge | `wedge` | Must match the mesh constraint type |
| Empty | `empty` | Must match the mesh constraint type |
| Cyclic | `cyclic` | Must match the mesh constraint type |
| Generic / Automatic | Existing Engineering Model and mesh-topology fallback | User can select an explicit alpha BC override |

The alpha BC override is separate from the semantic role. The user can override the suggested Foundation condition and edit `value`, `inletValue`, `lowerBound`, and `upperBound`. Constraint conditions are checked against the actual mesh polyPatch type. Phase-specific inlet roles are not inferred from patch names.

The suggested role mapping is a starting point, not a universal physical rule. In particular, a full-height inlet that admits both air and water should use a mixed profile or a separately modelled water/air inlet arrangement; it should not receive a uniform water alpha value over its full height. Outlet and atmosphere conditions should be chosen according to the problem's flow direction and boundary design.

## Mesh-source behaviour

- Plane internal-field initialisation is independent of mesh source because OpenFOAM evaluates the plane against the active mesh.
- Mixed-height face profiles are constructed from the mesh faces and their patch associations. Native polyMesh uses its boundary-face ranges. Gmsh uses reconstructed face-to-physical-patch associations rather than treating physical groups as contiguous face ranges.
- Updating an existing generated case reads the native `constant/polyMesh` when present; otherwise it can read the retained `constant/geometry/source.msh` for the Gmsh-backed case.
- A missing mixed-inlet mesh, missing patch, or stale alpha patch definition produces a direct error before case files are changed.

The Gmsh mixed-inlet profile is generated in the reconstructed Gmsh face order. Its exact face-order compatibility with the target Foundation 14 `gmshToFoam` conversion has not yet been demonstrated by an actual `foamRun` case in this environment. Validate that workflow on the target Windows/WSL installation before relying on mixed-inlet profiles for production runs. The internal plane cut-cell initialisation does not have this face-list dependency.

## Validation and limitations

Automated tests cover configuration serialization/deserialization, horizontal and arbitrary planes, normal normalization and side inversion, generated `surfaces` field syntax, water/air inlet role defaults, mixed-inlet profile values on generated test meshes, the Gmsh patch-index mapping, native-polyMesh update, stale patch rejection and preservation of unrelated native dictionary edits.

The UI preview checks whether the plane crosses the mesh point bounds. This is a lightweight warning, not a complete geometric intersection test against every cell. A plane can intersect the global point bounds while not cutting a disconnected or highly concave fluid region.

Foundation 14 API documentation for `Surfaces` states that intersected elements receive fractional values through geometric cutting. The environment used for this source validation did not include an OpenFOAM `foamRun` executable or Qt development SDK. Consequently, the Foundation 14 runtime parsing of the generated case, mixed-profile ordering after `gmshToFoam`, and native Qt GUI compilation/launch remain target-machine validation items.
