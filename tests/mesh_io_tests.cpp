#include "mesh/mesh_io.h"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <fstream>
#include <iterator>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
int failures = 0;
int checks = 0;
void check(bool condition, const std::string& message)
{
    ++checks;
    if (!condition) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
}

int main()
{
    const std::filesystem::path root = CFDWORKBENCH_SOURCE_DIR;
    try {
        const auto gmsh22 = cfdworkbench::mesh::readGmsh(root / "tests/fixtures/gmsh22_square.msh");
        check(gmsh22.mesh.points.size() == 4, "Gmsh 2.2 imports four points");
        check(gmsh22.mesh.elements.size() == 6, "Gmsh 2.2 imports six elements");
        check(gmsh22.mesh.cell_count == 2, "Gmsh 2.2 detects two 2D cells");
        check(gmsh22.mesh.boundary_patches.size() == 3, "Gmsh 2.2 maps physical boundary groups");
        check(gmsh22.mesh.boundary_patches.front().name == "inlet", "Gmsh 2.2 preserves physical names");
        check(gmsh22.statistics.edges == 5, "Gmsh 2.2 computes unique surface edges");
        check(gmsh22.statistics.degenerate_faces == 0, "Gmsh 2.2 triangle cells are non-degenerate");

        const auto gmsh41 = cfdworkbench::mesh::readGmsh(root / "tests/fixtures/gmsh41_square.msh");
        check(gmsh41.mesh.format == cfdworkbench::mesh::MeshFormat::Gmsh41, "Gmsh 4.1 format recognized");
        check(gmsh41.mesh.points.size() == 4, "Gmsh 4.1 imports block-encoded nodes");
        check(gmsh41.mesh.elements.size() == 6, "Gmsh 4.1 imports block-encoded elements");
        check(gmsh41.mesh.cell_count == 2, "Gmsh 4.1 detects top-dimensional cells");
        check(gmsh41.mesh.boundary_patches.size() == 3, "Gmsh 4.1 resolves entity physical tags");
        check(gmsh41.mesh.physical_groups.size() == 4, "Gmsh 4.1 preserves all named physical groups, including the 2D fluid surface");
        const auto fluidGroup = std::find_if(gmsh41.mesh.physical_groups.begin(), gmsh41.mesh.physical_groups.end(),
            [](const auto& group) { return group.name == "fluid"; });
        check(fluidGroup != gmsh41.mesh.physical_groups.end() && fluidGroup->dimension == 2
              && fluidGroup->physical_tag == 4 && fluidGroup->entity_tags == std::vector<int>{1}
              && fluidGroup->element_count == 2,
              "Gmsh 4.1 preserves fluid physical tag, dimension, entity membership and element count");
        const auto inletPatch = std::find_if(gmsh41.mesh.boundary_patches.begin(), gmsh41.mesh.boundary_patches.end(),
            [](const auto& patch) { return patch.name == "inlet"; });
        check(inletPatch != gmsh41.mesh.boundary_patches.end() && inletPatch->dimension == 1
              && inletPatch->entity_tags == std::vector<int>{1},
              "Gmsh 4.1 boundary curve patch retains geometric entity association");

        // Windows Gmsh builds commonly emit CRLF. Exercise the same parser
        // with CRLF line endings and a UTF-8 BOM, without changing the source fixture.
        const auto fixturePath = root / "tests/fixtures/gmsh41_square.msh";
        std::ifstream fixtureInput(fixturePath, std::ios::binary);
        const std::string fixtureText((std::istreambuf_iterator<char>(fixtureInput)),
                                      std::istreambuf_iterator<char>());
        const auto uniqueSuffix = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto windowsMeshPath = std::filesystem::temp_directory_path() /
            ("cfdworkbench_gmsh41_crlf_" + std::to_string(uniqueSuffix) + ".msh");
        {
            std::ofstream windowsMesh(windowsMeshPath, std::ios::binary);
            windowsMesh.write("\xEF\xBB\xBF", 3);
            for (const char ch : fixtureText) {
                if (ch == '\n') windowsMesh.put('\r');
                windowsMesh.put(ch);
            }
        }
        const auto gmsh41Windows = cfdworkbench::mesh::readGmsh(windowsMeshPath);
        check(gmsh41Windows.mesh.format == cfdworkbench::mesh::MeshFormat::Gmsh41,
              "Gmsh 4.1 with Windows CRLF and UTF-8 BOM is recognized");
        check(gmsh41Windows.mesh.points.size() == 4 && gmsh41Windows.mesh.elements.size() == 6,
              "Gmsh 4.1 Windows line endings preserve nodes and elements");
        std::error_code removeError;
        std::filesystem::remove(windowsMeshPath, removeError);

        const auto invalidHeaderPath = std::filesystem::temp_directory_path() /
            ("cfdworkbench_invalid_msh_header_" + std::to_string(uniqueSuffix) + ".msh");
        {
            std::ofstream invalidHeader(invalidHeaderPath, std::ios::binary);
            invalidHeader << "Gmsh produced a log instead of a mesh\r\n";
        }
        bool diagnosticIncludesFileContext = false;
        try { (void)cfdworkbench::mesh::readGmsh(invalidHeaderPath); }
        catch (const std::exception& error) {
            const std::string message = error.what();
            diagnosticIncludesFileContext = message.find("First bytes:") != std::string::npos &&
                                            message.find("Gmsh produced a log") != std::string::npos;
        }
        check(diagnosticIncludesFileContext, "Missing MeshFormat error reports file size and leading content");
        std::filesystem::remove(invalidHeaderPath, removeError);

        const auto tetra = cfdworkbench::mesh::readGmsh(root / "tests/fixtures/gmsh22_tetra.msh");
        check(tetra.mesh.topological_dimension == 3, "Gmsh tetrahedral mesh is recognized as 3D");
        check(tetra.mesh.cell_count == 1, "Gmsh tetrahedral volume cell is counted");
        check(tetra.statistics.faces == 4, "Gmsh tetra boundary triangles are counted");
        check(tetra.statistics.edges == 6, "Gmsh tetra boundary triangles yield six unique edges");
        check(tetra.statistics.degenerate_faces == 0, "Gmsh tetra boundary faces are non-degenerate");
        check(tetra.mesh.faces.size() == 4, "3D volume topology reconstructs all tetra faces");
        check(tetra.statistics.tetrahedra == 1, "3D element statistics classify tetrahedra");
        check(tetra.statistics.degenerate_cells == 0, "valid tetrahedron passes volume degeneracy screening");
        check(std::abs(tetra.statistics.minimum_cell_volume - 1.0 / 6.0) < 1e-12, "tetrahedron volume is computed from corner nodes");

        const auto multiPhysical = cfdworkbench::mesh::readGmsh(root / "tests/fixtures/gmsh41_tetra_multi_physical.msh");
        check(multiPhysical.mesh.faces.size() == 4, "Gmsh 4.1 reconstructs tetra faces from volume connectivity");
        check(multiPhysical.mesh.boundary_patches.size() == 2, "Gmsh 4.1 retains multiple physical groups on a surface entity");
        check(multiPhysical.mesh.faces.front().patch_indices.size() == 2, "Gmsh 4.1 reconstructed face retains all physical group memberships");
        check(multiPhysical.statistics.unassigned_boundary_faces == 0, "all tetra boundary faces are assigned to physical groups");
        check(multiPhysical.statistics.ambiguous_boundary_faces == 1,
              "MSH 4.1 identifies one boundary face assigned to overlapping physical groups");
        check(multiPhysical.statistics.physical_volume_groups == 1 && multiPhysical.statistics.unassigned_volume_cells == 0,
              "MSH 4.1 detects the named fluid volume group");

        const auto quadraticTetra = cfdworkbench::mesh::readGmsh(root / "tests/fixtures/gmsh22_quadratic_tetra.msh");
        check(quadraticTetra.mesh.cell_count == 1 && quadraticTetra.statistics.tetrahedra == 1,
              "second-order tetrahedral volume element is imported");
        check(quadraticTetra.mesh.faces.size() == 4,
              "second-order tetrahedral face topology is reconstructed from corner nodes");
        check(quadraticTetra.statistics.unassigned_boundary_faces == 0,
              "quadratic surface elements map to reconstructed faces despite midside nodes");
        check(quadraticTetra.statistics.degenerate_cells == 0,
              "quadratic tetrahedron passes linear-corner volume screening");

        bool binaryRejected = false;
        try { (void)cfdworkbench::mesh::readGmsh(root / "tests/fixtures/gmsh_binary.msh"); }
        catch (const std::exception& error) { binaryRejected = std::string(error.what()).find("Binary") != std::string::npos; }
        check(binaryRejected, "Binary Gmsh meshes are rejected with explicit conversion guidance");

        auto degenerate = gmsh22.mesh;
        degenerate.points[2] = degenerate.points[1];
        check(cfdworkbench::mesh::analyse(degenerate).degenerate_faces > 0, "Degenerate Gmsh faces are detected by the local quality check");
        auto invalidConnectivity = gmsh22.mesh;
        invalidConnectivity.elements.front().point_indices.front() = invalidConnectivity.points.size() + 5;
        check(cfdworkbench::mesh::analyse(invalidConnectivity).invalid_connectivity > 0, "Out-of-range Gmsh connectivity is detected");

        const auto foam = cfdworkbench::mesh::readOpenFoamPolyMesh(root / "tests/fixtures/openfoam_cube/constant/polyMesh");
        check(foam.mesh.points.size() == 8, "OpenFOAM polyMesh imports points");
        check(foam.mesh.faces.size() == 6, "OpenFOAM polyMesh imports face connectivity");
        check(foam.mesh.cell_count == 1, "OpenFOAM owner/neighbour labels infer cell count");
        check(foam.mesh.boundary_patches.size() == 1, "OpenFOAM boundary patch parsed");
        check(foam.mesh.boundary_patches.front().name == "walls", "OpenFOAM patch name preserved");
        check(foam.mesh.boundary_patches.front().type == "wall", "OpenFOAM patch type parsed");
        check(foam.mesh.faces.front().patch_index == 0, "OpenFOAM patch range assigned to faces");
        check(foam.statistics.edges == 12, "Cube unique edges are counted");
        check(foam.statistics.degenerate_faces == 0, "Cube faces pass local area check");
        check(foam.statistics.invalid_connectivity == 0, "Cube connectivity indices are valid");
        check(std::abs(foam.statistics.maximum_edge_length - 1.0) < 1e-12, "Cube max edge length is one");

        bool rejected = false;
        try { (void)cfdworkbench::mesh::readOpenFoamPolyMesh(root / "tests/fixtures/missing_polyMesh"); }
        catch (const std::exception&) { rejected = true; }
        check(rejected, "Missing OpenFOAM polyMesh directory is rejected");
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "UNCAUGHT: " << error.what() << '\n';
    }

    if (failures != 0) { std::cerr << failures << " mesh I/O test(s) failed.\n"; return 1; }
    std::cout << checks << " mesh I/O checks passed.\n";
    return 0;
}
