#pragma once

#include "backends/openfoam/physics_configuration.h"
#include "mesh/mesh_io.h"

#include <array>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

namespace cfdworkbench::physics {

enum class CellZoneRole {
    Unassigned,
    Fluid
};

enum class BoundaryConditionType {
    Unassigned,
    VelocityInlet,
    PressureOutlet,
    NoSlipWall,
    SlipWall,
    Symmetry,
    ZeroGradient
};

struct CellZoneDefinition {
    std::string name;
    int physicalTag = 0; // 0 means not applicable for native OpenFOAM meshes.
    std::size_t cellCount = 0;
};

struct BoundaryPatchDefinition {
    std::string name;
    int physicalTag = 0; // 0 means the patch is identified by its native OpenFOAM name.
    std::size_t faceCount = 0;
    BoundaryConditionType suggestedCondition = BoundaryConditionType::Unassigned;
};

struct CellZoneConfiguration {
    std::string name;
    int physicalTag = 0; // 0 is reserved for sources without Gmsh physical groups.
    std::size_t cellCount = 0;
    CellZoneRole role = CellZoneRole::Unassigned;
    std::string materialName;
};

struct BoundaryConditionConfiguration {
    std::string name;
    int physicalTag = 0; // 0 is valid for native OpenFOAM polyPatches.
    std::size_t faceCount = 0;
    // Legacy combined role retained for loading and compatibility with older
    // project files. New projects use the independent OpenFOAM field choices
    // below; U and p are written separately.
    BoundaryConditionType type = BoundaryConditionType::Unassigned;
    std::array<double, 3> velocity{{0.0, 0.0, 0.0}}; // U value / gradient / inletValue as selected
    double kinematicPressure = 0.0; // p value / gradient / inletValue / p0 as selected
    // Added after the original aggregate fields to preserve source compatibility.
    std::string meshPatchType; // patch, wall, symmetryPlane or wedge; geometric, not a field BC
    std::string velocityCondition;
    std::string pressureCondition;
};

// Engineering model state for imported 2D/3D Gmsh meshes and native 3D
// OpenFOAM polyMesh. Gmsh identities use positive physical tags; native
// polyMesh identities use patch names/types and store physicalTag == 0.
// This is deliberately separate from the legacy case-writing Phase 6 service:
// the project persists validated engineering intent first; case generation
// translates it into Foundation 14 dictionaries and mesh-zone metadata later.
struct EngineeringModelConfiguration {
    std::string meshSignature;
    std::string materialName = "Water";
    double density = 1000.0;                 // kg/m^3
    double dynamicViscosity = 1.0e-3;        // Pa s
    openfoam::TurbulenceModel turbulenceModel = openfoam::TurbulenceModel::Laminar;
    openfoam::TurbulenceWallTreatment turbulenceWallTreatment = openfoam::TurbulenceWallTreatment::StandardWallFunctions;

    std::array<double, 3> initialVelocity{{0.0, 0.0, 0.0}}; // m/s
    double initialKinematicPressure = 0.0;  // m^2/s^2, incompressible p
    int pressureReferenceCell = 0;
    double pressureReferenceValue = 0.0;    // m^2/s^2

    double turbulenceIntensity = 0.05;      // fraction, e.g. 0.05 = 5%
    double turbulenceLengthScale = 0.01;    // m

    std::vector<CellZoneConfiguration> cellZones;
    std::vector<BoundaryConditionConfiguration> boundaryConditions;
};

struct MeshModelDefinitions {
    std::vector<CellZoneDefinition> cellZones;
    std::vector<BoundaryPatchDefinition> boundaryPatches;
    std::size_t totalCells = 0;
    std::size_t totalBoundaryFaces = 0;
};

class EngineeringModelSetupError final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

[[nodiscard]] MeshModelDefinitions discoverMeshModelDefinitions(const mesh::MeshData& mesh);
[[nodiscard]] std::string meshModelSignature(const mesh::MeshData& mesh);
[[nodiscard]] EngineeringModelConfiguration makeDefaultEngineeringModelConfiguration(
    const mesh::MeshData& mesh);
[[nodiscard]] std::vector<std::string> validateEngineeringModelConfiguration(
    const mesh::MeshData& mesh, const EngineeringModelConfiguration& configuration,
    bool allowExtruded2DEmptyPatch = false);
[[nodiscard]] std::string serializeEngineeringModelConfiguration(
    const EngineeringModelConfiguration& configuration);
[[nodiscard]] EngineeringModelConfiguration deserializeEngineeringModelConfiguration(
    const std::string& serialized);
[[nodiscard]] std::string summarizeEngineeringModelConfiguration(
    const EngineeringModelConfiguration& configuration);

[[nodiscard]] const char* cellZoneRoleName(CellZoneRole role) noexcept;
[[nodiscard]] const char* boundaryConditionTypeName(BoundaryConditionType type) noexcept;
[[nodiscard]] const char* engineeringTurbulenceModelName(
    openfoam::TurbulenceModel model) noexcept;

} // namespace cfdworkbench::physics
