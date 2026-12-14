> Historical record: this Gmsh-driven CAD preview was superseded by the independent OpenCASCADE CAD service in `docs/CAD_GEOMETRY_PREVIEW.md`. Do not re-enable this temporary-MSH preview path.

# CAD Preview Runtime Fix — Windows Gmsh MSH Parsing

## Symptom

On Windows, importing STEP/IGES launched Gmsh and then showed:

```text
Gmsh file is missing the $MeshFormat section.
```

## Root cause

The mesh reader opened files in binary mode and used `std::getline()` to split sections. On Windows-generated text files with CRLF line endings, `std::getline()` removed `\n` but retained the trailing `\r`. The parser compared the terminator literally against `$EndMeshFormat`, so `$EndMeshFormat\r` did not match. The valid `MeshFormat` block was consequently never committed to the parsed section map, and the parser incorrectly reported that `$MeshFormat` was missing.

This is a line-ending interoperability defect in the application parser, not evidence of an unsupported Gmsh executable version or an invalid STEP/IGES source.

## Changes made

### `src/mesh/mesh_io.cpp`

- Strip a trailing carriage return from each line before section recognition.
- Accept and remove a UTF-8 BOM at the beginning of the file.
- Keep the parser's existing MSH 2.2 and MSH 4.x handling and binary-file rejection unchanged.

### `src/app/main_window.cpp`

- Keep the existing broadly supported `-format msh4` option rather than requiring the newer `msh41` CLI spelling.
- Explicitly set `Mesh.Binary` to `0` for both preview and full-mesh generation so an interactive Gmsh preference cannot cause binary output that the current reader intentionally rejects. The binary-file diagnostic gives the correct Gmsh option (`-setnumber Mesh.Binary 0`) and does not recommend the `-bin 0` switch.
- Check that the expected temporary file exists and is non-empty before parsing; report an actionable error if Gmsh exits successfully without producing it.

### `tests/mesh_io_tests.cpp`

- Added a generated Gmsh 4.1 fixture variant with Windows CRLF line endings and a UTF-8 BOM.
- Assert that the parser recognizes the format and retains all nodes and elements.

### CAD preview structure test

- Verifies the MSH 4.x command, explicit ASCII setting, and temporary file checks.

## Validation performed in this environment

- Portable C++ core configured and built successfully using `linux-core-validation`.
- CTest: **15/15 passed**.
- Mesh I/O tests now include the Windows CRLF + UTF-8 BOM case.
- CAD preview structure test passed.

## Validation still required on the user's Windows PC

The current environment does not include the user's Windows MSVC/Qt toolchain, installed Gmsh executable, or actual STEP/IGES files. Therefore, this package does not claim that the GUI has been rebuilt with MSVC or that the user's STEP/IGES files have been successfully rendered in the GUI.

On Windows, rebuild and test:

```powershell
cmake --build .\build\windows-msvc2022 --config Debug --target CFDWorkbench --parallel 4
& ".\build\windows-msvc2022\Debug\CFDWorkbench.exe"
```

Import a STEP file and then an IGES file separately. Successful import should report a non-zero temporary file size, a parsed point/surface-element count, and show `CAD PREVIEW / SURFACE WIREFRAME` in the viewport.

## Scope boundary

This is a fix to the current Gmsh-generated surface-preview path. It is not the separate OpenCASCADE-native BREP viewer that remains a later geometry-foundation task. The existing solver, OpenFOAM integration, project model, active mesh state and Phase 0–7 numerical functionality were not intentionally changed.
