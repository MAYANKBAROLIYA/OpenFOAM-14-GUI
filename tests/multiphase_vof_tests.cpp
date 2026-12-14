#include "backends/openfoam/vof_case_generator.h"
#include "core/project_store.h"
#include "mesh/mesh_io.h"
#include "physics/multiphase_model.h"
#include "physics/engineering_model_setup.h"
#include "backends/openfoam/solver_execution.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <utility>

namespace {
int checks = 0;
int failures = 0;
void check(bool condition, const std::string& message)
{
    ++checks;
    if (!condition) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
std::string read(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
void write(const std::filesystem::path& path, const std::string& value)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << value;
}
}

int main()
{
    namespace fs = std::filesystem;
    using namespace cfdworkbench;
    const fs::path source(CFDWORKBENCH_SOURCE_DIR);
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path temp = fs::temp_directory_path() / ("cfdw-vof-tests-" + std::to_string(stamp));
    try {
        auto model = physics::MultiphaseModelConfiguration{};
        model.model = physics::PhysicsModelKind::VOF;
        model.phases = {{"water", 1000.0, 1.0e-3}, {"air", 1.2, 1.8e-5}};
        model.surfaceTension = 0.07;
        model.initialFieldMode = physics::VofInitialFieldMode::Box;
        model.boxMinimum = {{0.0, 0.0, 0.0}};
        model.boxMaximum = {{0.5, 1.0, 1.0}};
        model.backgroundAlpha = 0.0;
        model.boxAlpha = 1.0;
        model.alphaCorrectors = 4;
        model.alphaSubCycles = 3;
        model.mulesIterations = 15;
        model.mulesTolerance = 2.5e-3;
        model.alphaApplyPrevCorr = true;
        model.mulesGlobalBounds = true;
        model.mulesExtremaCoeff = 0.2;
        model.mulesBoundaryExtremaCoeff = 0.1;
        model.mulesSmoothingCoeff = 0.05;
        model.maxAlphaCo = 0.35;
        model.vofInitialPressure = 7500.0;
        model.interfaceCompressionCoefficient = 1.4;
        model.vofAlphaSolver = "PBiCGStab";
        model.vofAlphaTolerance = 2.0e-7;
        model.vofAlphaRelTol = 0.03;
        check(physics::validateMultiphaseModelConfiguration(model).empty(),
              "accept valid two-phase VOF model configuration");
        const auto serialized = physics::serializeMultiphaseModelConfiguration(model);
        const auto restored = physics::deserializeMultiphaseModelConfiguration(serialized);
        check(restored.model == physics::PhysicsModelKind::VOF && restored.phases.size() == 2
              && restored.phases[0].name == "water" && std::abs(restored.phases[1].density - 1.2) < 1e-12
              && restored.alphaCorrectors == 4 && restored.alphaSubCycles == 3
              && restored.mulesIterations == 15 && std::abs(restored.mulesTolerance - 2.5e-3) < 1e-12
              && restored.alphaApplyPrevCorr && restored.mulesGlobalBounds
              && std::abs(restored.mulesExtremaCoeff - 0.2) < 1e-12
              && std::abs(restored.mulesBoundaryExtremaCoeff - 0.1) < 1e-12
              && std::abs(restored.mulesSmoothingCoeff - 0.05) < 1e-12
              && std::abs(restored.maxAlphaCo - 0.35) < 1e-12
              && std::abs(restored.vofInitialPressure - 7500.0) < 1e-12
              && std::abs(restored.interfaceCompressionCoefficient - 1.4) < 1e-12
              && restored.vofAlphaSolver == "PBiCGStab"
              && std::abs(restored.vofAlphaTolerance - 2.0e-7) < 1e-15
              && std::abs(restored.vofAlphaRelTol - 0.03) < 1e-12,
              "round-trip VOF phase properties, p_rgh, interface compression and alpha linear-solver controls");
        auto planePersistence = model;
        planePersistence.initialFieldMode = physics::VofInitialFieldMode::Plane;
        planePersistence.initialAlpha = 0.97;
        planePersistence.backgroundAlpha = 0.03;
        planePersistence.planePoint = {{1.2, -0.4, 2.5}};
        planePersistence.planeNormal = {{0.0, 2.0, 2.0}};
        planePersistence.waterOnNegativePlaneSide = false;
        planePersistence.alphaBoundaryConditions = {{"mixedFeed", physics::VofAlphaBoundaryType::PlaneProfile,
            0.97, 0.0, physics::VofAlphaPatchRole::MixedInlet, 0.1, 0.9}};
        const auto planeRestored = physics::deserializeMultiphaseModelConfiguration(
            physics::serializeMultiphaseModelConfiguration(planePersistence));
        check(planeRestored.initialFieldMode == physics::VofInitialFieldMode::Plane
              && planeRestored.planePoint == planePersistence.planePoint
              && planeRestored.planeNormal == planePersistence.planeNormal
              && !planeRestored.waterOnNegativePlaneSide
              && planeRestored.alphaBoundaryConditions.size() == 1
              && planeRestored.alphaBoundaryConditions[0].role == physics::VofAlphaPatchRole::MixedInlet
              && planeRestored.alphaBoundaryConditions[0].type == physics::VofAlphaBoundaryType::PlaneProfile
              && std::abs(planeRestored.alphaBoundaryConditions[0].lowerBound - 0.1) < 1e-12,
              "persist arbitrary-plane geometry, water-side convention and role-based alpha patch settings");
        auto legacySerialized = serialized;
        const auto currentPressureKey = legacySerialized.find("vof.initialPressurePa=7500");
        if (currentPressureKey != std::string::npos) {
            legacySerialized.replace(currentPressureKey, std::string("vof.initialPressurePa=7500").size(),
                                    "vof.initialKinematicPressure=7.5");
        }
        const auto legacyRestored = physics::deserializeMultiphaseModelConfiguration(legacySerialized);
        check(std::abs(legacyRestored.vofInitialPressure - 9.0) < 1e-12,
              "migrate legacy VOF kinematic pressure to Foundation 14 Pa using the initial background mixture density");
        auto invalid = model;
        invalid.phases[0].density = -1.0;
        check(!physics::validateMultiphaseModelConfiguration(invalid).empty(),
              "reject non-positive phase density");
        invalid = model;
        invalid.phases.push_back({"oil", 850.0, 0.02});
        check(!physics::validateMultiphaseModelConfiguration(invalid).empty(),
              "reject more than two phases for incompressibleVoF");
        invalid = model;
        invalid.initialAlpha = 1.1;
        check(!physics::validateMultiphaseModelConfiguration(invalid).empty(),
              "reject volume fraction outside [0,1]");

        auto eulerian = physics::MultiphaseModelConfiguration{};
        eulerian.model = physics::PhysicsModelKind::Eulerian;
        eulerian.phases = {{"water", 1000.0, 1.0e-3}, {"air", 1.2, 1.8e-5}, {"solid", 2600.0, 1.0e-6}};
        eulerian.phases[0].initialVolumeFraction = 0.2;
        eulerian.phases[1].initialVolumeFraction = 0.3;
        eulerian.phases[2].initialVolumeFraction = 0.5;
        eulerian.phases[2].alphaMax = 0.62;
        const auto eulerianSerialized = physics::serializeMultiphaseModelConfiguration(eulerian);
        const auto eulerianRestored = physics::deserializeMultiphaseModelConfiguration(eulerianSerialized);
        check(eulerianRestored.model == physics::PhysicsModelKind::Eulerian
              && eulerianRestored.phases.size() == 3
              && eulerianRestored.phases[2].name == "solid"
              && std::abs(eulerianRestored.phases[2].alphaMax - 0.62) < 1e-12
              && std::abs(eulerianRestored.phases[1].initialVolumeFraction - 0.3) < 1e-12,
              "persist Eulerian as a distinct selectable model without routing it through VOF");

        // Existing version-1 project metadata without the new optional keys remains readable.
        const auto projectDir = temp / "legacy-project";
        core::ProjectStore store;
        auto project = store.create(projectDir, "LegacyProject");
        project.metadata.physics_model = "vof";
        project.metadata.multiphase_model_setup = serialized;
        store.save(project);
        const auto reopenedMultiphase = store.open(core::ProjectStore::configurationPath(projectDir));
        check(reopenedMultiphase.project.metadata.physics_model == "vof"
              && physics::deserializeMultiphaseModelConfiguration(
                     reopenedMultiphase.project.metadata.multiphase_model_setup).model == physics::PhysicsModelKind::VOF,
              "persist and reopen explicit VOF project model configuration");
        const auto configPath = core::ProjectStore::configurationPath(projectDir);
        auto legacyText = read(configPath);
        const auto modelPos = legacyText.find("physics_model=");
        if (modelPos != std::string::npos) legacyText.erase(modelPos, legacyText.find('\n', modelPos) - modelPos + 1);
        const auto setupPos = legacyText.find("multiphase_model_setup=");
        if (setupPos != std::string::npos) legacyText.erase(setupPos, legacyText.find('\n', setupPos) - setupPos + 1);
        write(configPath, legacyText);
        const auto legacyOpened = store.open(configPath);
        check(legacyOpened.project.metadata.physics_model.empty()
              && legacyOpened.project.metadata.multiphase_model_setup.empty(),
              "open a pre-multiphase v1 project without migration or missing-key errors");

        // Switching between VOF and Eulerian must preserve each model's
        // independent configuration across project close/reopen cycles.
        const auto cacheDirectory = temp / "independent-model-caches";
        auto cachedProject = store.create(cacheDirectory, "IndependentModelCaches");
        auto cachedEulerian = eulerian;
        cachedEulerian.referencePressure = 99800.0;
        cachedProject.metadata.physics_model = "vof";
        cachedProject.metadata.vof_model_setup = serialized;
        cachedProject.metadata.eulerian_model_setup = physics::serializeMultiphaseModelConfiguration(cachedEulerian);
        // The legacy field remains only a compatibility mirror of the selected model.
        cachedProject.metadata.multiphase_model_setup = serialized;
        store.save(cachedProject);
        const auto cachedReopened = store.open(core::ProjectStore::configurationPath(cacheDirectory));
        const auto reopenedVof = physics::deserializeMultiphaseModelConfiguration(
            cachedReopened.project.metadata.vof_model_setup);
        const auto reopenedEulerian = physics::deserializeMultiphaseModelConfiguration(
            cachedReopened.project.metadata.eulerian_model_setup);
        check(reopenedVof.model == physics::PhysicsModelKind::VOF
              && std::abs(reopenedVof.surfaceTension - model.surfaceTension) < 1e-12
              && reopenedEulerian.model == physics::PhysicsModelKind::Eulerian
              && reopenedEulerian.phases.size() == 3
              && std::abs(reopenedEulerian.referencePressure - 99800.0) < 1e-12,
              "persist VOF and Eulerian settings independently when one model is selected");

        const auto meshRead = mesh::readGmsh(source / "tests/fixtures/gmsh22_tetra_fourpatch.msh");
        const auto& meshData = meshRead.mesh;
        auto engineering = physics::makeDefaultEngineeringModelConfiguration(meshData);
        // Exercise the role-derived outlet BC path: p_rgh should use fixedValue
        // while alpha.<phase> uses inletOutlet on a pressure outlet patch.
        if (!engineering.boundaryConditions.empty()) {
            auto& pressureOutlet = engineering.boundaryConditions.front();
            pressureOutlet.type = physics::BoundaryConditionType::PressureOutlet;
            pressureOutlet.pressureCondition.clear();
            pressureOutlet.velocityCondition.clear();
        }
        if (engineering.boundaryConditions.size() > 1) {
            auto& velocityInlet = engineering.boundaryConditions.back();
            velocityInlet.type = physics::BoundaryConditionType::VelocityInlet;
            velocityInlet.velocity = {{1.0, 0.0, 0.0}};
            velocityInlet.pressureCondition.clear();
            velocityInlet.velocityCondition.clear();
        }
        if (engineering.boundaryConditions.size() > 2) {
            auto& symmetryPatch = engineering.boundaryConditions[1];
            symmetryPatch.type = physics::BoundaryConditionType::Symmetry;
            symmetryPatch.meshPatchType = "symmetryPlane";
            symmetryPatch.velocityCondition = "symmetry"; // legacy saved-project form is normalized on output
            symmetryPatch.pressureCondition = "symmetry";
        }
        openfoam::VofCaseConfiguration cfg;
        cfg.baseCase.caseName = "VofTetra";
        cfg.baseCase.targetDirectory = temp / "vof-case";
        cfg.baseCase.sourceMeshPath = meshData.source_path;
        cfg.baseCase.engineeringModel = engineering;
        cfg.baseCase.timeMode = openfoam::CaseTimeMode::Transient;
        cfg.baseCase.endTime = 0.1;
        cfg.baseCase.deltaT = 0.001;
        cfg.baseCase.writeControl = "runTime";
        cfg.baseCase.writeIntervalValue = 0.01;
        cfg.baseCase.adjustTimeStep = true;
        cfg.baseCase.maxCo = 0.8;
        cfg.baseCase.pressureVelocityCoupling = openfoam::PressureVelocityCoupling::PIMPLE;
        cfg.multiphase = model;
        check(openfoam::VofCaseGenerator::validateConfiguration(meshData, cfg).empty(),
              "accept valid transient laminar 3D Foundation 14 VOF generation settings");
        const auto generated = openfoam::VofCaseGenerator{}.generate(meshData, cfg);
        check(openfoam::VofCaseGenerator::validateGeneratedCase(generated.caseDirectory).empty(),
              "structurally validate generated native Foundation 14 VOF case");

        // Plane initialisation is mesh-independent and uses Foundation 14's
        // cut-cell-aware surfaces field initializer. Mixed inlet values are
        // generated from the actual boundary face polygons, not patch names.
        auto planeCfg = cfg;
        planeCfg.baseCase.caseName = "VofFreeSurface";
        planeCfg.baseCase.targetDirectory = temp / "vof-free-surface";
        planeCfg.multiphase.initialFieldMode = physics::VofInitialFieldMode::HorizontalLevel;
        planeCfg.multiphase.freeSurfaceLevel = 0.5;
        planeCfg.multiphase.initialAlpha = 1.0;
        planeCfg.multiphase.backgroundAlpha = 0.0;
        planeCfg.multiphase.alphaBoundaryConditions = {
            {"inlet", physics::VofAlphaBoundaryType::Automatic, 0.6, 0.0, physics::VofAlphaPatchRole::WaterInlet},
            {"outlet", physics::VofAlphaBoundaryType::Automatic, 0.4, 0.0, physics::VofAlphaPatchRole::Outlet, 0.1, 0.95},
            {"walls_top", physics::VofAlphaBoundaryType::Automatic, 0.6, 0.2, physics::VofAlphaPatchRole::MixedInlet},
            {"walls_bottom", physics::VofAlphaBoundaryType::Automatic, 0.6, 0.0, physics::VofAlphaPatchRole::AirInlet}
        };
        check(openfoam::VofCaseGenerator::validateConfiguration(meshData, planeCfg).empty(),
              "accept horizontal free-surface initialisation and semantic alpha patch roles");
        const auto planeGenerated = openfoam::VofCaseGenerator{}.generate(meshData, planeCfg);
        const auto planeAlpha = read(planeGenerated.caseDirectory / "0/alpha.water");
        check(planeAlpha.find("type            surfaces;") != std::string::npos
              && planeAlpha.find("defaultValue    0;") != std::string::npos
              && planeAlpha.find("point           (0 0 0.5);") != std::string::npos
              && planeAlpha.find("normal          (0 0 1);") != std::string::npos
              && planeAlpha.find("value           1;") != std::string::npos,
              "write geometric horizontal free-surface plane with water below and air above");
        check(planeAlpha.find("inlet\n    {\n        type            fixedValue;\n        value           uniform 1;") != std::string::npos
              && planeAlpha.find("outlet\n    {\n        type            variableHeightFlowRate;") != std::string::npos
              && planeAlpha.find("lowerBound      0.1;") != std::string::npos
              && planeAlpha.find("upperBound      0.95;") != std::string::npos
              && planeAlpha.find("walls_bottom\n    {\n        type            fixedValue;\n        value           uniform 0;") != std::string::npos,
              "map water inlet, outlet and air inlet semantic roles to their alpha field conditions");
        check(planeAlpha.find("walls_top\n    {\n        type            fixedValue;") != std::string::npos
              && planeAlpha.find("value           nonuniform List<scalar>") != std::string::npos
              && planeAlpha.find("            0.75\n") != std::string::npos,
              "write a mesh-face-derived nonuniform alpha profile with fractional face coverage for an inlet crossing the free surface");
        check(read(planeGenerated.caseDirectory / "system/cfdw-vof.properties").find("initial_mode=horizontalLevel") != std::string::npos,
              "record the selected free-surface initialisation mode in generated case metadata");

        auto arbitraryPlaneCfg = planeCfg;
        arbitraryPlaneCfg.baseCase.caseName = "VofArbitraryPlane";
        arbitraryPlaneCfg.baseCase.targetDirectory = temp / "vof-arbitrary-plane";
        arbitraryPlaneCfg.multiphase.initialFieldMode = physics::VofInitialFieldMode::Plane;
        arbitraryPlaneCfg.multiphase.planePoint = {{0.3, -0.2, 0.45}};
        arbitraryPlaneCfg.multiphase.planeNormal = {{0.0, 0.0, 2.0}};
        arbitraryPlaneCfg.multiphase.waterOnNegativePlaneSide = false;
        arbitraryPlaneCfg.multiphase.alphaBoundaryConditions.clear();
        const auto arbitraryPlaneGenerated = openfoam::VofCaseGenerator{}.generate(meshData, arbitraryPlaneCfg);
        const auto arbitraryPlaneAlpha = read(arbitraryPlaneGenerated.caseDirectory / "0/alpha.water");
        check(arbitraryPlaneAlpha.find("point           (0.3 -0.2 0.45);") != std::string::npos
              && arbitraryPlaneAlpha.find("normal          (-0 -0 -1);") != std::string::npos
              && read(arbitraryPlaneGenerated.caseDirectory / "system/cfdw-vof.properties").find("initial_mode=plane") != std::string::npos,
              "normalise arbitrary plane vectors and invert the plane normal when water is selected on the positive side");

        // Native ShipMesher/snappyHexMesh VOF must not inherit the Gmsh
        // physical-volume-group requirement. This integration test exercises
        // the mesh-origin marker through solver preflight, not just the
        // lower-level validator, using a native polyMesh fixture with no
        // cellZones file.
        const auto nativeMesh = mesh::readOpenFoamPolyMesh(
            source / "tests/fixtures/openfoam_cube/constant/polyMesh").mesh;
        auto nativeVof = cfg;
        nativeVof.baseCase.caseName = "VofNativePolyMesh";
        nativeVof.baseCase.targetDirectory = temp / "vof-native-polyMesh";
        nativeVof.baseCase.sourceMeshPath.clear();
        nativeVof.baseCase.engineeringModel = physics::makeDefaultEngineeringModelConfiguration(nativeMesh);
        check(openfoam::VofCaseGenerator::validateConfiguration(nativeMesh, nativeVof).empty(),
              "accept native ShipMesher-style polyMesh as a single-domain VOF mesh without Gmsh physical groups");
        const auto nativeVofGenerated = openfoam::VofCaseGenerator{}.generate(nativeMesh, nativeVof);
        const auto nativeVofInspection = openfoam::inspectSolverCase(nativeVofGenerated.caseDirectory);
        check(!fs::exists(nativeVofGenerated.caseDirectory / "constant/polyMesh/cellZones")
              && read(nativeVofGenerated.caseDirectory / ".cfdworkbench-vof-generated").find(
                     "meshSource=OpenFOAMPolyMesh\n") != std::string::npos
              && nativeVofInspection.workbench_vof_case,
              "allow native ShipMesher VOF solver preflight without a synthetic Gmsh cellZones file");

        // Updating the VOF Physics Model dialog after case generation must
        // update only its owned entries, not regenerate or flatten native edits.
        auto nativeSchemesBeforeUpdate = read(generated.caseDirectory / "system/fvSchemes");
        const std::string customGradient = "gradSchemes\n{\n    default         cellLimited Gauss linear 0.5;\n}\n";
        const auto gradBlockStart = nativeSchemesBeforeUpdate.find("gradSchemes");
        if (gradBlockStart != std::string::npos) {
            const auto gradOpen = nativeSchemesBeforeUpdate.find('{', gradBlockStart);
            const auto gradClose = nativeSchemesBeforeUpdate.find('}', gradOpen);
            nativeSchemesBeforeUpdate.replace(gradBlockStart, gradClose - gradBlockStart + 1,
                "gradSchemes\n{\n    default         cellLimited Gauss linear 0.5;\n}");
        }
        write(generated.caseDirectory / "system/fvSchemes", nativeSchemesBeforeUpdate);
        auto nativeSolutionBeforeUpdate = read(generated.caseDirectory / "system/fvSolution");
        nativeSolutionBeforeUpdate += "\ncustomUserSolverBlock\n{\n    solver smoothSolver;\n    tolerance 1e-9;\n}\n";
        write(generated.caseDirectory / "system/fvSolution", nativeSolutionBeforeUpdate);

        const auto vofUpdateCase = temp / "vof-case-incremental-update";
        fs::copy(generated.caseDirectory, vofUpdateCase, fs::copy_options::recursive);
        auto updatedVof = model;
        updatedVof.phases[0].name = "waterUpdated";
        updatedVof.phases[0].density = 998.2;
        updatedVof.phases[0].dynamicViscosity = 1.1e-3;
        updatedVof.surfaceTension = 0.071;
        updatedVof.gravity = {{0.0, 0.0, -9.7}};
        updatedVof.initialAlpha = 0.9;
        updatedVof.vofInitialPressure = 12345.0;
        updatedVof.alphaCorrectors = 6;
        updatedVof.maxAlphaCo = 0.2;
        updatedVof.interfaceCompressionCoefficient = 0.8;
        updatedVof.alphaBoundaryConditions = {{engineering.boundaryConditions.front().name,
            physics::VofAlphaBoundaryType::FixedValue, 0.23, 0.23}};
        const auto vofUpdate = openfoam::VofCaseGenerator::updateExistingCase(vofUpdateCase, updatedVof);
        const auto updatedAlpha = read(vofUpdateCase / "0/alpha.waterUpdated");
        const auto updatedPressure = read(vofUpdateCase / "0/p_rgh");
        const auto updatedSchemes = read(vofUpdateCase / "system/fvSchemes");
        const auto updatedSolution = read(vofUpdateCase / "system/fvSolution");
        const auto updatedControl = read(vofUpdateCase / "system/controlDict");
        check(!std::filesystem::exists(vofUpdateCase / "0/alpha.water")
              && updatedAlpha.find("fixedValue") != std::string::npos
              && updatedAlpha.find("uniform 0.23") != std::string::npos,
              "VOF model update renames and rewrites the alpha field and its patch values");
        check(updatedPressure.find("internalField   uniform 12345;") != std::string::npos,
              "VOF model update changes the p_rgh initial pressure in Pa");
        check(updatedSchemes.find("cellLimited Gauss linear 0.5") != std::string::npos
              && updatedSchemes.find("Gauss interfaceCompression vanLeer 0.8") != std::string::npos,
              "VOF model update changes only the alpha interface-compression scheme and preserves other fvSchemes entries");
        check(updatedSolution.find("customUserSolverBlock") != std::string::npos
              && updatedSolution.find("nCorrectors     6;") != std::string::npos,
              "VOF model update updates the alpha solver block while preserving custom fvSolution entries");
        const bool vofUpdateScalarsOk = updatedControl.find("maxAlphaCo") != std::string::npos
              && read(vofUpdateCase / "constant/phaseProperties").find("sigma") != std::string::npos
              && read(vofUpdateCase / "constant/g").find("-9.7") != std::string::npos
              && std::filesystem::is_directory(vofUpdate.backupDirectory);
        if (!vofUpdateScalarsOk) {
            std::cerr << "VOF updater debug control=" << updatedControl.substr(updatedControl.find("maxAlphaCo") == std::string::npos ? 0 : updatedControl.find("maxAlphaCo"), 80)
                      << " phaseProperties=" << read(vofUpdateCase / "constant/phaseProperties")
                      << " gravity=" << read(vofUpdateCase / "constant/g")
                      << " backup=" << std::filesystem::is_directory(vofUpdate.backupDirectory) << '\n';
        }
        check(vofUpdateScalarsOk,
              "VOF model update synchronizes maxAlphaCo, phase properties, gravity and stores a backup");

        const auto planeUpdateCase = temp / "vof-plane-incremental-update";
        fs::copy(generated.caseDirectory, planeUpdateCase, fs::copy_options::recursive);
        auto planeUpdate = model;
        planeUpdate.initialFieldMode = physics::VofInitialFieldMode::Plane;
        planeUpdate.planePoint = {{0.0, 0.0, 0.5}};
        planeUpdate.planeNormal = {{0.0, 0.0, 2.0}};
        planeUpdate.initialAlpha = 0.99;
        planeUpdate.backgroundAlpha = 0.01;
        planeUpdate.alphaBoundaryConditions = {{"walls_top", physics::VofAlphaBoundaryType::Automatic,
            1.0, 0.0, physics::VofAlphaPatchRole::MixedInlet}};
        const auto planeUpdateResult = openfoam::VofCaseGenerator::updateExistingCase(planeUpdateCase, planeUpdate);
        const auto planeUpdatedAlpha = read(planeUpdateCase / "0/alpha.water");
        check(!planeUpdateResult.filesWritten.empty()
              && planeUpdatedAlpha.find("type            surfaces;") != std::string::npos
              && planeUpdatedAlpha.find("normal          (0 0 1);") != std::string::npos
              && planeUpdatedAlpha.find("value           nonuniform List<scalar>") != std::string::npos,
              "incrementally update an existing case from its native polyMesh for plane initialisation and mixed inlet values");

        const auto stalePatchCase = temp / "vof-stale-alpha-patch-update";
        fs::copy(generated.caseDirectory, stalePatchCase, fs::copy_options::recursive);
        const auto alphaBeforeStaleUpdate = read(stalePatchCase / "0/alpha.water");
        auto stalePatchConfiguration = planeUpdate;
        stalePatchConfiguration.alphaBoundaryConditions = {{"patch_that_no_longer_exists",
            physics::VofAlphaBoundaryType::Automatic, 1.0, 0.0}};
        bool stalePatchRejected = false;
        std::string stalePatchError;
        try {
            (void)openfoam::VofCaseGenerator::updateExistingCase(stalePatchCase, stalePatchConfiguration);
        } catch (const openfoam::VofCaseGenerationError& error) {
            stalePatchRejected = true;
            stalePatchError = error.what();
        }
        check(stalePatchRejected
              && stalePatchError.find("patch_that_no_longer_exists") != std::string::npos
              && read(stalePatchCase / "0/alpha.water") == alphaBeforeStaleUpdate,
              "reject a stale alpha patch during in-place update without modifying the existing case");

        const std::vector<std::pair<openfoam::TurbulenceModel, std::string>> vofTurbulenceModels = {
            {openfoam::TurbulenceModel::Laminar, "laminar"},
            {openfoam::TurbulenceModel::KEpsilon, "kEpsilon"},
            {openfoam::TurbulenceModel::RNGkEpsilon, "RNGkEpsilon"},
            {openfoam::TurbulenceModel::RealizableKE, "realizableKE"},
            {openfoam::TurbulenceModel::KOmega, "kOmega"},
            {openfoam::TurbulenceModel::KOmega2006, "kOmega2006"},
            {openfoam::TurbulenceModel::KOmegaSST, "kOmegaSST"},
            {openfoam::TurbulenceModel::KOmegaSSTSAS, "kOmegaSSTSAS"},
            {openfoam::TurbulenceModel::SpalartAllmaras, "SpalartAllmaras"},
            {openfoam::TurbulenceModel::LESSmagorinsky, "Smagorinsky"},
            {openfoam::TurbulenceModel::LESWALE, "WALE"},
            {openfoam::TurbulenceModel::LESkEqn, "kEqn"},
            {openfoam::TurbulenceModel::LESdynamicKEqn, "dynamicKEqn"}
        };
        for (const auto& selection : vofTurbulenceModels) {
            auto turbulenceConfig = cfg;
            turbulenceConfig.baseCase.targetDirectory = temp / ("vof-turbulence-" + selection.second);
            turbulenceConfig.baseCase.engineeringModel.turbulenceModel = selection.first;
            const auto issues = openfoam::VofCaseGenerator::validateConfiguration(meshData, turbulenceConfig);
            check(issues.empty(), "VOF accepts supported mixture turbulence selection " + selection.second);
            if (!issues.empty()) continue;
            const auto turbulenceGenerated = openfoam::VofCaseGenerator{}.generate(meshData, turbulenceConfig);
            const auto momentumTransport = read(turbulenceGenerated.caseDirectory / "constant/momentumTransport");
            const auto generatedSchemes = read(turbulenceGenerated.caseDirectory / "system/fvSchemes");
            const auto generatedSolution = read(turbulenceGenerated.caseDirectory / "system/fvSolution");
            check(momentumTransport.find(selection.second) != std::string::npos
                  && generatedSchemes.find("wallDist") != std::string::npos
                  && generatedSchemes.find("method          meshWave;") != std::string::npos
                  && generatedSolution.find(")Final\"") != std::string::npos
                  && openfoam::VofCaseGenerator::validateGeneratedCase(turbulenceGenerated.caseDirectory).empty(),
                  "generate complete Foundation 14 VOF turbulence dictionaries (wallDist and final fields) for " + selection.second);
        }
        const auto control = read(generated.caseDirectory / "system/controlDict");
        const auto solution = read(generated.caseDirectory / "system/fvSolution");
        const auto schemes = read(generated.caseDirectory / "system/fvSchemes");
        const auto alpha = read(generated.caseDirectory / "0/alpha.water");
        const auto props = read(generated.caseDirectory / "constant/phaseProperties");
        const auto prgh = read(generated.caseDirectory / "0/p_rgh");
        const auto diagnostics = read(generated.caseDirectory / "system/cfdworkbenchVofDiagnostics");
        check(control.find("solver          incompressibleVoF;") != std::string::npos
              && control.find("maxAlphaCo") != std::string::npos
              && control.find("adjustTimeStep  yes;") != std::string::npos
              && control.find("maxCo") != std::string::npos,
              "select foamRun incompressibleVoF and write adaptive time-step controls");
        check(prgh.find(engineering.boundaryConditions.front().name + "\n    {\n        type            fixedValue;") != std::string::npos
              && prgh.find("dimensions      [1 -1 -2 0 0 0 0];") != std::string::npos
              && prgh.find("internalField   uniform 7500;") != std::string::npos,
              "write p_rgh in Foundation 14 pressure dimensions (Pa) and derive patch conditions from engineering roles");
        check(read(generated.caseDirectory / "system/controlDict").find(
                  "#include \"cfdworkbenchVofDiagnostics\"") != std::string::npos
              && diagnostics.find("fieldMinMax") == std::string::npos
              && diagnostics.find("volFieldValue") != std::string::npos
              && diagnostics.find("volIntegrate") != std::string::npos,
              "install native Foundation 14 phase-volume diagnostic function object (unsupported fieldMinMax omitted)");
        check(alpha.find(engineering.boundaryConditions.front().name + "\n    {\n        type            inletOutlet;") != std::string::npos,
              "derive inletOutlet alpha boundary on the same pressure outlet patch");
        check(schemes.find("d2dt2Schemes\n{\n    default         Euler;") != std::string::npos,
              "writes Foundation 14 d2dt2Schemes/default Euler in VOF cases");
        check(schemes.find("laplacianSchemes\n{\n    default         Gauss linear uncorrected;") != std::string::npos
              && schemes.find("snGradSchemes\n{\n    default         uncorrected;") != std::string::npos
              && schemes.find("interfaceCompression vanLeer 1.4;") != std::string::npos,
              "write the user-configured interface compression coefficient and Foundation 14 scheme defaults");
        check(solution.find("nCorrectors     4;") != std::string::npos
              && solution.find("nSubCycles      3;") != std::string::npos
              && solution.find("nIter           15;") != std::string::npos
              && solution.find("tol             0.0025;") != std::string::npos
              && solution.find("alphaApplyPrevCorr yes;") != std::string::npos
              && solution.find("globalBounds    yes;") != std::string::npos
              && solution.find("extremaCoeff    0.2;") != std::string::npos
              && solution.find("boundaryExtremaCoeff 0.1;") != std::string::npos
              && solution.find("smoothingCoeff  0.05;") != std::string::npos
              && solution.find("MULESCorr       yes;") != std::string::npos
              && solution.find("solver          PBiCGStab;") != std::string::npos
              && solution.find("tolerance       2e-07;") != std::string::npos
              && solution.find("PIMPLE") != std::string::npos
              && control.find("maxAlphaCo      0.35;") != std::string::npos,
              "write Foundation 14 incompressibleVoF alpha/MULES, limiter and PIMPLE controls");
        check(alpha.find("type            zonal;") != std::string::npos
              && alpha.find("type            box;") != std::string::npos,
              "write zonal box initialization for phase volume fraction");
        check(props.find("phases          (water air);") != std::string::npos
              && fs::is_regular_file(generated.caseDirectory / "constant/physicalProperties.water")
              && fs::is_regular_file(generated.caseDirectory / "constant/physicalProperties.air"),
              "write native two-phase properties and per-phase physicalProperties dictionaries");
        if (engineering.boundaryConditions.size() > 2) {
            const auto symmetryName = engineering.boundaryConditions[1].name + "\n    {\n        type            symmetryPlane;";
            check(read(generated.caseDirectory / "0/U").find(symmetryName) != std::string::npos
                  && read(generated.caseDirectory / "0/p_rgh").find(symmetryName) != std::string::npos
                  && read(generated.caseDirectory / "0/alpha.water").find(symmetryName) != std::string::npos,
                  "write symmetryPlane consistently for VOF U, p_rgh and alpha fields");
        }
        check(!fs::exists(generated.caseDirectory / "0/p")
              && fs::is_regular_file(generated.caseDirectory / "0/p_rgh"),
              "use p_rgh field for VOF and remove incompatible single-phase p field");
        const auto reportedRemovedField = std::any_of(generated.filesWritten.begin(), generated.filesWritten.end(),
            [](const fs::path& entry) { return entry.generic_string() == "0/p"; });
        check(!reportedRemovedField,
              "VOF generated-file report excludes the removed single-phase pressure field");
        check(fs::is_regular_file(generated.caseDirectory / "system/cfdw-engineering-model.cfg"),
              "persist engineering model contract for converted-mesh preflight");

        // Safe regeneration must retain the previous user-edited case as a backup.
        write(generated.caseDirectory / "system/userNotes.txt", "preserve this note\n");
        write(generated.caseDirectory / "0/p", "stale single-phase pressure field\n");
        write(generated.caseDirectory / "constant/physicalProperties", "stale single-phase properties\n");
        cfg.multiphase.surfaceTension = 0.072;
        const auto regenerated = openfoam::VofCaseGenerator{}.generate(meshData, cfg);
        check(!regenerated.retainedBackup.empty() && fs::is_directory(regenerated.retainedBackup),
              "retain a complete backup before regenerating a recognised VOF case");
        check(read(regenerated.retainedBackup / "system/userNotes.txt") == "preserve this note\n",
              "preserve user-edited and user-added native files in the backup");
        check(read(regenerated.retainedBackup / "0/p") == "stale single-phase pressure field\n"
              && read(regenerated.retainedBackup / "constant/physicalProperties") == "stale single-phase properties\n"
              && !fs::exists(regenerated.caseDirectory / "0/p")
              && !fs::exists(regenerated.caseDirectory / "constant/physicalProperties"),
              "keep previous files in the backup but prevent incompatible single-phase fields being restored into VOF");
        check(!openfoam::VofCaseGenerator::validateGeneratedCase(regenerated.caseDirectory).size(),
              "structurally validate the committed regenerated VOF case");

        // An unrecognised non-empty target must never be overwritten.
        const auto protectedTarget = temp / "user-case";
        write(protectedTarget / "system/controlDict", "user-owned\n");
        auto protectedConfig = cfg;
        protectedConfig.baseCase.targetDirectory = protectedTarget;
        bool rejected = false;
        try { (void)openfoam::VofCaseGenerator{}.generate(meshData, protectedConfig); }
        catch (const std::exception&) { rejected = true; }
        check(rejected && read(protectedTarget / "system/controlDict") == "user-owned\n",
              "refuse to overwrite an unrecognised non-empty case directory");

        // Single-phase generator remains the same path and solver dictionary.
        openfoam::ThreeDCaseConfiguration single;
        single.caseName = "SinglePhaseRegression";
        single.targetDirectory = temp / "single-phase";
        single.sourceMeshPath = meshData.source_path;
        single.engineeringModel = engineering;
        const auto singleGenerated = openfoam::ThreeDCaseGenerator{}.generate(meshData, single);
        check(read(singleGenerated.caseDirectory / "system/controlDict").find(
                  "solver          incompressibleFluid;") != std::string::npos
              && fs::is_regular_file(singleGenerated.caseDirectory / "0/p"),
              "keep existing single-phase generator output and solver selection unchanged");
    } catch (const std::exception& error) {
        check(false, std::string("unexpected exception: ") + error.what());
    }
    std::error_code ignored;
    fs::remove_all(temp, ignored);
    std::cout << "VOF tests: " << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
