#pragma once

#include "mesh/mesh_io.h"

#include <filesystem>
#include <string>
#include <vector>

namespace cfdworkbench::mesh {

enum class GmshMeshDimension { Surface2D = 2, Volume3D = 3 };
enum class GmshAlgorithm3D { Delaunay = 1, Frontal = 4, Hxt = 10 };
enum class GmshEndAxis { None, X, Y, Z };

struct GmshMeshingOptions {
    GmshMeshDimension dimension = GmshMeshDimension::Volume3D;
    double minimum_element_size = 0.0; // Zero leaves Gmsh's automatic value.
    double maximum_element_size = 0.0; // Zero leaves Gmsh's automatic value.
    double global_size_factor = 1.0;
    double elements_per_2pi_curvature = 0.0; // Zero disables curvature sizing.
    GmshAlgorithm3D algorithm_3d = GmshAlgorithm3D::Delaunay;
    int element_order = 1;
    bool optimize = true;
    GmshEndAxis inlet_outlet_axis = GmshEndAxis::None;
};

// Validate UI- or project-supplied settings before constructing a process.
void validateGmshMeshingOptions(const GmshMeshingOptions& options);

// Return argv components, never a shell-joined command string. Callers must
// pass this vector directly to QProcess/std::process APIs.
[[nodiscard]] std::vector<std::string> buildGmshArguments(
    const std::filesystem::path& input,
    const std::filesystem::path& output,
    const GmshMeshingOptions& options);

// Create a self-contained Gmsh script that imports a CAD solid and creates
// fluid/wall physical groups. Optional end-axis classification creates inlet
// and outlet physical groups from the imported solid's bounding box.
[[nodiscard]] std::string buildCadMeshingScript(
    const std::filesystem::path& cadFile,
    const GmshMeshingOptions& options);

// Create a Gmsh STL-to-volume script. The STL must describe a closed,
// consistently oriented surface suitable for volume reconstruction.
[[nodiscard]] std::string buildStlMeshingScript(
    const std::filesystem::path& stlFile,
    const GmshMeshingOptions& options);

// Validate a newly generated mesh before it is accepted as a project asset.
// Throws with an actionable diagnostic on dimension, empty-mesh, invalid
// connectivity, degeneracy, non-manifold topology, missing physical regions,
// missing boundary coverage or ambiguous multi-patch boundary assignments.
void validateGeneratedMesh(const MeshLoadResult& result, const GmshMeshingOptions& options);

// Replace output with a generated temporary MSH file. Existing output is
// backed up and restored if replacement fails; source and output must differ.
void commitGeneratedMeshFile(const std::filesystem::path& temporaryFile,
                             const std::filesystem::path& outputFile);

} // namespace cfdworkbench::mesh
