#include "backends/openfoam/eulerian_case_generator.h"
#include "backends/openfoam/solver_execution.h"
#include "mesh/mesh_io.h"
#include "physics/engineering_model_setup.h"
#include "physics/multiphase_model.h"

#include <algorithm>
#include <chrono>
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
    const auto temp = fs::temp_directory_path() / ("cfdw-eulerian-tests-" + std::to_string(stamp));
    try {
        const auto meshRead = mesh::readGmsh(source / "tests/fixtures/gmsh22_tetra_fourpatch.msh");
        const auto& meshData = meshRead.mesh;
        auto engineering = physics::makeDefaultEngineeringModelConfiguration(meshData);
        if (!engineering.boundaryConditions.empty()) {
            auto& outlet = engineering.boundaryConditions.front();
            outlet.type = physics::BoundaryConditionType::PressureOutlet;
            outlet.pressureCondition.clear();
            outlet.velocityCondition.clear();
        }
        if (engineering.boundaryConditions.size() > 1) {
            auto& inlet = engineering.boundaryConditions.back();
            inlet.type = physics::BoundaryConditionType::VelocityInlet;
            inlet.velocity = {{0.1, 0.0, 0.0}};
            inlet.pressureCondition.clear();
            inlet.velocityCondition.clear();
        }
        if (engineering.boundaryConditions.size() > 2) {
            auto& symmetryPatch = engineering.boundaryConditions[1];
            symmetryPatch.type = physics::BoundaryConditionType::Symmetry;
            symmetryPatch.meshPatchType = "symmetryPlane";
            symmetryPatch.velocityCondition = "symmetry";
            symmetryPatch.pressureCondition = "symmetry";
        }

        physics::MultiphaseModelConfiguration model;
        model.model = physics::PhysicsModelKind::Eulerian;
        model.phases = {{"water", 1000.0, 1.0e-3}, {"air", 1.2, 1.8e-5}};
        model.phases[0].initialVolumeFraction = 0.2;
        model.phases[1].initialVolumeFraction = 0.8;
        model.phases[0].diameter = 1.0e-4;
        model.phases[1].diameter = 3.0e-3;
        model.phases[0].molecularWeight = 18.0;
        model.phases[0].specificHeat = 4195.0;
        model.phases[0].prandtl = 2.289;
        model.phases[1].molecularWeight = 28.9;
        model.phases[1].specificHeat = 1007.0;
        model.phases[1].prandtl = 0.7;
        model.phases[1].equationOfState = "perfectGas";
        model.phases[0].initialEnergy = 1500.0;
        model.phases[0].formationEnthalpy = -25000.0;
        model.phases[0].minFullyContinuousAlpha = 0.85;
        model.phases[0].minPartlyContinuousAlpha = 0.25;
        model.phases[0].heatMinFullyContinuousAlpha = 0.95;
        model.phases[0].heatMinPartlyContinuousAlpha = 0.05;
        model.segregatedDragM = 0.65;
        model.segregatedDragN = 7.5;
        model.heatTransferResidualAlpha = 2.0e-4;
        model.eulerianAlphaSubCycles = 5;
        model.eulerianAlphaCorrectors = 4;
        model.eulerianMulesCorrection = true;
        model.eulerianMulesCorrRelax = 0.35;
        model.eulerianVDotResidualAlpha = 2.0e-4;
        model.eulerianMulesIterations = 9;
        model.eulerianMulesTolerance = 1.0e-3;
        model.eulerianMulesGlobalBounds = true;
        model.eulerianMulesExtremaCoeff = 0.25;
        model.eulerianMulesBoundaryExtremaCoeff = 0.15;
        model.eulerianMulesSmoothingCoeff = 0.05;
        model.eulerianClip = false;
        model.energySolver = "PBiCGStab";
        model.energyTolerance = 2.0e-7;
        model.energyRelTol = 0.03;
        model.predictMomentum = true;
        model.faceMomentum = true;
        model.dragCorrection = false;
        model.nEnergyCorrectors = 3;
        model.enableHeatTransfer = true;
        model.enableSurfaceTension = true;
        model.referencePressure = 123456.0;
        model.surfaceTension = 0.07;
        check(physics::validateMultiphaseModelConfiguration(model).empty(),
              "accept valid Foundation 14 Eulerian model with two thermophysical phases");
        const auto serialized = physics::serializeMultiphaseModelConfiguration(model);
        const auto restored = physics::deserializeMultiphaseModelConfiguration(serialized);
        check(restored.model == physics::PhysicsModelKind::Eulerian
              && restored.phases.size() == 2
              && restored.phases[1].equationOfState == "perfectGas"
              && restored.enableHeatTransfer
              && restored.enableSurfaceTension
              && std::abs(restored.phases[0].diameter - 1.0e-4) < 1.0e-12
              && std::abs(restored.phases[0].initialEnergy - 1500.0) < 1.0e-12
              && std::abs(restored.phases[0].formationEnthalpy + 25000.0) < 1.0e-12
              && std::abs(restored.segregatedDragM - 0.65) < 1.0e-12
              && std::abs(restored.segregatedDragN - 7.5) < 1.0e-12
              && restored.eulerianAlphaSubCycles == 5
              && restored.eulerianAlphaCorrectors == 4
              && restored.eulerianMulesCorrection
              && std::abs(restored.eulerianMulesCorrRelax - 0.35) < 1.0e-12
              && std::abs(restored.eulerianVDotResidualAlpha - 2.0e-4) < 1.0e-12
              && restored.eulerianMulesIterations == 9
              && std::abs(restored.eulerianMulesTolerance - 1.0e-3) < 1.0e-12
              && restored.eulerianMulesGlobalBounds && !restored.eulerianClip
              && std::abs(restored.eulerianMulesExtremaCoeff - 0.25) < 1.0e-12
              && std::abs(restored.eulerianMulesBoundaryExtremaCoeff - 0.15) < 1.0e-12
              && std::abs(restored.eulerianMulesSmoothingCoeff - 0.05) < 1.0e-12
              && restored.energySolver == "PBiCGStab"
              && restored.predictMomentum && !restored.dragCorrection && restored.faceMomentum
              && restored.nEnergyCorrectors == 3
              && std::abs(restored.referencePressure - 123456.0) < 1.0e-9,
              "round-trip Eulerian phase properties, EOS, p_rgh reference pressure and interphase model selections");

        auto bad = model;
        bad.phases[1].initialVolumeFraction = 0.7;
        check(!physics::validateMultiphaseModelConfiguration(bad).empty(),
              "reject initial phase volume fractions that do not sum to unity");
        bad = model;
        bad.phases[0].alphaMax = 0.0;
        check(!physics::validateMultiphaseModelConfiguration(bad).empty(),
              "reject invalid native phase alphaMax packing limit");
        bad = model;
        bad.dragModel = "inventedDrag";
        check(!physics::validateMultiphaseModelConfiguration(bad).empty(),
              "reject unsupported Foundation 14 interphase drag model name");
        bad = model;
        bad.referencePressure = 0.0;
        check(!physics::validateMultiphaseModelConfiguration(bad).empty(),
              "reject non-positive Eulerian common p_rgh reference pressure");

        openfoam::EulerianCaseConfiguration cfg;
        cfg.baseCase.caseName = "EulerianBubbleColumn";
        cfg.baseCase.targetDirectory = temp / "two-phase";
        cfg.baseCase.sourceMeshPath = meshData.source_path;
        cfg.baseCase.engineeringModel = engineering;
        cfg.baseCase.timeMode = openfoam::CaseTimeMode::Transient;
        cfg.baseCase.endTime = 0.1;
        cfg.baseCase.deltaT = 1.0e-4;
        cfg.baseCase.adjustTimeStep = true;
        cfg.baseCase.maxCo = 0.5;
        cfg.baseCase.laplacianScheme = "Gauss linear corrected";
        cfg.baseCase.interpolationScheme = "cubic";
        cfg.baseCase.surfaceNormalGradientScheme = "limited corrected 0.5";
        cfg.baseCase.pressureVelocityCoupling = openfoam::PressureVelocityCoupling::PIMPLE;
        cfg.multiphase = model;
        cfg.referencePressure = model.referencePressure;
        check(openfoam::EulerianCaseGenerator::validateConfiguration(meshData, cfg).empty(),
              "accept transient laminar Eulerian imported-volume-mesh configuration");
        const auto generated = openfoam::EulerianCaseGenerator{}.generate(meshData, cfg);
        check(openfoam::EulerianCaseGenerator::validateGeneratedCase(generated.caseDirectory).empty(),
              "structurally validate generated Foundation 14 multiphaseEuler case");
        if (engineering.boundaryConditions.size() > 2) {
            const auto symmetryPatch = engineering.boundaryConditions[1].name;
            const auto hasSymmetryPatch = [&symmetryPatch](const std::string& field) {
                const auto start = field.find(symmetryPatch + "\n    {");
                if (start == std::string::npos) return false;
                const auto end = field.find("\n    }", start);
                return end != std::string::npos
                    && field.substr(start, end - start).find("symmetryPlane;") != std::string::npos;
            };
            check(hasSymmetryPatch(read(generated.caseDirectory / "0/p_rgh"))
                  && hasSymmetryPatch(read(generated.caseDirectory / "0/alpha.water"))
                  && hasSymmetryPatch(read(generated.caseDirectory / "0/U.water"))
                  && hasSymmetryPatch(read(generated.caseDirectory / "0/e.water")),
                  "write symmetryPlane consistently for Eulerian p_rgh, alpha, phase velocity and phase energy");
        }
        const std::vector<std::pair<openfoam::TurbulenceModel, std::string>> eulerianTurbulenceModels = {
            {openfoam::TurbulenceModel::Laminar, "laminar"},
            {openfoam::TurbulenceModel::KEpsilon, "kEpsilon"},
            {openfoam::TurbulenceModel::RNGkEpsilon, "RNGkEpsilon"},
            {openfoam::TurbulenceModel::KOmegaSST, "kOmegaSST"},
            {openfoam::TurbulenceModel::LESSmagorinsky, "Smagorinsky"},
            {openfoam::TurbulenceModel::LESkEqn, "kEqn"},
            {openfoam::TurbulenceModel::LaheyKEpsilon, "LaheyKEpsilon"},
            {openfoam::TurbulenceModel::KOmegaSSTSato, "kOmegaSSTSato"},
            {openfoam::TurbulenceModel::ContinuousGasKEpsilon, "continuousGasKEpsilon"},
            {openfoam::TurbulenceModel::MixtureKEpsilon, "mixtureKEpsilon"},
            {openfoam::TurbulenceModel::LESSmagorinskyZhang, "SmagorinskyZhang"},
            {openfoam::TurbulenceModel::LESNicenoKEqn, "NicenoKEqn"},
            {openfoam::TurbulenceModel::LESContinuousGasKEqn, "continuousGasKEqn"}
        };
        for (const auto& selection : eulerianTurbulenceModels) {
            auto turbulenceConfig = cfg;
            turbulenceConfig.baseCase.targetDirectory = temp / ("eulerian-turbulence-" + selection.second);
            turbulenceConfig.baseCase.engineeringModel.turbulenceModel = selection.first;
            const auto issues = openfoam::EulerianCaseGenerator::validateConfiguration(meshData, turbulenceConfig);
            check(issues.empty(), "Eulerian accepts Foundation 14 multiphaseEuler turbulence selection " + selection.second);
            if (!issues.empty()) continue;
            const auto turbulenceGenerated = openfoam::EulerianCaseGenerator{}.generate(meshData, turbulenceConfig);
            const auto momentumTransport = read(turbulenceGenerated.caseDirectory / "constant/momentumTransport.water");
            const auto generatedSchemes = read(turbulenceGenerated.caseDirectory / "system/fvSchemes");
            const auto generatedSolution = read(turbulenceGenerated.caseDirectory / "system/fvSolution");
            check(momentumTransport.find(selection.second) != std::string::npos
                  && generatedSchemes.find("wallDist") != std::string::npos
                  && generatedSchemes.find("method meshWave;") != std::string::npos
                  && generatedSolution.find(".*Final") != std::string::npos
                  && openfoam::EulerianCaseGenerator::validateGeneratedCase(turbulenceGenerated.caseDirectory).empty(),
                  "generate complete Foundation 14 Eulerian per-phase turbulence dictionaries (wallDist and final fields) for " + selection.second);
        }
        auto noHeat = cfg;
        noHeat.baseCase.targetDirectory = temp / "two-phase-no-heat";
        noHeat.multiphase.enableHeatTransfer = false;
        const auto noHeatGenerated = openfoam::EulerianCaseGenerator{}.generate(meshData, noHeat);
        check(openfoam::EulerianCaseGenerator::validateGeneratedCase(noHeatGenerated.caseDirectory).empty()
              && read(noHeatGenerated.caseDirectory / "system/cfdw-eulerian.properties").find("heat_transfer=off") != std::string::npos
              && read(noHeatGenerated.caseDirectory / "constant/heatTransfer").find("RanzMarshall") == std::string::npos,
              "allow explicitly disabled interphase heat transfer without false missing-model preflight");

        const auto control = read(generated.caseDirectory / "system/controlDict");
        const auto pressureField = read(generated.caseDirectory / "0/p_rgh");
        const auto phaseProperties = read(generated.caseDirectory / "constant/phaseProperties");
        const auto momentum = read(generated.caseDirectory / "constant/momentumTransfer");
        const auto heat = read(generated.caseDirectory / "constant/heatTransfer");
        const auto schemes = read(generated.caseDirectory / "system/fvSchemes");
        const auto solution = read(generated.caseDirectory / "system/fvSolution");
        check(control.find("solver          multiphaseEuler;") != std::string::npos
              && control.find("application") == std::string::npos,
              "select the Foundation 14 multiphaseEuler modular solver rather than a legacy application name");
        check(pressureField.find("dimensions      [1 -1 -2 0 0 0 0];") != std::string::npos
              && pressureField.find("internalField   uniform 123456;") != std::string::npos,
              "write the user-configured Eulerian common p_rgh reference pressure in Pa");
        check(phaseProperties.find("phases          (water air )") != std::string::npos
              && phaseProperties.find("purePhaseModel") != std::string::npos
              && phaseProperties.find("residualAlpha") != std::string::npos
              && phaseProperties.find("alphaMax") != std::string::npos
              && phaseProperties.find("diameterModel") != std::string::npos,
              "write native phase definitions, constant diameter models, residualAlpha and alphaMax");
        check(momentum.find("SchillerNaumann") != std::string::npos
              && momentum.find("constantCoefficient") != std::string::npos
              && momentum.find("lift {}") != std::string::npos
              && momentum.find("wallLubrication {}") != std::string::npos,
              "write Foundation 14 pair-based drag/virtualMass and explicit empty optional interaction models");
        check(heat.find("RanzMarshall") != std::string::npos
              && heat.find("residualAlpha 0.0002;") != std::string::npos
              && heat.find("minFullyContinuousAlpha.water 0.95;") != std::string::npos
              && heat.find("minPartlyContinuousAlpha.water 0.05;") != std::string::npos,
              "write GUI-configured RanzMarshall residual and blending thresholds");
        check(read(generated.caseDirectory / "constant/physicalProperties.water").find("hf              -25000;") != std::string::npos
              && read(generated.caseDirectory / "0/e.water").find("internalField   uniform 1500;") != std::string::npos,
              "write per-phase initial energy and formation enthalpy");
        check(momentum.find("m 0.65;") != std::string::npos
              && momentum.find("n 7.5;") != std::string::npos,
              "write GUI-configured segregated drag blending coefficients");
        const auto eulerianDiagnostics = read(generated.caseDirectory / "system/cfdworkbenchEulerianDiagnostics");
        check(eulerianDiagnostics.find("cellZone all;") != std::string::npos
              && eulerianDiagnostics.find("fieldMinMax") == std::string::npos
              && eulerianDiagnostics.find("volIntegrate") != std::string::npos,
              "integrate each alpha field over all cells without unsupported fieldMinMax diagnostics");
        check(schemes.find("d2dt2Schemes\n{\n    default Euler;") != std::string::npos,
              "writes Foundation 14 d2dt2Schemes/default Euler in Eulerian cases");
        check(schemes.find("div(phi,alpha.water)") != std::string::npos
              && schemes.find("div(phir,alpha.water,alpha.air)") != std::string::npos
              && schemes.find("div(alphaRhoPhi,U)") != std::string::npos
              && schemes.find("limitedLinearV 1") != std::string::npos
              && schemes.find("default Gauss linear corrected;") != std::string::npos
              && schemes.find("default cubic;") != std::string::npos
              && schemes.find("default limited corrected 0.5;") != std::string::npos,
              "write GUI-configured phase, convection, laplacian, interpolation and snGrad schemes");
        check(solution.find("alpha\n    {") != std::string::npos
              && solution.find("U.*") != std::string::npos
              && solution.find("e.*") != std::string::npos
              && solution.find("p_rghFinal") != std::string::npos
              && solution.find("MULESCorr yes") != std::string::npos
              && solution.find("MULESCorrRelax 0.35") != std::string::npos
              && solution.find("vDotResidualAlpha 0.0002") != std::string::npos
              && solution.find("nAlphaSubCycles 5") != std::string::npos
              && solution.find("nCorrectors 4") != std::string::npos
              && solution.find("nIter 9") != std::string::npos
              && solution.find("tol 0.001") != std::string::npos
              && solution.find("globalBounds yes") != std::string::npos
              && solution.find("extremaCoeff 0.25") != std::string::npos
              && solution.find("boundaryExtremaCoeff 0.15") != std::string::npos
              && solution.find("smoothingCoeff 0.05") != std::string::npos
              && solution.find("clip no") != std::string::npos
              && solution.find("momentumPredictor yes") != std::string::npos
              && solution.find("dragCorrection no") != std::string::npos
              && solution.find("faceMomentum yes") != std::string::npos
              && solution.find("nEnergyCorrectors 3") != std::string::npos
              && solution.find("VmDdtCorrection") == std::string::npos
              && solution.find("solver PBiCGStab;") != std::string::npos
              && solution.find("tolerance 2e-07;") != std::string::npos
              && solution.find("PIMPLE") != std::string::npos,
              "write Foundation 14 multiphaseEuler alpha/MULES, phase energy solvers and documented PIMPLE controls");
        check(fs::is_regular_file(generated.caseDirectory / "0/alpha.water")
              && fs::is_regular_file(generated.caseDirectory / "0/alpha.air")
              && fs::is_regular_file(generated.caseDirectory / "0/U.water")
              && fs::is_regular_file(generated.caseDirectory / "0/U.air")
              && fs::is_regular_file(generated.caseDirectory / "0/e.water")
              && fs::is_regular_file(generated.caseDirectory / "0/e.air")
              && fs::is_regular_file(generated.caseDirectory / "constant/physicalProperties.water")
              && fs::is_regular_file(generated.caseDirectory / "constant/physicalProperties.air"),
              "write phase-specific alpha, velocity, energy, thermophysical and momentum-transport files");
        check(!fs::exists(generated.caseDirectory / "0/p")
              && !fs::exists(generated.caseDirectory / "0/U")
              && fs::is_regular_file(generated.caseDirectory / "0/p_rgh"),
              "remove incompatible single-phase p and U fields and retain the common pressure p_rgh field");
        check(read(generated.caseDirectory / "constant/physicalProperties.air").find("equationOfState perfectGas;") != std::string::npos,
              "emit the selected perfectGas equation of state for the air phase");
        check(read(generated.caseDirectory / "0/p_rgh").find("dimensions      [1 -1 -2 0 0 0 0];") != std::string::npos,
              "use dimensional pressure units for the compressible Eulerian p_rgh field");

        bool unconvertedRejected = false;
        try { (void)openfoam::inspectSolverCase(generated.caseDirectory); }
        catch (const std::exception& error) {
            unconvertedRejected = std::string(error.what()).find("Eulerian case has no constant/polyMesh") != std::string::npos;
        }
        check(unconvertedRejected,
              "recognize Eulerian model marker and require the selected mesh workflow plus checkMesh before foamRun");

        write(generated.caseDirectory / "system/userNotes.txt", "keep this note\n");
        auto regenerated = openfoam::EulerianCaseGenerator{}.generate(meshData, cfg);
        check(!regenerated.retainedBackup.empty() && fs::is_directory(regenerated.retainedBackup)
              && read(regenerated.retainedBackup / "system/userNotes.txt") == "keep this note\n",
              "create a full timestamped backup and retain user-added native files on regeneration");
        check(openfoam::EulerianCaseGenerator::validateGeneratedCase(regenerated.caseDirectory).empty(),
              "validate the regenerated committed Eulerian case");

        auto threePhase = model;
        threePhase.phases.push_back({"solids", 2500.0, 1.0e-3});
        threePhase.phases[0].initialVolumeFraction = 0.15;
        threePhase.phases[1].initialVolumeFraction = 0.65;
        threePhase.phases[2].initialVolumeFraction = 0.20;
        threePhase.phases[2].alphaMax = 0.62;
        auto threeCfg = cfg;
        threeCfg.baseCase.targetDirectory = temp / "three-phase";
        threeCfg.multiphase = threePhase;
        check(physics::validateMultiphaseModelConfiguration(threePhase).empty(),
              "accept a three-phase gas-liquid-solid Eulerian configuration");
        const auto threeGenerated = openfoam::EulerianCaseGenerator{}.generate(meshData, threeCfg);
        check(openfoam::EulerianCaseGenerator::validateGeneratedCase(threeGenerated.caseDirectory).empty()
              && fs::is_regular_file(threeGenerated.caseDirectory / "0/alpha.solids")
              && read(threeGenerated.caseDirectory / "constant/phaseProperties").find("alphaMax        0.62;") != std::string::npos,
              "generate and validate three-phase files and solid packing limit");

        const auto protectedTarget = temp / "protected";
        write(protectedTarget / "system/controlDict", "user-owned\n");
        auto protectedCfg = cfg;
        protectedCfg.baseCase.targetDirectory = protectedTarget;
        bool rejected = false;
        try { (void)openfoam::EulerianCaseGenerator{}.generate(meshData, protectedCfg); }
        catch (const std::exception&) { rejected = true; }
        check(rejected && read(protectedTarget / "system/controlDict") == "user-owned\n",
              "refuse to overwrite an unrecognised non-empty user case");
    } catch (const std::exception& error) {
        check(false, std::string("unexpected exception: ") + error.what());
    }
    std::error_code ignored;
    fs::remove_all(temp, ignored);
    std::cout << "Eulerian tests: " << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
