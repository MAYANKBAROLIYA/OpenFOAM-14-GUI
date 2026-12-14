> Historical record: this Gmsh-driven CAD preview was superseded by the independent OpenCASCADE CAD service in `docs/CAD_GEOMETRY_PREVIEW.md`. Do not re-enable this temporary-MSH preview path.

# CFD Workbench 0.8.0 — CAD Preview Runtime Fix Handoff

## What was fixed

The user's Windows application showed this after importing STEP/IGES:

```text
Gmsh file is missing the $MeshFormat section.
```

Inspection of the source in the uploaded CAD-preview package found a Windows text-file parsing defect. The `sectionsOf()` function used `std::getline()`, which removes `\n` but leaves the `\r` from CRLF files. The exact comparison against `$EndMeshFormat` therefore failed for `$EndMeshFormat\r`. The valid section was never stored and `readGmsh()` incorrectly reported that `$MeshFormat` was missing.

This defect is independent of the selected Gmsh application version and does not by itself indicate a bad STEP/IGES file.

## Changes in this package

### `src/mesh/mesh_io.cpp`
- Normalize CRLF lines by removing a trailing carriage return before parsing section names and terminators.
- Accept an optional UTF-8 BOM at the start of the file.
- Preserve existing ASCII Gmsh 2.2 and 4.x parsing and binary rejection behavior.

### `src/app/main_window.cpp`
- Keep the compatible `-format msh4` CLI selection.
- Add `-setnumber Mesh.Binary 0` to both CAD preview and regular Gmsh mesh-generation commands so saved Gmsh preferences cannot produce binary files that the current reader rejects. Gmsh documentation supports setting numeric options with `-setnumber`; `Mesh.Binary` is the option behind the `-bin` switch.
- Check the temporary preview file exists and is non-empty before parsing. If `$MeshFormat` is genuinely absent, report file path, byte count and the first bytes to distinguish a wrong/empty output from an MSH parser issue.

### Tests
- `tests/mesh_io_tests.cpp`: write a temporary MSH 4.1 fixture with CRLF line endings and a UTF-8 BOM, then assert the format, nodes and elements parse correctly.
- `tests/cad_geometry_preview_structure_test.py`: check MSH 4.x CLI selection, explicit ASCII output and output file validation.
- `tests/phase5_mesh_integration_structure_test.py`: check that both preview and full-mesh generation request ASCII output.

## Verification performed

- Portable C++ core build: passed.
- CTest: **15/15 passed**.
- CAD preview source-contract test: **12/12 passed**.
- Phase 5 mesh integration source-contract test: **13/13 passed**.
- Mesh I/O test executable: **35 checks passed**.

## Important validation boundary

I could not run the actual Windows MSVC/Qt application or invoke the user's Gmsh executable in this environment. I also do not have the user's STEP/IGES files. Thus, the parser defect is fixed and regression-tested, but the final native Windows STEP/IGES preview must be confirmed on the user's PC.

## Apply the package

1. Back up the current project folder.
2. Extract `CFDWorkbench_0.8.0_CAD_PREVIEW_RUNTIME_FIXED.zip` over the project root (`C:\CFDWorkbench\CFDWorkbench`). The archive excludes `build/` and `.git/`, so it does not overwrite those folders.
3. Rebuild from PowerShell:

```powershell
cmake --build .\build\windows-msvc2022 --config Debug --target CFDWorkbench --parallel 4
```

4. Launch:

```powershell
& ".\build\windows-msvc2022\Debug\CFDWorkbench.exe"
```

5. Import one STEP file and one IGES file separately. On success, Console should report the generated file size and loaded points/surface elements; the viewport should show `CAD PREVIEW / SURFACE WIREFRAME`.

## Scope and preservation

- Based on the previously supplied `CFDWorkbench_0.8.0_CAD_PREVIEW_FIX.zip`.
- Retains the already-present Phase 0–7 code and the earlier Windows build corrections contained in that source archive, including Qt AUTOMOC and the OpenFOAM panel scroll-area change.
- No solver equations or OpenFOAM process-control logic were changed.
- This remains the current Gmsh-generated surface-preview implementation. It is not yet the separate OpenCASCADE-native BREP viewer discussed for the later geometry-foundation work.
