# Milestone 8 — Embedded CFD Visualization

**Application version:** 0.8.0  
**Source branch:** `milestone-7-solver-monitoring` (M7 cumulative working tree preserved)  
**Next milestone:** M9 — Quantitative Post-processing

## Objective

Add an ANSYS Fluent-style, in-application results viewer for actual OpenFOAM output without replacing the existing CAD/mesh viewport or changing the solver backend. The viewer is a dedicated `Results` tab in the central viewport tab widget.

## Delivered implementation

### 1. Separate embedded Results viewport

- Added the `ResultsViewport` widget interface and an embedded VTK implementation.
- Kept the existing `ViewportPlaceholder` as the `Geometry / Mesh` tab. It is not replaced by the older incompatible VTK viewport prototype.
- Added Results menu actions to load a result case, show the Results tab and clear loaded results.
- Added a VTK-disabled UI fallback. The normal Qt Widgets application remains buildable without VTK; strict M8 builds can require VTK at configure time.
- On solver completion the Results reader refreshes the loaded case, so newly written time directories can be discovered without reselecting the case.

### 2. Actual OpenFOAM data loading

- Uses `vtkOpenFOAMReader` against the selected case's standard `.foam` marker.
- Discovers numeric time directories and available `p`, `p_rgh` and `U` fields.
- Loads snapshots on a worker thread and transfers results to the Qt UI thread using queued invocation. Stale asynchronous requests are rejected using request-generation IDs.
- Does not fabricate result arrays or modify OpenFOAM dictionaries/fields. If the conventional `<case-name>.foam` marker is missing, it creates an empty marker file because that is the VTK reader entry point.
- Supports selecting a written simulation time and refreshing the latest time. A live refresh option periodically re-reads the current case.

### 3. Scalar fields and contour display

- Available fields: pressure `p`, modified pressure `p_rgh`, velocity magnitude `|U|`, and velocity components `Ux`, `Uy`, `Uz` derived from the actual `U` vector.
- Surface colour mapping with a scalar legend, min/max display, automatic range and validated manual range.
- Colour-map choices include Rainbow, Blue-to-Red and Grayscale.
- Filled scalar-colour surface with contour isoline overlay, ordinary surface and wireframe-mesh display modes.

OpenFOAM incompressible pressure is commonly kinematic pressure. The viewer labels `p` and `p_rgh` accordingly and does not silently multiply by density.

### 4. Vector and streamline display

- Velocity vector glyphs with sampling-density and scale controls.
- Streamline tracing from a configurable seed line, with seed X fraction and Y-span controls, forward/backward/both direction, and maximum integration length.
- Vector and streamline overlays are hidden in boundary-only mode because they are computed from the internal flow field.

### 5. Boundaries, camera and inspection

- Boundary patch discovery and a checkable patch list, with Show All / Hide All controls.
- A `Boundary patches only` display mode isolates the selected patch geometry; it explicitly disables the internal mesh reader block so that the internal mesh's exterior does not mask the patch filter.
- Surface, filled-contour and wireframe modes retain the internal mesh. The UI tooltip explains this difference.
- Camera presets: isometric, ±X, ±Y, top and bottom; Fit; normal VTK mouse camera interaction (rotate/pan/zoom).
- Cell picking reports selected cell/point information in the Results status area.

### 6. Explicit 2D and 3D handling

The case inspector detects the standard OpenFOAM planar-mesh convention: one cell through the thin direction and an `empty` front/back boundary patch. That classification is based on the parsed `constant/polyMesh/boundary` file after stripping line and block comments. It does not mistake commented-out `type empty;` text for an actual patch.

For a detected 2D case the Results viewport selects a top (+Z) camera automatically. The same scalar, vector, streamline, time and patch controls are available. 3D cases retain a 3D isometric initial camera.

This is 2D **result visualization** for valid OpenFOAM cases. It does not claim that the entire upstream CAD face-selection, 2D mesh-generation and boundary-condition workflow has been completed; those gaps remain in the improvement backlog. The repository's existing `examples/PoiseuilleChannel` is a 2D one-cell-thick `empty`-patch reference case suitable for target-machine testing.

### 7. Consistent engineering tree icons

Replaced the generic Qt file/folder icons in the Simulation Tree with a consistent custom-painted icon family. Geometry/CAD entities, mesh, boundaries, physics/materials, solution/solver, run, result fields, forces and animation nodes have semantic glyphs and category accents. The CAD viewport and tree behaviours are otherwise retained.

## Main implementation files

| File | Purpose |
|---|---|
| `src/ui/results_viewport.h` | Results viewport contract |
| `src/ui/results_viewport_vtk.cpp` | VTK OpenFOAM reader, data pipeline and embedded UI |
| `src/ui/results_viewport_stub.cpp` | VTK-disabled fallback |
| `src/backends/openfoam/visualization_case.h/.cpp` | Read-only OpenFOAM case/time/field/2D inspection |
| `src/app/main_window.h/.cpp` | Results tab, menu actions, load/clear/solver-refresh wiring |
| `src/ui/simulation_tree_widget.cpp` | Custom engineering icon set |
| `tests/visualization_case_tests.cpp` | Portable case-inspection contracts |
| `tests/milestone8_visualization_structure_test.py` | M8 source/UI integration contract |
| `CMakeLists.txt` | Optional/required Qt6-enabled VTK selection |

## Preservation guarantees

- The existing CAD/mesh viewport remains a distinct tab and the original viewport implementation stays linked.
- M0–M7 source and working-tree changes received in the uploaded archive were preserved. No reset, rebase, or destructive source clean was performed.
- Existing WSL `/tmp` staging, OpenFOAM process controls, M5 nested patch typing correction and M7 monitor wiring were not intentionally rewritten by M8.
- VTK remains optional for a Widgets-only fallback build, but M8 native result rendering requires a Qt 6-enabled VTK SDK.

## Acceptance boundary

Portable C++ tests validate the case inspector, including 2D/3D detection. Source-structure tests validate the UI wiring and the presence of the intended VTK pipeline. The native Qt/VTK application and actual OpenFOAM field loading still require acceptance on the user's Windows/WSL machine; see `docs/MILESTONE_08_VERIFICATION.md`. No real 2D/3D visualization benchmark is claimed by the portable test run.
