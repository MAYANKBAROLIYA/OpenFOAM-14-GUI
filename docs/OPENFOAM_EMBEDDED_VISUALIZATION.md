# Embedded OpenFOAM Results Visualization

The Results viewport is available as the central **Results** tab. It is intended for post-run inspection and does not modify the numerical case.

## Build requirement

The native result reader is compiled only when CMake finds VTK 9.2+ built with Qt 6. The Qt and VTK libraries must target Windows x64 and a compatible MSVC 2022 v143 toolset. For the M8 acceptance build, require VTK so configuration cannot silently choose the fallback:

```powershell
cmake --preset windows-msvc2022 `
  -DCFDWORKBENCH_QT_ROOT="C:/Qt/6.12.0/msvc2022_64" `
  -DVTK_DIR="C:/path/to/VTK/lib/cmake/vtk-9.3" `
  -DCFDWORKBENCH_ENABLE_VTK=ON `
  -DCFDWORKBENCH_REQUIRE_VTK=ON
cmake --build --preset windows-debug --parallel 4
ctest --preset windows-debug
```

If VTK is not installed, the Qt application still builds (if Qt Widgets is available), but the Results tab displays an explicit VTK requirement message and cannot load result fields. This preserves the existing CAD/mesh workflow.

## Load a case

1. Run the case in OpenFOAM and ensure it contains `system/controlDict`, `constant/polyMesh/{points,faces,owner,neighbour,boundary}` and at least one numeric time directory with `p`, `p_rgh` or `U`.
2. In CFD Workbench choose **Results → Load OpenFOAM Results…**.
3. Select the OpenFOAM case directory (not its `constant` or time subfolder).
4. The Results tab loads the latest available time and populates the available field/time/patch selectors.

VTK's OpenFOAM reader uses the conventional empty `<case-name>.foam` marker in the case root. The viewer creates this marker if it is absent. It does not rewrite `controlDict`, field files, the mesh, or time directories.

## Controls

- **Field:** `p`, `p_rgh`, `|U|`, `Ux`, `Uy`, `Uz` where present.
- **Time:** choose an available result time; **Refresh** re-discovers newer output; the optional live refresh periodically checks the case.
- **Display:** Surface; Filled contours (scalar-coloured surface plus isolines); Wireframe mesh; Boundary patches only.
- **Camera:** Isometric, ±X, ±Y, Top +Z, Bottom −Z; Fit; VTK mouse interaction provides rotate/pan/zoom.
- **Vectors:** show velocity glyphs; control sample count and scale.
- **Streamlines:** enable tracing, choose forward/backward/both, maximum length and seed-line location/span.
- **Colour scale:** choose map, automatic or manual min/max and legend visibility.
- **Boundary patches:** select individual patch arrays or use Show All / Hide All. To see only checked boundary patches, set Display to Boundary patches only. The ordinary surface/contour/wireframe views retain the internal mesh.
- **Selection:** click geometry to inspect cell/point identifiers in the status area.

## 2D OpenFOAM cases

A standard OpenFOAM 2D case is still represented by a 3D mesh with one cell through the thin direction. Its front/back patch is declared `type empty;`. The case inspector detects this patch from `constant/polyMesh/boundary`, labels the case 2D and automatically uses the top (+Z) camera. The same results fields and controls are available.

A convenient reference is `examples/PoiseuilleChannel`: 400 × 40 × 1 cells, a 0.001 m extrusion and an `empty` `frontAndBack` patch. Run its `Allrun` under OpenFOAM Foundation 14 before selecting it in the Results viewer. Its checked-in `reference_profile.csv` is an analytical reference, not solver output.

This M8 feature covers visualization of valid OpenFOAM 2D and 3D result cases. It does not complete the separate upstream CAD face/named-selection, 2D meshing and boundary-condition editor work.

## Data interpretation notes

- `p` and `p_rgh` are displayed as stored by the solver. In incompressible OpenFOAM cases these are normally kinematic pressure; the viewer does not multiply by density.
- `|U|`, `Ux`, `Uy` and `Uz` are derived from the loaded `U` vector. They are not separately written into the case.
- Missing fields are not fabricated. Only arrays reported by the reader are offered.
- The reader snapshots are loaded asynchronously. A newer UI request invalidates stale queued results so an older time cannot replace a more recent selection.
