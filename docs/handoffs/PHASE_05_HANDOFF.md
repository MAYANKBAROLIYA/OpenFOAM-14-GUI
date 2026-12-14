# Phase 5 handoff — CFD Workbench

**Current checkpoint:** Phase 5 — Geometry and Mesh Integration
**Application version:** `0.6.0`
**Git tag:** `v0.6.0-phase5`
**Previous checkpoint:** `v0.5.0-phase4` (`f01ea69`)

## Resume instructions

1. Inspect `git status --short`, `git log -5 --oneline --decorate`, and `git tag --list` before edits.
2. Read `docs/HANDOFF_CURRENT.md`, this file, `docs/PHASE_05_REPORT.md`, `docs/PHASE_05_VERIFICATION.md`, `docs/OPENFOAM_MESH_INTEGRATION.md`, `docs/ARCHITECTURE.md` and `docs/ROADMAP.md`.
3. Preserve the Phase 0–5 tags and all existing project, OpenFOAM integration, case-generation and mesh code. Do not rewrite the Phase 1–4 modules.
4. Separate portable core verification from native Windows/Qt and WSL/OpenFOAM runtime validation. The report lists the unverified target-machine acceptance items.

## Implemented Phase 5 source

- `src/mesh/mesh_io.h/.cpp`: Qt-independent mesh representation; ASCII Gmsh 2.2 and 4.x reader; ASCII OpenFOAM polyMesh reader; statistics and local geometry checks.
- Gmsh reader: common line/triangle/quad/tet/hex/prism/pyramid element families. Gmsh physical names/tags for boundary dimension are represented as patch names.
- OpenFOAM reader: `points`, `faces`, `owner`, `neighbour`, `boundary`; reads patch name/type/startFace/nFaces and maps patch face ranges.
- GUI: `Geometry > Import Geometry…`, `Geometry > Generate Gmsh Mesh…`, `Mesh > Import Gmsh Mesh…`, `Mesh > Import OpenFOAM polyMesh…`, `Mesh > Convert Gmsh → OpenFOAM…`, and `Mesh > Run OpenFOAM checkMesh…`.
- Gmsh generation uses existing `gmsh.exe`/`gmsh` via QProcess; conversion/checkMesh use existing Foundation 14 WSL process integration.
- Viewport draws an isometric fit-to-view wireframe. Dynamic boundary patch nodes show patch properties and highlight selected patch edges.
- Scripts: `scripts/verify-phase5.ps1` and `scripts/validate-gmsh-to-openfoam.sh`.

## Portable verification recorded at Phase 5 close

| Toolchain | Mode | CTest |
|---|---|---:|
| GCC 14.2 | Debug | 9/9 passed |
| GCC 14.2 | Release | 9/9 passed |
| GCC 14.2 | ASan + UBSan Debug | 9/9 passed |
| Clang 17 | Debug | 9/9 passed |

Dedicated mesh I/O executable: 32/32 checks passed. It uses included fixtures under `tests/fixtures/`. These results do not verify the GUI or OpenFOAM conversion.

## Target-machine acceptance still required

- Windows 10/11 x64 with MSVC 2022 v143 and Qt 6.12 MSVC x64: compile Debug/Release, run CTest, deploy Qt, launch.
- Import a Gmsh 2.2 and 4.1 mesh through GUI, then test an actual 3D mesh and boundary patch selection/viewport highlighting.
- Import an actual OpenFOAM `constant/polyMesh` folder and check patch names and statistics.
- Use existing Foundation 14 WSL2 to convert a real Gmsh mesh using `gmshToFoam`, then run `checkMesh` and inspect all warnings/errors.
- Validate that the case's `0/` boundary field patch names match the converted boundary mesh. The conversion utility does not edit the case fields.

## Known limits

- ASCII mesh formats only; binary/compressed OpenFOAM is not imported by this parser.
- Gmsh high-order element families keep corner nodes only for wireframe display; physical group multi-membership beyond the first tag is not modeled.
- Local quality checks are edge/bounds/connectivity/degenerate-area screening only. No cell volume, skewness or non-orthogonality calculation; `checkMesh` is required.
- Viewport is a Qt QPainter wireframe, not VTK field visualization. No mouse picking, zoom/pan/rotate controls or BREP render yet.
- Geometry source and mesh references are session-scoped, are not saved in project metadata, and are cleared when switching/creating projects; re-import after reopening.

## Next phase guidance

Proceed to **Phase 6 — Engineering Physics Configuration** only after target-machine Phase 5 acceptance is complete. The next implementation should inspect the current generated OpenFOAM case and current patch list, then build the material/physics/BC editor around the actual imported patch names. Keep Foundation 14 dictionary generation explicit and test the generated files with `foamDictionary`/`checkMesh` in the user's WSL environment. Do not modify or replace the Phase 5 mesh reader without regression tests.
