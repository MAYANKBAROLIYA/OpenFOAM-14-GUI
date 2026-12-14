# CFD Workbench 0.8.0 — Large-Mesh Viewport Performance Patch

## Baseline

Built from the user-supplied `benchmarks(20261127-100912).zip` source tree. The changes are limited to the viewport display path, asynchronous mesh loading/validation paths, source-structure regression tests, and CTest registration. Solver numerics, OpenFOAM case generation, physics configuration, boundary-condition definitions, and mesh contents are not modified by this patch.

## Problem found

The main CAD/mesh viewport is a Qt `QPainter` widget. Its prior mesh paint path built a unique-edge map and iterated mesh faces in the interactive paint path. With the reported mesh size (785,602 points, 7,547,216 cells, 22,947,141 faces), repeating those operations during redraw/camera movement can stall the GUI event loop. The main viewport is not the VTK/ParaView renderer.

## Implemented changes

1. **Mesh visibility is explicit.** The viewport has `Mesh: Hidden`, `Mesh: Outline`, and `Mesh: Preview (LOD)` modes.
2. **CAD-first default.** If CAD geometry is present, the imported CFD mesh defaults to hidden. CAD geometry remains visible.
3. **Mesh-only default.** If no CAD geometry is present, the mesh defaults to an inexpensive bounding-box outline. The UI explains that the full mesh is loaded and ready for CFD.
4. **Lazy display extraction.** Hidden and outline modes do not scan all mesh faces to extract an exterior surface. The surface scan happens only after the user selects Preview.
5. **Bounded preview.** The display-only preview samples at most 12,000 exterior faces. It does not alter the immutable full mesh used for solver/export.
6. **Bounded CAD display work.** The QPainter CAD preview limits displayed triangles to 6,000 during camera interaction and 32,000 when idle. The normal CAD display style defaults to Shaded rather than Shaded-with-Edges. Depth sorting is bounded.
7. **Cached bounds.** Mesh bounds are calculated asynchronously; fitting the CAD view uses stored CAD bounds rather than re-walking all CAD vertices.
8. **Asynchronous loading/validation.** Manual Gmsh and OpenFOAM polyMesh imports, project mesh restoration, batch-generated Gmsh parsing/validation, and interactive Gmsh save parsing/validation now use worker tasks. Project asset copying associated with those paths also happens off the UI thread. Generation tokens reject stale worker results after project switches/new imports.
9. **Safe cancellation.** The viewport invalidates/cancels background display-cache work when destroyed or when a newer cache generation supersedes it.
10. **Regression coverage.** Added large-mesh viewport structure checks and updated structural checks to cover the asynchronous import/validation changes.

## User behavior

- **CAD + mesh project:** CAD is displayed; mesh is hidden until explicitly requested.
- **Mesh-only project:** bounding-box outline is displayed by default. Choose `Mesh: Preview (LOD)` to request an approximate exterior-surface display.
- **Full CFD mesh:** unchanged and retained for solver, mesh statistics, patch information, and export. The preview is display-only and must never be used as solver input.

## Validation actually performed

- Core Release configuration/build: **passed** with `CFDWORKBENCH_BUILD_GUI=OFF`.
- CTest selected suite: **61/61 passed** (`ctest ... -E 'milestone0_consolidation_structure|milestone10_runner_mock_integration'`). This includes the added large-mesh viewport structural test, VOF/Eulerian contracts, CAD/mesh workflow structure, project restore, and solver workflow tests.
- Dedicated source checks after the last UI-source edits:
  - large-mesh viewport: **17/17 passed**
  - independent CAD architecture: **33/33 passed**
  - milestone 11: **36 checks, 0 failures**
  - milestone 4: passed
  - phase 5 mesh integration: **14/14 passed**
- `milestone10_runner_mock_integration`: **1/1 passed** in a separate run.
- The release-provenance test `milestone0_consolidation_structure` fails on the untouched uploaded baseline too, with the same project metadata/Git baseline provenance complaint. It is therefore documented as a pre-existing baseline failure, not hidden or represented as fixed.

## Validation not possible in this environment

- The actual desktop GUI target is configured by this project for Windows 10/11 + MSVC 2022 x64. This environment is Linux and did not have the required Qt 6/MSVC Windows desktop toolchain. Therefore the modified Qt GUI sources could not be compiled here.
- No Qt GUI runtime was available for interactive validation, and no actual 7.5-million-cell mesh was available to benchmark after the patch.
- No OpenFOAM solver benchmark was run; this patch is a viewport/import responsiveness change, not a solver-numerics change.

Consequently, this is a **source-validated performance patch**, not a Windows-runtime-validated performance benchmark. Run the Windows build and measure responsiveness on the target workstation before treating its performance as benchmarked.

## Important architecture note

This patch makes the existing QPainter viewport avoid expensive full-mesh drawing work; it does not migrate the viewport to VTK or implement persistent GPU vertex/index buffers. A future VTK/OpenGL viewport can provide a more scalable GPU rendering path. This patch is intentionally narrower to reduce risk to the working solver and project workflows.
