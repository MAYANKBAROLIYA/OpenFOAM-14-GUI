# CFD Workbench M17.3 — Phase 6–7 Completion Handoff

**Application version:** 0.8.0 (M17.3 source baseline retained)  
**Milestone:** Phase 6 shared workflow and regression; Phase 7 repeatable Windows source/build/test package  
**Date:** 26 November 2026  
**Input source:** user-uploaded `benchmarks(10).zip`  
**Package type:** complete source overlay for the existing project, not a prebuilt executable or final friend installer

## 1. Release decision and validation boundary

The Phase 6 source integration and Phase 7 build/test packaging workflow are implemented. The portable C++ Debug and Release builds completed, and the complete 60-test CTest suite passed in both configurations.

This development host does not have Windows/MSVC 2022, Qt 6.12, a Qt-enabled VTK SDK, WSL2, or OpenFOAM Foundation 14 installed. Therefore this report does **not** claim that the changed Qt MainWindow code or VTK renderer compiled on Windows, that the GUI was launched from this updated source, or that real Foundation 14 VOF/Eulerian simulations ran. Phase 7 is complete as a source-overlay and target-machine validation workflow; final Windows/WSL product acceptance remains pending.

The pre-existing single-phase generator remains a separate branch. Phase 6 changes extend shared model routing/case discovery and preserve the existing single-phase branch in source and portable regression contracts.

## 2. Phase 6 implementation

### 2.1 2D extrusion to multiphase case generation

- The `generateOpenFoamCase()` entry now accepts a planar 2D source mesh for VOF/Eulerian as well as imported 3D meshes; unsupported mesh dimensions still fail early.
- The 2D path reads the saved `mesh/OpenFOAM_2D_Extruded.msh` and `.openfoam_2d_extrusion.ini`, verifies that the source mesh file identity/size/modified-time is unchanged, checks that the saved extrusion is a 3D Gmsh mesh, and uses that exact mesh for validation and generation.
- The saved converted engineering model is loaded from extrusion metadata. VOF/Eulerian project model selection must match the serialized multiphase configuration.
- The 2D branch dispatches to `VofCaseGenerator` or `EulerianCaseGenerator` when those models are selected. The existing single-phase branch still dispatches to `ThreeDCaseGenerator` using the saved extrusion.
- The user does not enter an artificial extrusion Z coordinate for planar VOF box initialization. The VOF box Z minimum/maximum are derived from the actual saved extrusion mesh bounds.
- For the XY planar mesh convention, the legacy default gravity `(0,0,-9.81)` is migrated to `(0,-9.81,0)`. A non-zero gravity Z component is rejected for a 2D XY case.
- Multiphase runs are constrained to the existing implemented transient/PIMPLE, laminar workflow. The GUI dialog values that passed validation (time mode, coupling, ddt/gradient/convection/laplacian/interpolation schemes, time step, write interval and correctors) are persisted back into the project before case generation, consistent with the imported-3D workflow.

### 2.2 Phase-aware monitoring and output locations

- The 2D VOF monitor field set uses `p_rgh`, `U`, and the selected `alpha.<phase>` field.
- The 2D Eulerian monitor field set includes `p_rgh` and each configured phase's `alpha.<phase>`, `U.<phase>`, and `e.<phase>` fields.
- Multiphase pressure-drop monitoring selects `p_rgh`.
- Eulerian flow monitoring uses the selected first-phase `alphaRhoPhi.<phase>` flux where the project requests flow-rate/mass-balance monitoring.
- Legacy single-phase force-coefficient monitor installation remains restricted to the single-phase branch; no unvalidated mixture-integrated Cd/Cl formulation is claimed.
- New 2D/3D multiphase case defaults are under the project `results/` area (`OpenFOAM14_2D_VOF`, `OpenFOAM14_2D_Eulerian`, `OpenFOAM14_VOF`, `OpenFOAM14_Eulerian`). The case remains an ordinary OpenFOAM case: its `0/`, `constant/`, `system/`, numeric time folders and `postProcessing/` remain together under that case root. Time folders are not moved out of the native case, preserving restartability and ParaView compatibility.
- On case generation the project saves `metadata.active_case`; the current Workbench session also sets the selected case root for dictionaries, monitors and results actions.

### 2.3 Shared Eulerian lifecycle integration

- `ThreeDCaseGenerator::refreshConversionScript()` now recognizes the Eulerian generated-case marker and validates its Foundation 14 template/version/generation-state fields.
- MainWindow mesh-conversion, check-mesh and run-preflight marker recognition includes `.cfdworkbench-eulerian-generated` alongside single-phase and VOF markers.
- `checkMesh` preflight uses `EulerianCaseGenerator::validateGeneratedCase()` for Eulerian cases, `VofCaseGenerator::validateGeneratedCase()` for VOF, and the original 3D generator validator for single-phase.
- Case-discovery candidates include the new project `results/` VOF/Eulerian roots in addition to existing legacy `case/` roots.

### 2.4 Multiphase visualization

- The VTK snapshot reader treats `U.<phase>` arrays as three-component velocity fields, not one-component scalars.
- Added a 256-entry blue–white–red diverging lookup table option labelled `Blue → White → Red (ParaView)` for phase-fraction fields.
- On first entry to the phase-fraction workspace, the renderer selects this palette by default. Users can subsequently select another palette.
- With automatic colour range enabled, any `alpha.<phase>` field uses a stable range `[0,1]` across saved time steps.
- Vector and streamline workspaces now resolve the selected `U` or `U.<phase>` field and pass it to the glyph/stream-tracer pipeline; vector scaling uses the selected phase vector.

**Limit:** this VTK-specific code was inspected and source-contract tested, but could not be compiled or rendered in this Linux environment because Qt 6/VTK are not installed.

## 3. Phase 7 implementation

- Added `scripts/build-test-windows.ps1` for a reproducible Windows build/test sequence.
- The script accepts Qt root/Qt6 package directory, VTK package directory, optional OpenCASCADE package directory, build parallelism, and an optional GUI launch switch.
- It configures the dedicated `build/windows-msvc2022` tree with `CFDWORKBENCH_REQUIRE_VTK=ON`, refusing to silently build the no-VTK stub for the full-results release path.
- It builds **all** CMake targets (not only the GUI target) before CTest, avoiding the previously observed CTest `Not Run`/missing test executable problem.
- It runs the complete Release CTest suite, checks that `CFDWorkbench.exe` exists, and only launches when `-Launch` is passed.
- Added root-level extraction/build instructions in `START_HERE_PHASE6_7.txt`.
- The source ZIP excludes `build/` and `install/` so extracting over the existing project does not overwrite local build outputs or project files stored outside source directories.

The package is not a friend installer, bundled runtime, or prebuilt `.exe`. A target-machine GUI/VTK build and Foundation 14 numerical validation are required before making that release claim.

## 4. Files changed

| File | Change |
|---|---|
| `src/app/main_window.cpp` | 2D VOF/Eulerian dispatch via saved extrusion, model-aware PIMPLE setup, settings persistence, monitor fields, active case, results roots, Eulerian case-marker lifecycle, tree status and case discovery |
| `src/backends/openfoam/three_d_case_generator.cpp` | Eulerian marker support in shared mesh-conversion helper refresh |
| `src/ui/results_viewport_vtk.cpp` | `U.<phase>` vector field recognition, selected phase vector glyph/streamline routing, blue–white–red alpha palette, fixed `[0,1]` alpha legend |
| `scripts/test-eulerian-foundation14-validation-script.sh` | Calls the validator through Bash so ZIP extraction does not depend on executable-bit preservation |
| `scripts/build-test-windows.ps1` | Windows Qt/VTK configure, all-target build, CTest, executable check and optional launch |
| `tests/phase6_shared_workflow_regression_test.py` | Guards 2D routing, case marker lifecycle, settings persistence, results roots, vector selection and palette/range behavior |
| `tests/m17_3_windows_build_hotfix_structure_test.py` | Updated the earlier scope assertion to reflect the newly supported 2D multiphase dispatch while retaining earlier Windows hotfix checks |
| `CMakeLists.txt` | Registers the Phase 6 shared-workflow regression test |
| `README.md`, `RELEASE_METADATA.txt` | Updated milestone and validation status |
| `START_HERE_PHASE6_7.txt` | Extraction and Windows build/test instructions |
| `docs/PHASE6-7_COMPLETION_HANDOFF.md` | This handoff |
| `docs/PHASE6-7_VALIDATION_RESULTS.md` and `docs/phase6-7-validation/*.log` | Validation evidence and batch logs |

## 5. Reproduction: portable validation

From a Linux development environment with GCC 14, CMake 3.31 and Ninja:

```bash
cmake --preset linux-core-validation
cmake --build --preset linux-core-validation --parallel 4
ctest --test-dir build/linux-core-validation --output-on-failure

cmake --preset linux-core-release
cmake --build --preset linux-core-release --parallel 4
ctest --test-dir build/linux-core-release --output-on-failure
```

All 60 tests passed in each configuration. The test suite was run in bounded batches because the WSL live-sync and runner-mock tests may exceed a single execution window; both were also run separately and passed.

## 6. Required target-machine acceptance

1. Run `scripts/build-test-windows.ps1` from Visual Studio 2022 Developer PowerShell with the actual Qt 6.12 MSVC x64 and Qt-enabled VTK SDK paths.
2. Confirm CMake reports `embedded OpenFOAM visualization: VTK ... with Qt 6 enabled` and the build uses `src/ui/results_viewport_vtk.cpp`, not the no-VTK stub.
3. Open an existing single-phase project and generate/run a representative single-phase case. Compare with the current M17.3 baseline.
4. Generate a 2D XY planar VOF case after extrusion. Confirm the active saved extrusion is used without a second manual import; inspect `constant/polyMesh`, `0/alpha.<phase>`, `0/U`, `0/p_rgh`, `system/controlDict`, `fvSchemes` and `fvSolution`.
5. Run `scripts/validate-vof-foundation14.sh` from the configured WSL Foundation 14 environment; then run a short dam-break/static-interface test and record alpha bounds, phase volume and timestep/Courant histories.
6. Generate a 2D/3D Eulerian case; run `scripts/validate-eulerian-foundation14.sh`; perform a small reference case and record phase continuity/volume behaviour.
7. Load actual VOF/Eulerian results in the VTK Results viewport. Test `alpha.<phase>` with the blue–white–red palette and 0–1 range, `U.<phase>` scalar/components, vector glyphs/streamlines, time-step changes and animation.
8. Reopen the project and confirm its saved `active_case` reference points to the correct `results/` case directory. Confirm numeric OpenFOAM time folders remain inside that case root and resume with `-latestTime`.
9. Only after these tests pass should a separate final Windows friend/distribution installer be built and validated on a clean target machine.

## 7. Known limitations not addressed by Phase 6–7

- Actual ship-wave validation is not complete. A 2D XY VOF case is a vertical slice, not a full 3D hull free-surface simulation.
- Wave-generation/inlet boundary-condition frameworks, irregular wave spectra, dynamic ship motion, overset mesh and phase-specific RAS/LES are not claimed as implemented by this milestone.
- The existing VOF/Eulerian generators retain their documented Foundation 14 model/closure limitations. Do not expose unsupported closures as active physics.
- No multiphase mixture-integrated drag/lift coefficients are claimed.
- Full Windows GUI/VTK compilation and Foundation 14 solver numerical acceptance remain pending as above.
