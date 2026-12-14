#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace cfdworkbench::mesh {

enum class MeshFormat { Gmsh22, Gmsh41, OpenFoamPolyMesh };

struct Point3D {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct MeshElement {
    int gmsh_type = 0;
    int dimension = 0;
    int physical_tag = 0; // Primary physical tag retained for compatibility.
    int entity_tag = 0;   // Gmsh geometric entity tag (dimension is element.dimension).
    std::string physical_name;
    std::vector<int> physical_tags;
    std::vector<std::string> physical_names;
    std::vector<std::size_t> point_indices;
};

struct MeshFace {
    std::vector<std::size_t> point_indices;
    int owner = -1;
    int neighbour = -1;
    int patch_index = -1; // Primary patch index retained for compatibility.
    int incidence_count = 1;
    std::vector<int> patch_indices;
};

struct BoundaryPatch {
    std::string name;
    std::string type;
    std::size_t start_face = 0;
    std::size_t face_count = 0;
    int physical_tag = 0;
    int dimension = -1;
    std::vector<int> entity_tags;
};

// A physical group is retained independently of boundary-patch presentation.
// This preserves 2D fluid surfaces and 3D fluid volumes as well as boundary
// curves/surfaces, including their geometric entity memberships.
struct PhysicalGroup {
    std::string name;
    int dimension = -1;
    int physical_tag = 0;
    std::vector<int> entity_tags;
    std::size_t element_count = 0;
};

struct MeshData {
    MeshFormat format = MeshFormat::Gmsh22;
    std::filesystem::path source_path;
    std::vector<Point3D> points;
    std::vector<MeshElement> elements;
    std::vector<MeshFace> faces;
    std::vector<BoundaryPatch> boundary_patches;
    std::vector<PhysicalGroup> physical_groups;
    std::size_t cell_count = 0;
    int topological_dimension = 0;
};

struct MeshStatistics {
    std::size_t points = 0;
    std::size_t elements = 0;
    std::size_t cells = 0;
    std::size_t faces = 0;
    std::size_t internal_faces = 0;
    std::size_t boundary_faces = 0;
    std::size_t edges = 0;
    std::size_t boundary_patches = 0;
    std::size_t physical_volume_groups = 0;
    std::size_t physical_domain_groups = 0; // physical groups on the topological dimension
    std::size_t unassigned_boundary_elements = 0; // 2D boundary curves or 3D boundary surfaces
    Point3D bounds_min;
    Point3D bounds_max;
    double minimum_edge_length = 0.0;
    double maximum_edge_length = 0.0;
    std::size_t degenerate_faces = 0;
    std::size_t invalid_connectivity = 0;
    std::size_t tetrahedra = 0;
    std::size_t hexahedra = 0;
    std::size_t prisms = 0;
    std::size_t pyramids = 0;
    std::size_t degenerate_cells = 0;
    std::size_t non_manifold_faces = 0;
    std::size_t unassigned_boundary_faces = 0;
    std::size_t ambiguous_boundary_faces = 0;
    std::size_t unassigned_volume_cells = 0;
    double minimum_cell_volume = 0.0;
    double maximum_cell_volume = 0.0;
};

struct MeshLoadResult {
    MeshData mesh;
    MeshStatistics statistics;
    std::vector<std::string> warnings;
};

// Reads ASCII Gmsh 2.2 and 4.1 files. Binary files and unsupported element
// types are rejected with an actionable diagnostic rather than guessed.
[[nodiscard]] MeshLoadResult readGmsh(const std::filesystem::path& file);

// Reads the standard ASCII OpenFOAM constant/polyMesh files: points, faces,
// owner, neighbour and boundary. This reader intentionally does not attempt
// to load binary or compressed OpenFOAM files.
[[nodiscard]] MeshLoadResult readOpenFoamPolyMesh(const std::filesystem::path& polyMeshDirectory);

[[nodiscard]] MeshStatistics analyse(const MeshData& mesh);
[[nodiscard]] std::string formatName(MeshFormat format);

} // namespace cfdworkbench::mesh
