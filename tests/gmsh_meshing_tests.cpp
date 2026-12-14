#include "mesh/gmsh_meshing.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
int checks = 0;
int failures = 0;
void check(bool value, const std::string& message)
{
    ++checks;
    if (!value) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
template<class Function>
void throws(Function function, const std::string& message)
{
    bool didThrow = false;
    try { function(); } catch (const std::exception&) { didThrow = true; }
    check(didThrow, message);
}
}

int main()
{
    namespace fs = std::filesystem;
    using namespace cfdworkbench::mesh;
    try {
        GmshMeshingOptions options;
        const auto root = fs::path(CFDWORKBENCH_SOURCE_DIR);
        const auto args = buildGmshArguments("duct.geo", "mesh.msh", options);
        check(!args.empty() && args.front() == "-3", "3D volume meshing is the default");
        check(std::find(args.begin(), args.end(), "msh41") != args.end(), "Gmsh output is pinned to MSH 4.1");
        check(std::find(args.begin(), args.end(), "-setnumber") != args.end(), "Gmsh arguments set explicit reproducible options");
        check(std::find(args.begin(), args.end(), "-optimize") != args.end(), "mesh optimization is enabled by default");

        options.minimum_element_size = 0.005;
        options.maximum_element_size = 0.05;
        options.global_size_factor = 0.8;
        options.elements_per_2pi_curvature = 24;
        options.algorithm_3d = GmshAlgorithm3D::Hxt;
        options.element_order = 2;
        options.inlet_outlet_axis = GmshEndAxis::X;
        const auto detailedArgs = buildGmshArguments("input with spaces.step", "output mesh.msh", options);
        check(std::find(detailedArgs.begin(), detailedArgs.end(), "-clmin") != detailedArgs.end(), "minimum size is passed as a separate argument");
        check(std::find(detailedArgs.begin(), detailedArgs.end(), "-clmax") != detailedArgs.end(), "maximum size is passed as a separate argument");
        check(std::find(detailedArgs.begin(), detailedArgs.end(), "10") != detailedArgs.end(), "HXT algorithm selection is emitted");
        check(detailedArgs[detailedArgs.size()-1] == "input with spaces.step", "paths remain one argv item when they contain spaces");
        check(detailedArgs[detailedArgs.size()-2] == "output mesh.msh", "output paths remain one argv item when they contain spaces");
        auto surfaceOptions = options;
        surfaceOptions.dimension = GmshMeshDimension::Surface2D;
        surfaceOptions.inlet_outlet_axis = GmshEndAxis::None;
        const auto surfaceArgs = buildGmshArguments("surface.geo", "surface.Msh", surfaceOptions);
        check(!surfaceArgs.empty() && surfaceArgs.front() == "-2", "2D script workflow selects surface meshing");
        check(std::find(surfaceArgs.begin(), surfaceArgs.end(), "Mesh.Algorithm3D") == surfaceArgs.end(),
              "2D workflow does not set a 3D meshing algorithm");

        const auto cadScript = buildCadMeshingScript(root / "tests/fixtures/cad_unit_box.step", options);
        check(cadScript.find("ShapeFromFile") != std::string::npos, "CAD script uses OpenCASCADE ShapeFromFile");
        check(cadScript.find("Physical Volume(\"fluid\")") != std::string::npos, "CAD script creates fluid physical volume");
        check(cadScript.find("Physical Surface(\"inlet\")") != std::string::npos, "optional axis creates inlet physical group");
        check(cadScript.find("Physical Surface(\"outlet\")") != std::string::npos, "optional axis creates outlet physical group");
        check(cadScript.find("Physical Surface(\"walls\")") != std::string::npos, "remaining CAD surfaces become walls");

        options.inlet_outlet_axis = GmshEndAxis::None;
        const auto stlScript = buildStlMeshingScript(root / "tests/fixtures/cad_unit_box.stl", options);
        check(stlScript.find("ClassifySurfaces") != std::string::npos, "STL script classifies faceted surfaces");
        check(stlScript.find("CreateGeometry") != std::string::npos, "STL script constructs discrete geometry");
        check(stlScript.find("Physical Volume(\"fluid\")") != std::string::npos, "STL script creates a fluid volume region");
        throws([&] { (void)buildStlMeshingScript(root / "tests/fixtures/cad_unit_box.step", options); }, "STL generation rejects non-STL inputs");
        throws([&] { (void)buildCadMeshingScript(root / "tests/fixtures/cad_unit_box.stl", options); }, "CAD solid generator rejects faceted STL input");

        auto invalid = options;
        invalid.minimum_element_size = 0.5;
        invalid.maximum_element_size = 0.1;
        throws([&] { validateGmshMeshingOptions(invalid); }, "mesh size range rejects min greater than max");
        invalid = options; invalid.global_size_factor = 0.0;
        throws([&] { validateGmshMeshingOptions(invalid); }, "mesh size factor rejects zero");
        invalid = options; invalid.element_order = 3;
        throws([&] { validateGmshMeshingOptions(invalid); }, "unsupported element order is rejected");
        throws([&] { (void)buildGmshArguments("same.msh", "same.msh", options); }, "Gmsh will not overwrite its own input");
        throws([&] { (void)buildGmshArguments("input.geo", "output.vtk", options); }, "Gmsh output extension must be MSH");

        GmshMeshingOptions volumeOptions;
        const auto multiAssigned = readGmsh(root / "tests/fixtures/gmsh41_tetra_multi_physical.msh");
        check(multiAssigned.mesh.faces.front().patch_indices.size() == 2,
              "MSH 4.1 parser preserves multi-physical membership for inspection");
        check(multiAssigned.statistics.ambiguous_boundary_faces == 1,
              "mesh analysis detects boundary faces assigned to multiple physical patches");
        throws([&] { validateGeneratedMesh(multiAssigned, volumeOptions); },
               "solver-mesh validation rejects multiply assigned OpenFOAM boundary faces");

        const auto parsed = readGmsh(root / "tests/fixtures/gmsh22_tetra.msh");
        check(parsed.mesh.topological_dimension == 3 && parsed.mesh.cell_count == 1, "3D MSH 2.2 volume cell is parsed");
        check(parsed.mesh.faces.size() == 4, "volume cell faces are reconstructed even when only one boundary element is explicit");
        check(parsed.mesh.boundary_patches.size() == 1, "tetra boundary has one physical wall group");
        check(parsed.mesh.faces.front().patch_indices.size() == 1, "single physical group maps to reconstructed volume faces");
        check(parsed.statistics.physical_volume_groups == 1 && parsed.statistics.unassigned_volume_cells == 0,
              "all tetra cells belong to the named fluid physical volume");
        check(parsed.statistics.tetrahedra == 1, "tetrahedral volume element is classified");
        check(parsed.statistics.degenerate_cells == 0, "valid tetrahedron passes cell volume check");
        check(std::abs(parsed.statistics.minimum_cell_volume - 1.0/6.0) < 1e-12, "tetrahedron volume is computed correctly");
        validateGeneratedMesh(parsed, volumeOptions);

        MeshData unitHex;
        unitHex.topological_dimension = 3;
        unitHex.cell_count = 1;
        unitHex.points = {{0,0,0},{1,0,0},{1,1,0},{0,1,0},{0,0,1},{1,0,1},{1,1,1},{0,1,1}};
        MeshElement hexCell; hexCell.gmsh_type = 5; hexCell.dimension = 3;
        hexCell.point_indices = {0,1,2,3,4,5,6,7}; unitHex.elements.push_back(hexCell);
        const auto hexStats = analyse(unitHex);
        check(hexStats.hexahedra == 1 && hexStats.degenerate_cells == 0,
              "unit hexahedron is classified and passes volume screening");
        check(std::abs(hexStats.minimum_cell_volume - 1.0) < 1e-12,
              "unit hexahedron volume is computed as one");

        MeshData unitPrism;
        unitPrism.topological_dimension = 3;
        unitPrism.cell_count = 1;
        unitPrism.points = {{0,0,0},{1,0,0},{0,1,0},{0,0,1},{1,0,1},{0,1,1}};
        MeshElement prismCell; prismCell.gmsh_type = 6; prismCell.dimension = 3;
        prismCell.point_indices = {0,1,2,3,4,5}; unitPrism.elements.push_back(prismCell);
        const auto prismStats = analyse(unitPrism);
        check(prismStats.prisms == 1 && prismStats.degenerate_cells == 0,
              "unit right prism is classified and passes volume screening");
        check(std::abs(prismStats.minimum_cell_volume - 0.5) < 1e-12,
              "unit right prism volume is computed as one half");

        MeshData unitPyramid;
        unitPyramid.topological_dimension = 3;
        unitPyramid.cell_count = 1;
        unitPyramid.points = {{0,0,0},{1,0,0},{1,1,0},{0,1,0},{0.5,0.5,1}};
        MeshElement pyramidCell; pyramidCell.gmsh_type = 7; pyramidCell.dimension = 3;
        pyramidCell.point_indices = {0,1,2,3,4}; unitPyramid.elements.push_back(pyramidCell);
        const auto pyramidStats = analyse(unitPyramid);
        check(pyramidStats.pyramids == 1 && pyramidStats.degenerate_cells == 0,
              "unit square pyramid is classified and passes volume screening");
        check(std::abs(pyramidStats.minimum_cell_volume - 1.0/3.0) < 1e-12,
              "unit square pyramid volume is computed as one third");

        auto wrongDimension = parsed;
        wrongDimension.mesh.topological_dimension = 2;
        throws([&] { validateGeneratedMesh(wrongDimension, volumeOptions); }, "generated mesh validation rejects a dimension mismatch");
        auto empty = parsed;
        empty.mesh.cell_count = 0;
        throws([&] { validateGeneratedMesh(empty, volumeOptions); }, "generated mesh validation rejects empty top-dimensional cells");
        auto unassigned = parsed;
        unassigned.mesh.faces.front().patch_index = -1;
        unassigned.mesh.faces.front().patch_indices.clear();
        unassigned.statistics.unassigned_boundary_faces = 1;
        throws([&] { validateGeneratedMesh(unassigned, volumeOptions); }, "generated mesh validation rejects unassigned exterior faces");
        auto nonManifold = parsed;
        nonManifold.statistics.non_manifold_faces = 1;
        throws([&] { validateGeneratedMesh(nonManifold, volumeOptions); }, "generated mesh validation rejects non-manifold faces");
        auto degenerateCell = parsed;
        degenerateCell.statistics.degenerate_cells = 1;
        throws([&] { validateGeneratedMesh(degenerateCell, volumeOptions); }, "generated mesh validation rejects degenerate volume cells");
        auto degenerateFace = parsed;
        degenerateFace.statistics.degenerate_faces = 1;
        throws([&] { validateGeneratedMesh(degenerateFace, volumeOptions); }, "generated mesh validation rejects degenerate boundary faces");
        auto noVolumeGroup = parsed;
        noVolumeGroup.statistics.physical_volume_groups = 0;
        throws([&] { validateGeneratedMesh(noVolumeGroup, volumeOptions); }, "generated mesh validation rejects missing physical fluid regions");

        const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto tempDir = fs::temp_directory_path() / ("cfdw_gmsh_transaction_" + std::to_string(suffix));
        fs::create_directories(tempDir);
        const auto output = tempDir / "result.msh";
        const auto temp = tempDir / "result.tmp.msh";
        const auto staleBackupSentinel = tempDir / "result.msh.cfdw-backup";
        { std::ofstream stream(output); stream << "old-valid-mesh"; }
        { std::ofstream stream(staleBackupSentinel); stream << "do-not-delete"; }
        { std::ofstream stream(temp); stream << "new-validated-mesh"; }
        commitGeneratedMeshFile(temp, output);
        std::ifstream sentinelStream(staleBackupSentinel);
        const std::string sentinelValue((std::istreambuf_iterator<char>(sentinelStream)), {});
        check(sentinelValue == "do-not-delete", "mesh commit does not delete unrelated pre-existing backup-like files");
        std::ifstream outputStream(output);
        const std::string value((std::istreambuf_iterator<char>(outputStream)), {});
        check(value == "new-validated-mesh", "transactional mesh commit replaces output after validation");
        check(!fs::exists(temp), "transactional mesh commit consumes temporary output");
        throws([&] { commitGeneratedMeshFile(temp, output); }, "missing temporary output cannot replace the existing mesh");
        std::ifstream outputAgain(output);
        const std::string retained((std::istreambuf_iterator<char>(outputAgain)), {});
        check(retained == "new-validated-mesh", "failed transaction leaves the previous mesh intact");
        std::error_code cleanupError;
        fs::remove_all(tempDir, cleanupError);
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "UNCAUGHT: " << error.what() << '\n';
    }
    if (failures) { std::cerr << failures << " Gmsh meshing contract test(s) failed.\n"; return 1; }
    std::cout << checks << " Gmsh meshing checks passed.\n";
    return 0;
}
