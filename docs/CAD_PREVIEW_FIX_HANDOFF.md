> Historical record: this Gmsh-driven CAD preview was superseded by the independent OpenCASCADE CAD service in `docs/CAD_GEOMETRY_PREVIEW.md`. Do not re-enable this temporary-MSH preview path.

# CFD Workbench 0.8.0 — CAD Preview Fix Handoff

## Baseline

- Based on the user's uploaded `CFDWorkbench_0.8.0_LATEST.zip`.
- Application version remains `0.8.0`; this is a targeted post-Phase-7 geometry-preview correction, not a phase/version redesign.
- Existing Phase 0–7 source, OpenFOAM integration, and the OpenFOAM panel's scroll-area correction are retained.

## Root cause confirmed in uploaded source

`MainWindow::importGeometry()` only stored `m_importedGeometryFile`, wrote a console message, and updated the Imported Geometry tree selection. It did not invoke Gmsh, parse CAD geometry, or send any geometry data to the viewport.

The existing viewport only accepted `MeshData` and drew mesh edges. The Phase 5 report explicitly listed CAD BREP rendering as unsupported. Therefore STEP/IGES filename registration could succeed while the viewport remained empty; this was an implementation gap, not evidence that the user's CAD files were invalid.

## Implementation

### `src/app/main_window.cpp` / `.h`

- Added `startGeometryPreview()`.
- After validating/registering a selected geometry file, launch the existing Gmsh executable through `QProcess` using argv arguments:

  ```text
  -2 -format msh4 -save_all -o <temporary-preview.msh> <source-file>
  ```

- The temporary MSH is created in `QTemporaryDir`; the source CAD file is not modified.
- Capture Gmsh stdout/stderr and report failed-to-start, non-zero exit, parser errors and empty-surface output.
- Parse the generated MSH using the existing `readGmsh()` implementation and require at least one 2D surface element.
- Keep preview data in `m_geometryPreviewMesh`, separate from `m_currentMesh`. It is not considered the active CFD volume mesh and does not change physics/solver mesh state.
- Prevent starting full Gmsh mesh generation while the preview process is still active.
- Preserve cleanup/suppression behavior when project/model state is cleared or an actual mesh is loaded.

### `src/ui/viewport_placeholder.cpp` / `.h`

- Added `setGeometryPreview()` while preserving the existing `setMesh()` API.
- Distinguish `CAD PREVIEW / SURFACE WIREFRAME` from `MESH VIEW / WIREFRAME`.
- Draw the tessellated CAD surface edges with the existing isometric projection and automatic bounds fit.
- Clarify viewport empty-state text and accessibility description.

### Tests and documentation

- Added `tests/cad_geometry_preview_structure_test.py` and registered it in CMake/CTest.
- Added `docs/CAD_GEOMETRY_PREVIEW.md`.
- Updated `docs/HANDOFF_CURRENT.md` and `docs/PHASE_05_REPORT.md` to describe the actual preview capability and its limits.

## Verification performed here

- Portable configure/build: `cmake --preset linux-core-validation` and `cmake --build --preset linux-core-validation --parallel 4` — passed.
- CTest: **15/15 passed**.
- CAD preview source-contract checks: **10/10 passed**.
- Existing Phase 5 mesh source-contract checks: **12/12 passed**.
- Existing Phase 7 solver source-contract checks passed.

## Not yet verified

This environment does not have the Windows MSVC/Qt GUI toolchain or Gmsh executable. The portable preset sets `CFDWORKBENCH_BUILD_GUI=OFF`, so it does not compile the changed Qt GUI source files. No claim is made that STEP/IGES preview has already run successfully on Windows. Native Windows compilation and real Gmsh STEP/IGES tests are mandatory next steps.

## Windows validation on the user's machine

From `C:\CFDWorkbench\CFDWorkbench`:

```powershell
cmake --build .\build\windows-msvc2022 --config Debug --target CFDWorkbench --parallel 4
```

If needed, refresh the Debug Qt deployment:

```powershell
$qtBin = "C:\Qt\6.12.0\msvc2022_64\bin"
$app = (Resolve-Path ".\build\windows-msvc2022\Debug\CFDWorkbench.exe").Path
& "$qtBin\windeployqt.exe" --debug --compiler-runtime $app
```

Launch:

```powershell
& ".\build\windows-msvc2022\Debug\CFDWorkbench.exe"
```

Test one STEP file and one IGES file separately:

1. Click **Import Geometry**.
2. Select a `.step` / `.stp` file. If Gmsh is not on PATH, browse to the installed `gmsh.exe` when prompted.
3. Review Console output. A successful preview reports point and surface-element counts.
4. Confirm the viewport heading becomes `CAD PREVIEW / SURFACE WIREFRAME` and the model is fitted in view.
5. Repeat with `.iges` / `.igs`.
6. Only after preview completes, use **Mesh → Generate Gmsh Mesh** to create the actual CFD mesh. Confirm it switches the viewport to normal mesh mode and retains the original CAD source workflow.

If preview fails, capture the Console output and exact Gmsh version. STEP/IGES support depends on the installed Gmsh build including OpenCASCADE support.

## Scope limits

This is a tessellated surface preview, not native BREP display, shaded CAD rendering, CAD editing, mouse picking, or a volume mesh. The source CAD remains the meshing input; the preview MSH is temporary. No solver or OpenFOAM numerical code was changed.


## Follow-up runtime correction: Windows MSH line endings

The user tested the earlier package on Windows and received `Gmsh file is missing the $MeshFormat section.` Source inspection identified a concrete parser defect: `sectionsOf()` retained `\r` from CRLF files, so `$EndMeshFormat\r` did not match `$EndMeshFormat`. The parser has now been corrected to strip CR and an optional UTF-8 BOM. The preview and regular mesh-generation commands explicitly select ASCII output (`-setnumber Mesh.Binary 0`) while retaining `-format msh4`; preview also checks that the output file exists and is non-empty before parsing. A regression test reads an MSH 4.1 file rewritten with CRLF and a BOM. See `docs/CAD_PREVIEW_RUNTIME_FIX.md`.

Portable build and tests passed 15/15 after this correction. Native Windows MSVC/Qt build and actual Gmsh STEP/IGES runtime verification remain outstanding.
