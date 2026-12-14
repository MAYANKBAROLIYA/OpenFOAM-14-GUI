# CFD Workbench — Milestone 3 Verification Report

**Date:** 22 November 2026
**Source checkpoint:** cumulative Milestones 0–3
**Application version:** 0.8.0
**Scope:** portable-core compile, automated tests, parser fixtures, source-structure checks and packaging preparation.

## 1. Portable CTest matrix

All configurations were built from the final Milestone 3 source state and run sequentially with a 20-second per-test timeout.

| Toolchain/configuration | CTest result |
|---|---:|
| GCC 14.2 Debug (`linux-core-validation`) | **25/25 passed** |
| GCC 14.2 Release (`linux-core-release`) | **25/25 passed** |
| GCC ASan + UBSan Debug (`build/linux-asan`) | **25/25 passed** |
| Clang 17 Debug (`build/linux-clang`) | **25/25 passed** |

The CTest suite includes the core contract, independent CAD fixture validation, phase source-structure checks, milestone integration checks, the Gmsh meshing contract, mesh I/O contract, physics configuration, solver execution, monitoring, visualization inspection and process-control smoke test.

## 2. Direct C++ contract checks

| Executable | Result |
|---|---:|
| `cfdworkbench_core_tests` | 125 checks passed |
| `cfdworkbench_cad_geometry_tests` (OCCT-disabled path) | 16/16 passed |
| `cfdworkbench_gmsh_meshing_tests` | 55 checks passed |
| `cfdworkbench_mesh_io_tests` | 49 checks passed |
| `cfdworkbench_physics_configuration_tests` | 51 passed, 0 failed |
| `cfdworkbench_solver_execution_tests` | 35 passed, 0 failed |
| `cfdworkbench_solver_monitoring_tests` | 27 passed, 0 failed |
| `cfdworkbench_visualization_case_tests` | 15/15 passed |
| **Total** | **373 direct checks passed** |

The independent Python OCP fixture validation test passes **5/5** CAD fixtures. This is not equivalent to compiling the application's native C++ OCCT path.

## 3. M3 cases covered

- Gmsh argument construction for 2D/3D selection, MSH 4.1 ASCII output, algorithm, element order, size/curvature/scale controls, optional optimization and paths with spaces.
- CAD `.geo` wrapper generation for supported solid CAD extensions.
- STL `.geo` wrapper generation and its closed single-shell assumptions.
- Rejection of invalid option combinations, unsupported dimensions and extension mismatches, identical input/output, missing/empty output, wrong-dimensional result and malformed mesh structure.
- Safe temporary-output commit and preservation/rollback of an existing destination file.
- Reconstructed external faces for tetrahedron, hexahedron, prism and pyramid families.
- Degenerate/non-manifold screening and physical volume-region coverage.
- Boundary patch coverage and rejection of missing or multiple external patch assignments for solver-ready acceptance.
- Quadratic tetrahedron/triangle6 boundary association using corner topology.
- MSH 4.1 multiple-physical-membership preservation for inspection and strict solver-ready rejection.
- UI source-structure coverage for Gmsh dialog/action and main workflow wiring.

## 4. Environment inspection and unavailable integration tools

The validation host did not contain the Gmsh executable, Python Gmsh module, Qt 6 SDK, Windows/MSVC runtime, `wsl.exe`, or OpenFOAM Foundation 14. Consequently, the following checks could not be performed in this environment:

| Acceptance item | Status |
|---|---|
| Portable C++ services / tests | Passed |
| Gmsh argv and wrapper generation tests | Passed |
| ASCII MSH parser/topology/patch tests | Passed |
| Actual `gmsh` invocation | Not run — executable unavailable |
| Actual rectangular duct MSH generation | Not run |
| Qt/MSVC GUI compilation/runtime | Not run — target toolchain unavailable |
| OCCT-enabled native C++ CAD build | Not run — C++ OCCT SDK unavailable |
| Foundation 14 `gmshToFoam` | Not run — WSL/FOAM unavailable |
| Foundation 14 `checkMesh` | Not run — WSL/FOAM unavailable |
| CFD run / benchmark | Not run |

## 5. Required target-machine acceptance

On the user's existing Windows 11/MSVC 2022/Qt 6.12 installation:

1. Configure with the existing Qt6 kit and compatible MSVC x64 OpenCASCADE development package.
2. Build Debug and Release; ensure CMake detects OCCT where enabled.
3. Launch the application and import a CAD solid.
4. Use Geometry → Generate Gmsh Mesh with `examples/meshing/rectangular_duct.geo` (or a closed STEP duct) and a modest first-order size.
5. Confirm Gmsh creates a 3D MSH 4.1 ASCII mesh containing `fluid`, `inlet`, `outlet`, `walls` groups.
6. Inspect cell-family counts and patch coverage in the UI; save and reopen the project.
7. Convert the MSH using Foundation 14 `gmshToFoam` and run Foundation 14 `checkMesh`.
8. Confirm all four expected patch names and record the complete `checkMesh` report.

Do not declare M3 target-machine acceptance complete until this succeeds. The local screening logic is not a substitute for Foundation 14 `checkMesh`.
