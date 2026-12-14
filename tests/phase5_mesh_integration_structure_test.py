#!/usr/bin/env python3
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
checks = []

def check(condition: bool, message: str) -> None:
    checks.append((condition, message))

mesh_header = (ROOT / "src/mesh/mesh_io.h").read_text(encoding="utf-8")
mesh_source = (ROOT / "src/mesh/mesh_io.cpp").read_text(encoding="utf-8")
main_header = (ROOT / "src/app/main_window.h").read_text(encoding="utf-8")
main_source = (ROOT / "src/app/main_window.cpp").read_text(encoding="utf-8")
viewport_source = (ROOT / "src/ui/viewport_placeholder.cpp").read_text(encoding="utf-8")
foam_panel_source = (ROOT / "src/ui/openfoam_panel.cpp").read_text(encoding="utf-8")

check("readGmsh" in mesh_header and "readOpenFoamPolyMesh" in mesh_header,
      "mesh service exposes Gmsh and OpenFOAM import")
check("parseGmsh22" in mesh_source and "parseGmsh41" in mesh_source,
      "Gmsh 2.2 and 4.x readers exist")
check('Mesh.MshFileVersion = 4.1' in main_source and 'Mesh.Binary = 0' in main_source,
      "interactive Gmsh workflow requests ASCII MSH 4.1 output; CAD import is kernel-independent")
check("PhysicalNames" in mesh_source and "entityPhysical" in mesh_source,
      "Gmsh physical groups are preserved")
check('"owner"' in mesh_source and '"neighbour"' in mesh_source and '"boundary"' in mesh_source,
      "OpenFOAM owner, neighbour and boundary files are parsed")
check("degenerate_faces" in mesh_source and "minimum_edge_length" in mesh_source,
      "mesh quality statistics include face degeneracy and edge metrics")
check("importGmshMesh" in main_header and "importOpenFoamMesh" in main_header,
      "MainWindow declares both mesh import workflows")
check("convertGmshToOpenFoam" in main_source and 'QStringLiteral("gmshToFoam")' in foam_panel_source,
      "Gmsh conversion invokes the Foundation OpenFOAM gmshToFoam utility")
check("checkMesh" in foam_panel_source,
      "OpenFOAM checkMesh command is integrated")
check("setBoundaryPatches" in main_source and "boundaryPatch:" in main_source,
      "boundary patches are added to the simulation tree and expose properties")
check("clearImportedModelState" in main_source and "clearImportedModelState" in main_header,
      "switching projects clears session-scoped mesh and geometry state")
check("enum class SceneDisplayMode { GeometryOnly, MeshOnly, GeometryAndMesh, Hidden }" in (ROOT / "src/ui/viewport_placeholder.h").read_text(encoding="utf-8")
      and all(label in viewport_source for label in ("CAD only", "Mesh only", "CAD + Mesh", "Hidden"))
      and "MeshDisplayMode::SurfacePreview" in viewport_source
      and "boundaryFaceIndices" in viewport_source,
      "central viewport offers independent CAD/mesh layer modes and a bounded non-VTK fallback preview")
check("edgePatches" not in viewport_source,
      "central viewport no longer constructs an all-mesh unique-edge map during paint")
check((ROOT / "tests/fixtures/gmsh22_square.msh").is_file()
      and (ROOT / "tests/fixtures/gmsh41_square.msh").is_file()
      and (ROOT / "tests/fixtures/gmsh22_tetra.msh").is_file()
      and (ROOT / "tests/fixtures/openfoam_cube/constant/polyMesh/boundary").is_file(),
      "Phase 5 mesh fixtures are included")

failed = [message for condition, message in checks if not condition]
for condition, message in checks:
    print(("PASS: " if condition else "FAIL: ") + message)
if failed:
    raise SystemExit(f"{len(failed)} of {len(checks)} Phase 5 structure checks failed.")
print(f"{len(checks)} Phase 5 source-structure checks passed.")
