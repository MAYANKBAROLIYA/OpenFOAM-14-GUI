CFD Workbench 0.8.0 — M5 Integrated Source (latest UI/closed-domain follow-up)

This source-only archive is based on the supplied working M5 source tree:
- branch: milestone-5-3d-openfoam-case-generation
- uploaded Git HEAD: 5bc8e00
- M5 implementation commit: 4a37ed5

Existing M5, CAD, Gmsh, engineering-model, OpenFOAM integration, solver, visualization and runtime-deployment changes from the uploaded working tree are retained. The follow-up adds only targeted corrections for the 3D engineering setup dialog and closed-domain case setup. Historical Git commits/tags are retained in the included .git directory; no commit or tag was rewritten.

Latest follow-up:
- The 3D Engineering Model Setup dialog now fits the active screen's available geometry. The form scrolls; the existing Save Engineering Model / Cancel footer remains visible outside the scroll area.
- Suggested no-slip walls default to zero velocity. Only suggested velocity-inlet patches default to 1 m/s.
- A laminar closed domain with wall/symmetry boundaries can be saved and generated for mesh conversion/checkMesh without artificial inlet/outlet patches.
- A flow-through model that defines only one of inlet/outlet remains invalid. RANS initialization requires a velocity inlet.
- Regression coverage includes a one-patch `walls` enclosure and closed-domain Foundation 14 case generation.

Portable validation on GCC 14.2:
- Debug core build and CTest: 31/31 passed.
- Release core build and CTest: 31/31 passed.
- git diff --check: passed.

Validation boundary:
Both portable builds used CFDWORKBENCH_BUILD_GUI=OFF, and OpenCASCADE was unavailable on this Linux host. Therefore the changed Qt dialog has not been natively compiled on Windows in this session. The user's prior Windows build passed 30/30 tests and a screenshot confirmed GUI launch, CAD import, Gmsh mesh import and OpenFOAM Foundation 14 detection. After applying this latest source, rebuild on Windows and verify the dialog footer, save the wall-only laminar model, generate the 3D case, then perform the real MSH 4.1 -> MSH 2.2 -> gmshToFoam -> checkMesh run through WSL.

The `build/` directory is intentionally omitted so the archive does not carry stale Windows/Linux binaries. CMake presets and all source/tests are included. Do not declare M5 fully accepted until the target Windows/WSL Check Mesh run has completed and its full output has been reviewed.

Detailed reports:
- docs/MILESTONE_05_DIALOG_AND_CLOSED_DOMAIN_FIX.md
- docs/MILESTONE_05_CHECK_MESH_WORKFLOW_FIX.md
- docs/handoffs/MILESTONE_05_CHECK_MESH_FIX_HANDOFF.md


Latest WSL path-with-spaces follow-up:
- The real user log showed Foundation 14 `gmshToFoam` aborting in `fileName::stripInvalid()` after Gmsh successfully exported ASCII MSH 2.2. The case was launched from a OneDrive path containing a space in the Windows account directory.
- M5 conversion now stages the required case inputs in `/tmp/cfdw-m5-convert.XXXXXX` and executes Gmsh, `gmshToFoam`, `foamDictionary` and `checkMesh` from that Linux-native path.
- Validated `polyMesh` and converted MSH2 are committed back into the original case only after successful checkMesh; the original MSH4.1 remains untouched and the previous polyMesh is rollback-protected.
- A generated M5 case also receives a standalone `cfdw-check-mesh.sh`, which stages already-converted cases in `/tmp` before checkMesh. Legacy non-M5 cases keep their previous direct checkMesh path.
- Regression tests deliberately use paths containing spaces and verify working directories, MSH preservation, patch mapping, successful commit, warning retention and rollback.

Latest portable validation on GCC 14.2:
- Debug core build + CTest: 31/31 passed.
- Release core build + CTest: 31/31 passed.
- `git diff --check`: passed.

Native Windows/MSVC/Qt and real WSL OpenFOAM Foundation 14 execution are not available in this Linux validation environment. Rebuild on the target Windows machine and regenerate the M5 case before retrying Check Mesh so the case receives the updated helper scripts. Do not declare M5 accepted until the real Foundation 14 conversion and checkMesh output have been inspected. See `docs/MILESTONE_05_WSL_CASE_PATH_SPACES_FIX.md`.
