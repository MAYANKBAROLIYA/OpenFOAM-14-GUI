#include "physics/engineering_model_setup.h"
#include "mesh/mesh_io.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

void check(bool condition, const std::string& message)
{
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

cfdworkbench::mesh::MeshData makeFourPatchTetra()
{
    const auto root = std::filesystem::path(CFDWORKBENCH_SOURCE_DIR);
    auto loaded = cfdworkbench::mesh::readGmsh(root / "tests/fixtures/gmsh22_tetra.msh");
    auto mesh = std::move(loaded.mesh);
    mesh.boundary_patches = {
        {"inlet", "gmshPhysicalGroup", 0, 1, 11, 2, {}},
        {"outlet", "gmshPhysicalGroup", 0, 1, 12, 2, {}},
        {"walls_top", "gmshPhysicalGroup", 0, 1, 13, 2, {}},
        {"walls_bottom", "gmshPhysicalGroup", 0, 1, 14, 2, {}}
    };

    std::size_t surfaceIndex = 0;
    for (auto& element : mesh.elements) {
        if (element.dimension == 2) {
            const int tag = static_cast<int>(11 + surfaceIndex);
            const std::string name = mesh.boundary_patches[surfaceIndex].name;
            element.physical_tag = tag;
            element.physical_tags = {tag};
            element.physical_name = name;
            element.physical_names = {name};
            ++surfaceIndex;
        } else if (element.dimension == 3) {
            element.physical_tag = 21;
            element.physical_tags = {21};
            element.physical_name = "fluid";
            element.physical_names = {"fluid"};
        }
    }
    check(surfaceIndex == 4, "the base tetra fixture exposes four boundary surface elements");
    for (std::size_t i = 0; i < mesh.faces.size(); ++i) {
        mesh.faces[i].patch_index = static_cast<int>(i);
        mesh.faces[i].patch_indices = {static_cast<int>(i)};
        mesh.faces[i].neighbour = -1;
    }
    return mesh;
}

} // namespace

int main()
{
    using namespace cfdworkbench::physics;
    using cfdworkbench::openfoam::TurbulenceModel;

    try {
        auto mesh = makeFourPatchTetra();
        const auto definitions = discoverMeshModelDefinitions(mesh);
        check(definitions.cellZones.size() == 1, "discover the physical volume region from MSH elements");
        check(definitions.cellZones.front().name == "fluid", "preserve the physical volume group name");
        check(definitions.cellZones.front().physicalTag == 21, "preserve the physical volume tag");
        check(definitions.cellZones.front().cellCount == 1, "count volume cells in a physical region");
        check(definitions.boundaryPatches.size() == 4, "discover all named physical boundary patches");
        check(definitions.totalCells == 1 && definitions.totalBoundaryFaces == 4,
              "report the 3D cell and exterior-face totals");

        auto configuration = makeDefaultEngineeringModelConfiguration(mesh);
        check(configuration.cellZones.size() == 1
              && configuration.cellZones.front().role == CellZoneRole::Fluid,
              "default every discovered volume region to the supported fluid-domain assignment");
        check(configuration.boundaryConditions.size() == 4,
              "create one boundary-condition record for every named physical patch");
        check(configuration.boundaryConditions[0].type == BoundaryConditionType::VelocityInlet,
              "suggest velocity inlet for inlet-named patch");
        check(configuration.boundaryConditions[1].type == BoundaryConditionType::PressureOutlet,
              "suggest pressure outlet for outlet-named patch");
        check(configuration.boundaryConditions[2].type == BoundaryConditionType::NoSlipWall
              && configuration.boundaryConditions[3].type == BoundaryConditionType::NoSlipWall,
              "suggest no-slip wall for wall-named patches");
        check(validateEngineeringModelConfiguration(mesh, configuration).empty(),
              "accept a complete valid 3D laminar engineering model");

        // ShipMesher + blockMesh/snappyHexMesh produces a native OpenFOAM
        // polyMesh. Its boundary patches have stable names/types and face
        // ranges, but intentionally have no Gmsh physical tags (tag == 0).
        // Verify the complete Engineering Model persistence path, not just
        // mesh discovery, so a project can be saved and reopened safely.
        const auto nativeMesh = cfdworkbench::mesh::readOpenFoamPolyMesh(
            std::filesystem::path(CFDWORKBENCH_SOURCE_DIR)
                / "tests/fixtures/openfoam_cube/constant/polyMesh").mesh;
        const auto nativeModel = makeDefaultEngineeringModelConfiguration(nativeMesh);
        check(nativeModel.cellZones.empty(),
              "native ShipMesher/OpenFOAM polyMesh does not invent Gmsh cell-zone tags");
        check(nativeModel.boundaryConditions.size() == nativeMesh.boundary_patches.size()
              && !nativeModel.boundaryConditions.empty()
              && nativeModel.boundaryConditions.front().physicalTag == 0,
              "native boundary conditions use zero as the no-Gmsh-tag sentinel");
        const auto nativeSerialized = serializeEngineeringModelConfiguration(nativeModel);
        const auto nativeRestored = deserializeEngineeringModelConfiguration(nativeSerialized);
        check(nativeRestored.boundaryConditions.size() == nativeModel.boundaryConditions.size()
              && nativeRestored.boundaryConditions.front().physicalTag == 0,
              "serialize/deserialize preserves native OpenFOAM patch identities without physical tags");
        check(validateEngineeringModelConfiguration(nativeMesh, nativeRestored).empty(),
              "reopened native OpenFOAM Engineering Model validates against named polyMesh patches");

        // Model a snappyHexMesh result with multiple independently named
        // patches (the topology of the uploaded ShipMesher workflow) rather
        // than relying only on the one-patch cube parser fixture.
        auto snappyStyleMesh = nativeMesh;
        snappyStyleMesh.boundary_patches = {
            {"waterinlet", "patch", 0, 1, 0, -1, {}},
            {"outlet", "patch", 1, 1, 0, -1, {}},
            {"side", "wall", 2, 1, 0, -1, {}},
            {"bottom", "wall", 3, 1, 0, -1, {}},
            {"top", "wall", 4, 1, 0, -1, {}},
            {"hull", "wall", 5, 1, 0, -1, {}}
        };
        for (std::size_t face = 0; face < snappyStyleMesh.faces.size(); ++face) {
            snappyStyleMesh.faces[face].patch_index = static_cast<int>(face);
            snappyStyleMesh.faces[face].patch_indices = {static_cast<int>(face)};
        }
        const auto snappyStyleModel = makeDefaultEngineeringModelConfiguration(snappyStyleMesh);
        const auto snappyStyleRestored = deserializeEngineeringModelConfiguration(
            serializeEngineeringModelConfiguration(snappyStyleModel));
        check(snappyStyleRestored.boundaryConditions.size() == 6
              && std::all_of(snappyStyleRestored.boundaryConditions.begin(), snappyStyleRestored.boundaryConditions.end(),
                    [](const auto& patch) { return patch.physicalTag == 0; }),
              "round-trip every named snappyHexMesh boundary without inventing physical tags");
        check(validateEngineeringModelConfiguration(snappyStyleMesh, snappyStyleRestored).empty(),
              "validate a multi-patch snappyHexMesh Engineering Model after project reload");
        const auto findNativePatch = [&](const std::string& name) -> const BoundaryConditionConfiguration* {
            const auto it = std::find_if(snappyStyleRestored.boundaryConditions.begin(), snappyStyleRestored.boundaryConditions.end(),
                [&](const auto& patch) { return patch.name == name; });
            return it == snappyStyleRestored.boundaryConditions.end() ? nullptr : &*it;
        };
        const auto* topPatch = findNativePatch("top");
        const auto* bottomPatch = findNativePatch("bottom");
        const auto* sidePatch = findNativePatch("side");
        const auto* hullPatch = findNativePatch("hull");
        check(topPatch && topPatch->meshPatchType == "wall" && topPatch->type == BoundaryConditionType::SlipWall
              && topPatch->velocityCondition == "slip" && topPatch->pressureCondition == "fixedFluxPressure",
              "default ShipMesher top to wall polyPatch with slip U and fixedFluxPressure");
        check(bottomPatch && bottomPatch->meshPatchType == "wall" && bottomPatch->type == BoundaryConditionType::SlipWall
              && bottomPatch->velocityCondition == "slip" && bottomPatch->pressureCondition == "fixedFluxPressure",
              "default ShipMesher bottom to wall polyPatch with slip U and fixedFluxPressure");
        check(sidePatch && sidePatch->meshPatchType == "wall" && sidePatch->type == BoundaryConditionType::NoSlipWall
              && sidePatch->velocityCondition == "noSlip",
              "default ShipMesher side to a no-slip wall");
        check(hullPatch && hullPatch->meshPatchType == "wall" && hullPatch->type == BoundaryConditionType::NoSlipWall
              && hullPatch->velocityCondition == "noSlip",
              "default ShipMesher hull to a no-slip wall");

        auto missingGmshTag = configuration;
        missingGmshTag.boundaryConditions.front().physicalTag = 0;
        check(!validateEngineeringModelConfiguration(mesh, missingGmshTag).empty(),
              "Gmsh mesh validation still rejects missing physical tags after native-tag compatibility is added");
        check(configuration.boundaryConditions[0].velocity == std::array<double, 3>{{1.0, 0.0, 0.0}},
              "give a suggested velocity inlet a non-zero starter velocity");
        check(configuration.boundaryConditions[2].velocity == std::array<double, 3>{{0.0, 0.0, 0.0}}
              && configuration.boundaryConditions[3].velocity == std::array<double, 3>{{0.0, 0.0, 0.0}},
              "keep suggested no-slip wall velocities at zero by default");

        auto closedDomain = configuration;
        for (auto& patch : closedDomain.boundaryConditions) {
            patch.type = BoundaryConditionType::NoSlipWall;
            patch.velocity = {{0.0, 0.0, 0.0}};
        }
        check(validateEngineeringModelConfiguration(mesh, closedDomain).empty(),
              "accept a closed all-wall domain without artificial inlet/outlet patches");
        auto inletOnly = configuration;
        inletOnly.boundaryConditions[1].type = BoundaryConditionType::NoSlipWall;
        check(!validateEngineeringModelConfiguration(mesh, inletOnly).empty(),
              "reject a flow-through model with an inlet but no outlet");
        auto outletOnly = configuration;
        outletOnly.boundaryConditions[0].type = BoundaryConditionType::NoSlipWall;
        check(!validateEngineeringModelConfiguration(mesh, outletOnly).empty(),
              "reject a flow-through model with an outlet but no inlet");
        auto closedRans = closedDomain;
        closedRans.turbulenceModel = TurbulenceModel::KEpsilon;
        check(!validateEngineeringModelConfiguration(mesh, closedRans).empty(),
              "require a non-zero inlet for RANS turbulence initialization");

        // The user's common one-patch enclosure is also a valid model: all
        // exterior faces share one named physical wall patch.
        auto singleWallMesh = mesh;
        singleWallMesh.boundary_patches = {{"walls", "gmshPhysicalGroup", 0, 4, 13, 2, {}}};
        for (auto& element : singleWallMesh.elements) {
            if (element.dimension == 2) {
                element.physical_tag = 13;
                element.physical_tags = {13};
                element.physical_name = "walls";
                element.physical_names = {"walls"};
            }
        }
        for (auto& face : singleWallMesh.faces) {
            if (face.neighbour < 0) {
                face.patch_index = 0;
                face.patch_indices = {0};
            }
        }
        const auto singleWallConfiguration = makeDefaultEngineeringModelConfiguration(singleWallMesh);
        check(singleWallConfiguration.boundaryConditions.size() == 1
              && singleWallConfiguration.boundaryConditions.front().type == BoundaryConditionType::NoSlipWall,
              "infer a single named walls patch as no-slip");
        check(singleWallConfiguration.boundaryConditions.front().velocity == std::array<double, 3>{{0.0, 0.0, 0.0}},
              "default the single no-slip patch to stationary velocity");
        check(validateEngineeringModelConfiguration(singleWallMesh, singleWallConfiguration).empty(),
              "allow engineering-model save for the one-patch closed enclosure mesh");

        configuration.boundaryConditions[0].velocity = {{2.0, 0.5, -0.25}};
        configuration.boundaryConditions[1].kinematicPressure = 12.5;
        configuration.initialVelocity = {{0.1, 0.2, 0.3}};
        configuration.initialKinematicPressure = 4.0;
        configuration.pressureReferenceCell = 0;
        configuration.pressureReferenceValue = 2.0;
        configuration.turbulenceModel = TurbulenceModel::KEpsilon;
        configuration.turbulenceIntensity = 0.035;
        configuration.turbulenceLengthScale = 0.02;
        check(validateEngineeringModelConfiguration(mesh, configuration).empty(),
              "accept RANS configuration with valid turbulence initialization values");

        const auto serialized = serializeEngineeringModelConfiguration(configuration);
        const auto restored = deserializeEngineeringModelConfiguration(serialized);
        check(restored.meshSignature == configuration.meshSignature,
              "round-trip the mesh signature");
        check(restored.materialName == configuration.materialName
              && restored.density == configuration.density
              && restored.dynamicViscosity == configuration.dynamicViscosity,
              "round-trip material name and physical properties");
        check(restored.turbulenceModel == configuration.turbulenceModel
              && restored.turbulenceIntensity == configuration.turbulenceIntensity
              && restored.turbulenceLengthScale == configuration.turbulenceLengthScale,
              "round-trip turbulence model and RANS initialization");
        check(restored.boundaryConditions[0].velocity == configuration.boundaryConditions[0].velocity
              && restored.boundaryConditions[1].kinematicPressure == configuration.boundaryConditions[1].kinematicPressure,
              "round-trip independent per-patch velocity and pressure values");
        check(restored.initialVelocity == configuration.initialVelocity
              && restored.initialKinematicPressure == configuration.initialKinematicPressure
              && restored.pressureReferenceCell == configuration.pressureReferenceCell
              && restored.pressureReferenceValue == configuration.pressureReferenceValue,
              "round-trip initial and pressure-reference conditions");
        check(validateEngineeringModelConfiguration(mesh, restored).empty(),
              "revalidate a restored project model against its original mesh");

        auto fieldSpecific = configuration;
        const auto setPatchFields = [&](const std::string& name, const std::string& meshType,
                                        const std::string& u, const std::string& p) {
            const auto found = std::find_if(fieldSpecific.boundaryConditions.begin(), fieldSpecific.boundaryConditions.end(),
                [&](const auto& patch) { return patch.name == name; });
            if (found != fieldSpecific.boundaryConditions.end()) {
                found->meshPatchType = meshType;
                found->velocityCondition = u;
                found->pressureCondition = p;
            }
        };
        setPatchFields("inlet", "patch", "fixedValue", "zeroGradient");
        setPatchFields("outlet", "patch", "pressureInletOutletVelocity", "fixedValue");
        setPatchFields("walls_top", "wall", "movingWallVelocity", "fixedFluxPressure");
        setPatchFields("walls_bottom", "wall", "noSlip", "zeroGradient");
        check(validateEngineeringModelConfiguration(mesh, fieldSpecific).empty(),
              "validate independent U/p selections and a moving-wall patch on the imported 3D mesh");
        const auto fieldSpecificText = serializeEngineeringModelConfiguration(fieldSpecific);
        const auto fieldSpecificRestored = deserializeEngineeringModelConfiguration(fieldSpecificText);
        check(fieldSpecificRestored.boundaryConditions[2].meshPatchType == "wall"
              && fieldSpecificRestored.boundaryConditions[2].velocityCondition == "movingWallVelocity"
              && fieldSpecificRestored.boundaryConditions[2].pressureCondition == "fixedFluxPressure",
              "persist mesh patch type and independent velocity/pressure field conditions in project format 3");

        auto spalding = fieldSpecific;
        spalding.turbulenceModel = TurbulenceModel::KOmegaSST;
        spalding.turbulenceWallTreatment = cfdworkbench::openfoam::TurbulenceWallTreatment::ContinuousSpalding;
        check(validateEngineeringModelConfiguration(mesh, spalding).empty(),
              "accept the continuous Spalding nut wall function for two-equation ship RANS models");
        const auto spaldingRestored = deserializeEngineeringModelConfiguration(serializeEngineeringModelConfiguration(spalding));
        check(spaldingRestored.turbulenceWallTreatment == cfdworkbench::openfoam::TurbulenceWallTreatment::ContinuousSpalding,
              "persist and restore the selected turbulence wall treatment");

        auto legacyFormat2 = fieldSpecificText;
        const auto format3Pos = legacyFormat2.find("format=3\n");
        if (format3Pos != std::string::npos) legacyFormat2.replace(format3Pos, 8, "format=2\n");
        const auto wallTreatmentPos = legacyFormat2.find("turbulence_wall_treatment=");
        if (wallTreatmentPos != std::string::npos) {
            const auto end = legacyFormat2.find('\n', wallTreatmentPos);
            legacyFormat2.erase(wallTreatmentPos, (end == std::string::npos ? legacyFormat2.size() : end + 1) - wallTreatmentPos);
        }
        const auto legacyFormat2Restored = deserializeEngineeringModelConfiguration(legacyFormat2);
        check(legacyFormat2Restored.turbulenceWallTreatment == cfdworkbench::openfoam::TurbulenceWallTreatment::StandardWallFunctions,
              "migrate version-2 engineering projects to standard wall functions without requiring a new property");

        auto legacyFormat1 = legacyFormat2;
        const auto format2Pos = legacyFormat1.find("format=2\n");
        if (format2Pos != std::string::npos) legacyFormat1.replace(format2Pos, 8, "format=1\n");
        for (std::size_t i = 0; i < fieldSpecific.boundaryConditions.size(); ++i) {
            const auto prefix = "boundary_patch." + std::to_string(i) + ".";
            for (const auto& key : {"mesh_patch_type", "velocity_condition", "pressure_condition"}) {
                const auto token = prefix + key + "=";
                const auto pos = legacyFormat1.find(token);
                if (pos != std::string::npos) {
                    const auto end = legacyFormat1.find('\n', pos);
                    legacyFormat1.erase(pos, (end == std::string::npos ? legacyFormat1.size() : end + 1) - pos);
                }
            }
        }
        const auto legacyRestored = deserializeEngineeringModelConfiguration(legacyFormat1);
        check(legacyRestored.boundaryConditions[2].velocityCondition == "noSlip"
              && legacyRestored.boundaryConditions[2].pressureCondition == "zeroGradient"
              && legacyRestored.boundaryConditions[2].meshPatchType == "wall",
              "migrate version-1 role-based projects to their equivalent field-specific boundary defaults");

        auto invalid = fieldSpecific;
        invalid.boundaryConditions[0].pressureCondition = "prghPressure";
        const auto prghIssues = validateEngineeringModelConfiguration(mesh, invalid);
        check(!prghIssues.empty()
              && std::any_of(prghIssues.begin(), prghIssues.end(), [](const auto& issue) { return issue.find("p_rgh") != std::string::npos; }),
              "reject prghPressure for incompressibleFluid's kinematic p field with an explicit solver-compatibility reason");
        invalid = fieldSpecific;
        invalid.boundaryConditions[0].pressureCondition = "prghTotalPressure";
        check(!validateEngineeringModelConfiguration(mesh, invalid).empty(),
              "reject prghTotalPressure unless a compatible p_rgh solver and field are selected");
        invalid = fieldSpecific;
        invalid.boundaryConditions[0].velocityCondition = "empty";
        invalid.boundaryConditions[0].pressureCondition = "empty";
        check(!validateEngineeringModelConfiguration(mesh, invalid).empty(),
              "reject empty field conditions in the imported 3D workflow");

        invalid = configuration;
        invalid.density = 0.0;
        check(!validateEngineeringModelConfiguration(mesh, invalid).empty(),
              "reject non-positive density");
        invalid = configuration;
        invalid.dynamicViscosity = std::numeric_limits<double>::quiet_NaN();
        check(!validateEngineeringModelConfiguration(mesh, invalid).empty(),
              "reject non-finite dynamic viscosity");
        invalid = configuration;
        invalid.materialName = "../unsafe";
        check(!validateEngineeringModelConfiguration(mesh, invalid).empty(),
              "reject unsafe material identifiers");
        invalid = configuration;
        invalid.cellZones.front().role = CellZoneRole::Unassigned;
        check(!validateEngineeringModelConfiguration(mesh, invalid).empty(),
              "reject a volume region without a fluid-domain assignment");
        invalid = configuration;
        invalid.cellZones.clear();
        check(!validateEngineeringModelConfiguration(mesh, invalid).empty(),
              "reject missing cell-zone assignments");
        invalid = configuration;
        invalid.boundaryConditions.pop_back();
        check(!validateEngineeringModelConfiguration(mesh, invalid).empty(),
              "reject a physical boundary patch without a condition");
        invalid = configuration;
        invalid.boundaryConditions.push_back(invalid.boundaryConditions.front());
        check(!validateEngineeringModelConfiguration(mesh, invalid).empty(),
              "reject duplicate boundary condition assignments");
        invalid = configuration;
        invalid.boundaryConditions.front().velocity = {{0.0, 0.0, 0.0}};
        check(!validateEngineeringModelConfiguration(mesh, invalid).empty(),
              "reject a zero-magnitude velocity inlet");
        invalid = configuration;
        invalid.turbulenceIntensity = 1.0;
        check(!validateEngineeringModelConfiguration(mesh, invalid).empty(),
              "reject turbulence intensity outside the open interval (0, 1)");
        invalid = configuration;
        invalid.pressureReferenceCell = 1;
        check(!validateEngineeringModelConfiguration(mesh, invalid).empty(),
              "reject a pressure reference cell outside the mesh range");

        auto changedMesh = mesh;
        changedMesh.points.front().x += 0.125;
        check(!validateEngineeringModelConfiguration(changedMesh, configuration).empty(),
              "reject reuse of model settings after the bound mesh geometry changes");

        auto overlapping = mesh;
        for (auto& element : overlapping.elements) {
            if (element.dimension == 3) {
                element.physical_tags = {21, 22};
                element.physical_names = {"fluid", "extra"};
            }
        }
        check(!validateEngineeringModelConfiguration(overlapping, configuration).empty(),
              "reject ambiguous multi-physical volume-cell membership");

        auto uncovered = mesh;
        uncovered.faces.front().patch_indices.clear();
        uncovered.faces.front().patch_index = -1;
        check(!validateEngineeringModelConfiguration(uncovered, configuration).empty(),
              "reject an external face without a named physical patch");

        auto surfaceMismatch = mesh;
        surfaceMismatch.boundary_patches.front().face_count += 1;
        check(!validateEngineeringModelConfiguration(surfaceMismatch, configuration).empty(),
              "reject physical surface elements that do not map one-to-one to external volume faces");

        auto wrongDimension = mesh;
        wrongDimension.topological_dimension = 2;
        check(!validateEngineeringModelConfiguration(wrongDimension, configuration).empty(),
              "reject a 2D mesh in the 3D engineering setup");

        auto wrongFormat = mesh;
        wrongFormat.format = cfdworkbench::mesh::MeshFormat::OpenFoamPolyMesh;
        check(!validateEngineeringModelConfiguration(wrongFormat, configuration).empty(),
              "reject OpenFOAM polyMesh when original physical volume-region mapping is unavailable");

        bool malformedRejected = false;
        try {
            (void)deserializeEngineeringModelConfiguration(serialized + "density=99\n");
        } catch (const EngineeringModelSetupError&) {
            malformedRejected = true;
        }
        check(malformedRejected, "reject duplicate keys in saved engineering-model data");

        bool negativePhysicalTagRejected = false;
        try {
            auto malformedTag = nativeSerialized;
            const auto tagKey = malformedTag.find("boundary_patch.0.physical_tag=0");
            if (tagKey != std::string::npos) malformedTag.replace(tagKey,
                std::string("boundary_patch.0.physical_tag=0").size(),
                "boundary_patch.0.physical_tag=-1");
            (void)deserializeEngineeringModelConfiguration(malformedTag);
        } catch (const EngineeringModelSetupError&) {
            negativePhysicalTagRejected = true;
        }
        check(negativePhysicalTagRejected,
              "continue rejecting negative boundary tags while accepting the native no-tag sentinel");

        const auto summary = summarizeEngineeringModelConfiguration(configuration);
        check(summary.find("nu=") != std::string::npos
              && summary.find("m2/s") != std::string::npos,
              "include derived kinematic viscosity in the engineering-model summary");
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "UNEXPECTED EXCEPTION: " << error.what() << '\n';
    }

    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
