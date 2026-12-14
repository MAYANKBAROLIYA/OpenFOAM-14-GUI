# Change report — manual OpenFOAM case scaffold and CAD XYZ triad

Baseline: user-supplied CFD Workbench 0.8.0 source archive `benchmarks(20261126-214540).zip`.

## Implemented

### 1. Blank OpenFOAM case generation without a mesh

When **Generate OpenFOAM Case** is invoked with no loaded mesh, the GUI now presents an explicit generation-mode dialog:

- **Create Blank Case Scaffold** is the default action.
- The blank scaffold is the only no-mesh case-generation choice. The old **Generate Poiseuille Reference Case…** UI action has been removed.
- The pressure-driven Poiseuille mode has also been removed from the legacy channel dialog. Its analytical reference data and comparator remain internal regression/benchmark assets, not a Workbench case-generation option.
- VOF/Eulerian projects receive the blank scaffold route and do not fall back to a single-phase reference generator.

The blank scaffold is generated under the project `case/<case-name>/` directory. It does not use `results/` and does not move or modify any existing case or results directory. A non-empty destination is rejected to protect user data.

The scaffold contains:

- `0/`
- `constant/`
- `constant/triSurface/`
- `system/`
- `system/functions/`
- `system/include/`
- `system/controlDict` configured for mesh preparation (`application blockMesh;`)
- `system/blockMeshDict` with clearly marked TODO sections for user-defined vertices, blocks, grading and patches
- `README_CFDWORKBENCH_SCAFFOLD.md`
- `.cfdworkbench-scaffold` metadata marker

No Poiseuille geometry, CFD mesh, solver selection, `0/U`, pressure or alpha fields, physical properties, `fvSchemes` or `fvSolution` are fabricated. This is intentionally a manual scaffold, not a solver-ready case.

After generation, the Native OpenFOAM Case Files browser opens at `system/`, where the user can author `blockMeshDict`. The existing **Mesh → Run blockMesh** and **Check Mesh** workflows remain the intended mesh-preparation path. The existing configured-mesh case generation paths are unchanged.

The Run Simulation path now recognizes this scaffold and refuses to start a solver until a complete `constant/polyMesh` exists and the user has changed `controlDict` from the mesh-preparation setting to `foamRun` with the appropriate Foundation 14 solver module and completed solver-specific dictionaries/fields.

### 2. CAD/mesh viewport XYZ orientation triad

The viewport now draws a fixed-size orientation triad in both empty and populated view states:

- X: red
- Y: green
- Z: blue

The displayed positive-axis directions follow the viewport yaw/pitch camera rotation. The triad deliberately ignores model translation, fit scale, zoom and pan, so its position and size remain stable while manipulating CAD geometry. It is anchored at the lower-left of the viewport, with status text shifted right to avoid overlap.

## Files changed

- `CMakeLists.txt`
- `cmake/ProjectSettings.cmake`
- `src/app/main_window.cpp`
- `src/backends/openfoam/case_scaffold_generator.h` (new)
- `src/backends/openfoam/case_scaffold_generator.cpp` (new)
- `src/ui/viewport_placeholder.h`
- `src/ui/viewport_placeholder.cpp`
- `tests/case_scaffold_generator_tests.cpp` (new)
- `tests/blank_case_and_orientation_triad_structure_test.py` (new)

## Validation performed in this environment

- CMake configure completed successfully with GUI disabled and OCCT disabled.
- C++ Release core build completed successfully.
- Final portable Release CTest suite re-run on 2 December 2026: **68/68 passed**.
- ShipMesher pytest suite: **9/9 passed**.
- ShipMesher CLI generation smoke test: passed; generated a 944-triangle hull STL plus the mesh dictionaries and JSON progress events.

The actual Windows Qt/VTK GUI and OpenFOAM Foundation 14 solver runtime remain target-machine validation items. See `FINAL_REVIEW_AND_VALIDATION_2026-12-02.md` for exact boundaries and commands.

## Not validated here

- Qt6 was not installed in this Linux build environment. Therefore the Windows Qt GUI target was not compiled, and the orientation triad was source-checked but not visually exercised in a running Windows GUI.
- OpenFOAM Foundation 14 was not installed in this environment. No actual `blockMesh`, `checkMesh`, VOF/Eulerian or ship CFD simulation was run.
- No CFD accuracy/performance benchmark is claimed. The blank scaffold intentionally has no geometry or physics setup to benchmark.

For final acceptance, build on the target Windows/MSVC/Qt machine, visually inspect the triad in CAD and mesh view, create a test blank case, edit `system/blockMeshDict`, run `blockMesh` and `checkMesh`, and only then add solver dictionaries and run a physical test case.
