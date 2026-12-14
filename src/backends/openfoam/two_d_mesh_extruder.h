#pragma once

#include "mesh/mesh_io.h"
#include "physics/engineering_model_setup.h"

#include <filesystem>
#include <string>

namespace cfdworkbench::openfoam {

struct TwoDExtrusionResult {
    std::filesystem::path meshFile;
    mesh::MeshData extrudedMesh;
    physics::EngineeringModelConfiguration extrudedEngineeringModel;
    double extrusionThickness = 0.0;
};

// Converts a planar Gmsh 2D triangle/quad mesh to an ASCII MSH 2.2 one-cell
// prism/hex mesh. The original surface physical groups become volume regions;
// original curve groups become extruded side patches; frontAndBack is created
// as the two empty-direction boundary surfaces.
class TwoDMeshExtruder final {
public:
    [[nodiscard]] static TwoDExtrusionResult extrude(
        const mesh::MeshData& source,
        const physics::EngineeringModelConfiguration& engineeringModel,
        double thickness,
        const std::filesystem::path& outputMeshFile);
};

} // namespace cfdworkbench::openfoam
