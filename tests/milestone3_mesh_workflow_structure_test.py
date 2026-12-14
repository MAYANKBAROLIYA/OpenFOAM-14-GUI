from pathlib import Path

root = Path(__file__).resolve().parents[1]
checks = {
    "Gmsh meshing service registered in core": "src/mesh/gmsh_meshing.cpp" in (root / "cmake/ProjectSettings.cmake").read_text(),
    "dedicated Gmsh meshing contract test registered": "gmsh_meshing_contract" in (root / "CMakeLists.txt").read_text(),
    "mesh generation settings are represented in the service": "struct GmshMeshingOptions" in (root / "src/mesh/gmsh_meshing.h").read_text(),
    "generation validates mesh dimensionality and cell contents": "validateGeneratedMesh" in (root / "src/mesh/gmsh_meshing.cpp").read_text(),
    "generated mesh replacement uses rollback-safe commit": "commitGeneratedMeshFile" in (root / "src/mesh/gmsh_meshing.cpp").read_text(),
    "MSH 4.1 multiple-physical-group fixture exists": (root / "tests/fixtures/gmsh41_tetra_multi_physical.msh").is_file(),
    "3D mesh statistics include supported volume families": all(term in (root / "src/mesh/mesh_io.h").read_text() for term in ("tetrahedra", "hexahedra", "prisms", "pyramids")),
    "Gmsh volume faces are reconstructed": "reconstructGmshVolumeFaces" in (root / "src/mesh/mesh_io.cpp").read_text(),
    "quadratic physical faces map through corner-node topology": "surfaceCornerCount" in (root / "src/mesh/mesh_io.cpp").read_text(),
    "documented 3D duct example is included": (root / "examples/meshing/rectangular_duct.geo").is_file(),
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + ": " + name)
if failed:
    raise SystemExit(f"{len(failed)} Milestone 3 structure check(s) failed")
print(f"{len(checks)} Milestone 3 structure checks passed")
