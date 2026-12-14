#include "backends/openfoam/case_generator.h"
#include "backends/openfoam/physics_configuration.h"
#include "backends/openfoam/lid_driven_cavity_case_generator.h"

#include <cmath>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <regex>
#include <iterator>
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

std::string read(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

void write(const std::filesystem::path& path, const std::string& contents)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << contents;
}

cfdworkbench::openfoam::PhysicsConfiguration makeConfiguration(
    const std::filesystem::path& caseDirectory,
    const std::vector<cfdworkbench::openfoam::CasePatchDefinition>& definitions,
    cfdworkbench::openfoam::TurbulenceModel model)
{
    using namespace cfdworkbench::openfoam;
    PhysicsConfiguration configuration;
    configuration.caseDirectory = caseDirectory;
    configuration.density = 1000.0;
    configuration.dynamicViscosity = 0.0015;
    configuration.turbulenceModel = model;
    configuration.inletVelocity = {{2.0, 0.0, 0.0}};
    configuration.initialVelocity = {{0.1, 0.0, 0.0}};
    configuration.outletKinematicPressure = 0.25;
    configuration.initialKinematicPressure = 0.05;
    configuration.pressureReferenceCell = 3;
    configuration.pressureReferenceValue = 0.0;
    configuration.turbulenceIntensity = 0.05;
    configuration.turbulenceLengthScale = 0.01;
    for (const auto& definition : definitions) {
        PatchBoundaryConfiguration patch;
        patch.name = definition.name;
        patch.meshType = definition.meshType;
        patch.role = definition.suggestedRole;
        configuration.patches.push_back(std::move(patch));
    }
    return configuration;
}

} // namespace

int main()
{
    using namespace cfdworkbench::openfoam;
    const auto temp = std::filesystem::temp_directory_path() / "cfdworkbench_phase6_physics_tests";
    std::error_code ignored;
    std::filesystem::remove_all(temp, ignored);

    try {
        OpenFoamCaseConfiguration caseConfiguration;
        caseConfiguration.caseName = "PhysicsFixture";
        caseConfiguration.targetDirectory = temp / "case";
        const auto generated = OpenFoamCaseGenerator{}.generate(caseConfiguration);
        check(!generated.filesWritten.empty(), "generate base Phase 4 case fixture");

        const auto definitions = PhysicsConfigurationService::discoverPatches(caseConfiguration.targetDirectory);
        check(definitions.size() == 5, "discover all generated blockMesh patches");
        check(definitions.at(0).name == "inlet" && definitions.at(0).suggestedRole == BoundaryRole::Inlet,
              "suggest inlet from patch name");
        check(definitions.at(1).name == "outlet" && definitions.at(1).suggestedRole == BoundaryRole::Outlet,
              "suggest outlet from patch name");
        check(definitions.at(2).meshType == "wall" && definitions.at(2).suggestedRole == BoundaryRole::Wall,
              "preserve wall patch type");
        check(definitions.at(4).meshType == "empty" && definitions.at(4).suggestedRole == BoundaryRole::Empty,
              "preserve empty patch type");

        auto laminar = makeConfiguration(caseConfiguration.targetDirectory, definitions, TurbulenceModel::Laminar);
        check(PhysicsConfigurationService::validateConfiguration(laminar).empty(), "validate laminar physics configuration");
        const auto laminarResult = PhysicsConfigurationService{}.apply(laminar);
        check(std::abs(laminarResult.kinematicViscosity - 1.5e-6) < 1.0e-15,
              "convert dynamic to kinematic viscosity");
        const auto derived = PhysicsConfigurationService::calculateTurbulenceValues(2.0, 0.05, 0.01);
        check(std::abs(derived.k - 0.015) < 1.0e-14,
              "calculate turbulent kinetic energy from inlet speed and intensity");
        check(std::abs(derived.epsilon - std::pow(0.09, 0.75) * std::pow(0.015, 1.5) / 0.01) < 1.0e-12,
              "calculate dissipation rate from k and length scale");
        check(std::abs(derived.omega - std::sqrt(0.015) / (std::pow(0.09, 0.25) * 0.01)) < 1.0e-12,
              "calculate specific dissipation rate for SST");
        const auto properties = read(caseConfiguration.targetDirectory / "constant/physicalProperties");
        check(properties.find("nu              1.5e-06;") != std::string::npos,
              "write derived kinematic viscosity");
        check(properties.find("rho             1000;") != std::string::npos,
              "write fluid density");
        const auto transport = read(caseConfiguration.targetDirectory / "constant/momentumTransport");
        check(transport.find("simulationType  laminar;") != std::string::npos,
              "write laminar momentum transport model");
        const auto velocity = read(caseConfiguration.targetDirectory / "0/U");
        check(velocity.find("internalField   uniform (0.1 0 0);") != std::string::npos,
              "write initial velocity");
        check(velocity.find("type            fixedValue;") != std::string::npos
              && velocity.find("uniform (2 0 0)") != std::string::npos,
              "write inlet velocity boundary value");
        const auto pressure = read(caseConfiguration.targetDirectory / "0/p");
        check(pressure.find("uniform 0.25;") != std::string::npos,
              "write outlet kinematic pressure");
        check(read(caseConfiguration.targetDirectory / "system/fvSolution").find("pRefCell 3;") != std::string::npos,
              "write pressure reference cell");
        check(std::filesystem::exists(laminarResult.backupDirectory / "0/U"),
              "preserve pre-configuration field in backup");

        auto kEpsilon = makeConfiguration(caseConfiguration.targetDirectory, definitions, TurbulenceModel::KEpsilon);
        const auto kEpsilonResult = PhysicsConfigurationService{}.apply(kEpsilon);
        check(kEpsilonResult.turbulenceValues.k > 0.0 && kEpsilonResult.turbulenceValues.epsilon > 0.0,
              "derive positive k-epsilon initial values");
        check(read(caseConfiguration.targetDirectory / "constant/momentumTransport").find("model           kEpsilon;") != std::string::npos,
              "write RAS kEpsilon model");
        check(read(caseConfiguration.targetDirectory / "constant/momentumTransport").find("viscosityModel  Newtonian;") != std::string::npos,
              "write explicit Newtonian RAS viscosity model");
        check(std::filesystem::exists(caseConfiguration.targetDirectory / "0/k"), "write k field");
        check(std::filesystem::exists(caseConfiguration.targetDirectory / "0/epsilon"), "write epsilon field");
        check(std::filesystem::exists(caseConfiguration.targetDirectory / "0/nut"), "write nut field");
        check(read(caseConfiguration.targetDirectory / "0/k").find("kqRWallFunction") != std::string::npos,
              "write k wall function");
        check(read(caseConfiguration.targetDirectory / "0/epsilon").find("epsilonWallFunction") != std::string::npos,
              "write epsilon wall function");
        const auto schemes = read(caseConfiguration.targetDirectory / "system/fvSchemes");
        check(schemes.find("div(phi,k)") != std::string::npos
              && schemes.find("div(phi,epsilon)") != std::string::npos,
              "add turbulence convection schemes");
        auto selectedRansSchemes = kEpsilon;
        selectedRansSchemes.turbulenceConvectionScheme = "Gauss vanLeer";
        selectedRansSchemes.wallDistanceMethod = "Poisson";
        (void)PhysicsConfigurationService{}.apply(selectedRansSchemes);
        const auto selectedRansFvSchemes = read(caseConfiguration.targetDirectory / "system/fvSchemes");
        check(selectedRansFvSchemes.find("div(phi,k) Gauss vanLeer;") != std::string::npos
              && selectedRansFvSchemes.find("div(phi,epsilon) Gauss vanLeer;") != std::string::npos
              && selectedRansFvSchemes.find("method          Poisson;") != std::string::npos,
              "write scalar RANS convection and wall-distance methods to the applicable fvSchemes entries");
        const auto solution = read(caseConfiguration.targetDirectory / "system/fvSolution");
        check(solution.find("    k\n") != std::string::npos
              && solution.find("    epsilon\n") != std::string::npos,
              "add turbulence linear solvers");
        const auto blockMesh = read(caseConfiguration.targetDirectory / "system/blockMeshDict");
        check(blockMesh.find("bottomWall\n    {\n        type wall;") != std::string::npos,
              "preserve physical wall patch type in blockMeshDict");

        auto sst = makeConfiguration(caseConfiguration.targetDirectory, definitions, TurbulenceModel::KOmegaSST);
        const auto sstResult = PhysicsConfigurationService{}.apply(sst);
        check(sstResult.turbulenceValues.omega > 0.0, "derive positive SST omega initial value");
        check(read(caseConfiguration.targetDirectory / "constant/momentumTransport").find("model           kOmegaSST;") != std::string::npos,
              "write kOmegaSST model");
        check(std::filesystem::exists(caseConfiguration.targetDirectory / "0/omega"), "write omega field");
        check(read(caseConfiguration.targetDirectory / "0/omega").find("omegaWallFunction") != std::string::npos,
              "write omega wall function");

        auto sstSpalding = sst;
        sstSpalding.turbulenceWallTreatment = TurbulenceWallTreatment::ContinuousSpalding;
        (void)PhysicsConfigurationService{}.apply(sstSpalding);
        const auto sstSpaldingNut = read(caseConfiguration.targetDirectory / "0/nut");
        check(sstSpaldingNut.find("nutUSpaldingWallFunction") != std::string::npos
              && sstSpaldingNut.find("nutkWallFunction") == std::string::npos,
              "write continuous Spalding nut wall treatment for k-omega SST in Physics setup");
        check(read(caseConfiguration.targetDirectory / "system/fvSchemes").find("div(phi,omega)") != std::string::npos,
              "add omega convection scheme");

        for (const auto& entry : std::vector<std::pair<TurbulenceModel, std::string>>{
                 {TurbulenceModel::RNGkEpsilon, "RNGkEpsilon"},
                 {TurbulenceModel::RealizableKE, "realizableKE"},
                 {TurbulenceModel::KOmega2006, "kOmega2006"},
                 {TurbulenceModel::KOmegaSSTSAS, "kOmegaSSTSAS"}}) {
            OpenFoamCaseConfiguration freshBase;
            freshBase.caseName = "Physics_" + entry.second;
            freshBase.targetDirectory = temp / ("case_" + entry.second);
            (void)OpenFoamCaseGenerator{}.generate(freshBase);
            const auto freshDefinitions = PhysicsConfigurationService::discoverPatches(freshBase.targetDirectory);
            auto expanded = makeConfiguration(freshBase.targetDirectory, freshDefinitions, entry.first);
            const auto generated = PhysicsConfigurationService{}.apply(expanded);
            const auto momentum = read(freshBase.targetDirectory / "constant/momentumTransport");
            check(generated.filesWritten.size() > 0
                  && momentum.find("model           " + entry.second + ";") != std::string::npos,
                  "write Foundation 14 momentumTransport model " + entry.second);
            if (isKEpsilonFamily(entry.first)) {
                check(std::filesystem::exists(freshBase.targetDirectory / "0/k")
                      && std::filesystem::exists(freshBase.targetDirectory / "0/epsilon")
                      && !std::filesystem::exists(freshBase.targetDirectory / "0/omega"),
                      "write epsilon-family fields for " + entry.second);
            } else {
                check(std::filesystem::exists(freshBase.targetDirectory / "0/k")
                      && std::filesystem::exists(freshBase.targetDirectory / "0/omega")
                      && !std::filesystem::exists(freshBase.targetDirectory / "0/epsilon"),
                      "write omega-family field for " + entry.second);
            }
        }

        OpenFoamCaseConfiguration spalartBase;
        spalartBase.caseName = "Physics_SpalartAllmaras";
        spalartBase.targetDirectory = temp / "case_SpalartAllmaras";
        (void)OpenFoamCaseGenerator{}.generate(spalartBase);
        const auto spalartDefinitions = PhysicsConfigurationService::discoverPatches(spalartBase.targetDirectory);
        auto spalart = makeConfiguration(spalartBase.targetDirectory, spalartDefinitions, TurbulenceModel::SpalartAllmaras);
        const auto spalartResult = PhysicsConfigurationService{}.apply(spalart);
        const auto spalartMomentum = read(spalartBase.targetDirectory / "constant/momentumTransport");
        const auto spalartSchemes = read(spalartBase.targetDirectory / "system/fvSchemes");
        const auto spalartSolution = read(spalartBase.targetDirectory / "system/fvSolution");
        check(spalartResult.turbulenceValues.nuTilda > 0.0
              && spalartMomentum.find("simulationType  RAS;") != std::string::npos
              && spalartMomentum.find("model           SpalartAllmaras;") != std::string::npos,
              "write Foundation 14 SpalartAllmaras momentumTransport with RAS model type");
        check(std::filesystem::exists(spalartBase.targetDirectory / "0/nuTilda")
              && std::filesystem::exists(spalartBase.targetDirectory / "0/nut")
              && !std::filesystem::exists(spalartBase.targetDirectory / "0/k"),
              "write Spalart-Allmaras nuTilda and derived nut fields without k-epsilon fields");
        check(spalartSchemes.find("div(phi,nuTilda)") != std::string::npos
              && spalartSolution.find("nuTilda") != std::string::npos,
              "write Spalart-Allmaras convection scheme and matching matrix-solver controls");

        // Remove the previous k-epsilon field. The scoped physics writer
        // preserves unrelated user fields by design, so stale files are not
        // evidence of the selected k-omega model's generated field set.
        std::filesystem::remove(caseConfiguration.targetDirectory / "0/epsilon");
        std::filesystem::remove(caseConfiguration.targetDirectory / "0/nuTilda");
        auto kOmega = makeConfiguration(caseConfiguration.targetDirectory, definitions, TurbulenceModel::KOmega);
        const auto kOmegaResult = PhysicsConfigurationService{}.apply(kOmega);
        check(kOmegaResult.turbulenceValues.k > 0.0 && kOmegaResult.turbulenceValues.omega > 0.0,
              "derive positive standard k-omega initial values");
        check(read(caseConfiguration.targetDirectory / "constant/momentumTransport").find("model           kOmega;") != std::string::npos,
              "write Foundation 14 standard kOmega model");
        check(std::filesystem::exists(caseConfiguration.targetDirectory / "0/k")
              && std::filesystem::exists(caseConfiguration.targetDirectory / "0/omega")
              && !std::filesystem::exists(caseConfiguration.targetDirectory / "0/epsilon"),
              "write standard k-omega fields without epsilon");

        auto invalid = laminar;
        invalid.patches.front().role = BoundaryRole::Unassigned;
        check(!PhysicsConfigurationService::validateConfiguration(invalid).empty(),
              "reject unassigned patches");
        invalid = laminar;
        invalid.patches[0].name = "../unsafe";
        check(!PhysicsConfigurationService::validateConfiguration(invalid).empty(),
              "reject unsafe OpenFOAM patch name");
        invalid = laminar;
        invalid.patches[4].role = BoundaryRole::Wall;
        check(!PhysicsConfigurationService::validateConfiguration(invalid).empty(),
              "reject empty patch assigned as wall");
        invalid = laminar;
        invalid.patches.pop_back();
        check(!PhysicsConfigurationService::validateConfiguration(invalid).empty(),
              "reject incomplete patch assignment list");
        invalid = laminar;
        PatchBoundaryConfiguration missingPatch;
        missingPatch.name = "notInMesh";
        missingPatch.meshType = "patch";
        missingPatch.role = BoundaryRole::Wall;
        invalid.patches.push_back(std::move(missingPatch));
        check(!PhysicsConfigurationService::validateConfiguration(invalid).empty(),
              "reject a boundary role for a patch not present in the mesh");
        invalid = laminar;
        invalid.patches[2].role = BoundaryRole::Empty;
        check(PhysicsConfigurationService::validateConfiguration(invalid).empty(),
              "allow a generic planar mesh patch to be designated empty for a 2D case");
        invalid = laminar;
        invalid.patches[4].role = BoundaryRole::Inlet;
        check(!PhysicsConfigurationService::validateConfiguration(invalid).empty(),
              "keep an existing empty patch assigned to Empty");
        invalid = laminar;
        invalid.patches[2].meshType = "processor";
        check(!PhysicsConfigurationService::validateConfiguration(invalid).empty(),
              "reject coupled processor patches unsupported by the boundary editor");

        // Closed-domain lid-driven cavity: allow a moving wall without
        // artificial inlet/outlet patches and preserve the generated 2D setup.
        LidDrivenCavityConfiguration cavitySeed;
        cavitySeed.caseName = "PhysicsCavityFixture";
        cavitySeed.targetDirectory = temp / "cavity";
        cavitySeed.transient = true;
        cavitySeed.ddtScheme = "Euler";
        const auto cavityGenerated = LidDrivenCavityCaseGenerator{}.generate(cavitySeed);
        const auto cavityDefinitions = PhysicsConfigurationService::discoverPatches(cavitySeed.targetDirectory);
        check(cavityDefinitions.size() == 5, "discover all five lid-driven cavity patches");
        auto cavity = makeConfiguration(cavitySeed.targetDirectory, cavityDefinitions, TurbulenceModel::Laminar);
        cavity.density = 1.0;
        cavity.dynamicViscosity = 0.01;
        cavity.inletVelocity = {{0.0, 0.0, 0.0}};
        cavity.movingWallVelocity = {{1.25, 0.0, 0.0}};
        for (auto& patch : cavity.patches) {
            if (patch.name == "topWall") patch.role = BoundaryRole::MovingWall;
            else if (patch.name == "frontAndBack") patch.role = BoundaryRole::Empty;
            else patch.role = BoundaryRole::Wall;
        }
        check(PhysicsConfigurationService::validateConfiguration(cavity).empty(),
              "accept a closed cavity with a moving lid and no inlet/outlet");
        const auto cavityResult = PhysicsConfigurationService{}.apply(cavity);
        check(std::abs(cavityResult.kinematicViscosity - 0.01) < 1.0e-15,
              "preserve the cavity kinematic viscosity through the physics editor");
        const auto cavityU = read(cavitySeed.targetDirectory / "0/U");
        check(cavityU.find("topWall\n    {") != std::string::npos
              && cavityU.find("uniform (1.25 0 0)") != std::string::npos,
              "write configured moving-wall velocity");
        check(cavityU.find("bottomWall\n    {\n        type            noSlip;") != std::string::npos,
              "retain no-slip conditions on stationary cavity walls");
        check(cavityU.find("frontAndBack\n    {\n        type            empty;") != std::string::npos,
              "retain empty front/back patches in the 2D cavity");
        check(read(cavitySeed.targetDirectory / "0/p").find("topWall\n    {\n        type            zeroGradient;") != std::string::npos,
              "write zero-gradient pressure on moving cavity wall");
        check(read(cavitySeed.targetDirectory / "system/blockMeshDict").find("topWall\n    {\n        type wall;") != std::string::npos,
              "keep the moving lid as a wall mesh patch");
        auto badCavity = cavity;
        badCavity.patches.back().role = BoundaryRole::MovingWall;
        check(!PhysicsConfigurationService::validateConfiguration(badCavity).empty(),
              "reject moving-wall role on an empty mesh patch");

        // Explicit OpenFOAM Foundation 14 U/p conditions and numerical schemes
        // are independent of the legacy role shortcut. This checks the
        // generated dictionaries, not the external OpenFOAM runtime parser.
        auto explicitCavity = cavity;
        explicitCavity.ddtScheme = "backward";
        explicitCavity.gradientScheme = "leastSquares";
        explicitCavity.convectionScheme = "Gauss limitedLinearV 1";
        explicitCavity.turbulenceConvectionScheme = "Gauss vanAlbada";
        explicitCavity.wallDistanceMethod = "Poisson";
        explicitCavity.laplacianScheme = "Gauss linear limited corrected 0.33";
        explicitCavity.interpolationScheme = "cubic";
        explicitCavity.surfaceNormalGradientScheme = "limited corrected 0.5";
        for (auto& patch : explicitCavity.patches) {
            patch.velocityCondition = patch.meshType == "empty" ? "empty" : "noSlip";
            patch.pressureCondition = patch.meshType == "empty" ? "empty" : "zeroGradient";
        }
        for (auto& patch : explicitCavity.patches) {
            if (patch.name == "topWall") {
                patch.velocityCondition = "codedFixedValue";
                patch.velocityValue = {{1.25, 0.0, 0.0}};
                patch.velocityAdditionalEntries = "name movingLid; code #{ return vector(1.25, 0, 0); #}; value uniform (1.25 0 0);";
            }
        }
        check(PhysicsConfigurationService::validateConfiguration(explicitCavity).empty(),
              "validate explicit per-field boundary conditions and higher-order schemes");
        LidDrivenCavityConfiguration steadyCavitySeed;
        steadyCavitySeed.caseName = "PhysicsSteadyCavityFixture";
        steadyCavitySeed.targetDirectory = temp / "steady-cavity";
        (void)LidDrivenCavityCaseGenerator{}.generate(steadyCavitySeed);
        const auto steadyCavityDefinitions = PhysicsConfigurationService::discoverPatches(steadyCavitySeed.targetDirectory);
        auto incompatibleSteadyDdt = makeConfiguration(
            steadyCavitySeed.targetDirectory, steadyCavityDefinitions, TurbulenceModel::Laminar);
        incompatibleSteadyDdt.ddtScheme = "backward";
        check(!PhysicsConfigurationService::validateConfiguration(incompatibleSteadyDdt).empty(),
              "reject transient backward ddt scheme for a steady SIMPLE case");
        // PISO is a transient pressure-velocity algorithm and must not be
        // mistaken for steady SIMPLE when the time scheme is validated or saved.
        const auto pisoCase = temp / "piso-case";
        LidDrivenCavityConfiguration pisoSeed;
        pisoSeed.caseName = "PisoPhysicsFixture";
        pisoSeed.targetDirectory = pisoCase;
        pisoSeed.transient = true;
        pisoSeed.ddtScheme = "backward";
        (void)LidDrivenCavityCaseGenerator{}.generate(pisoSeed);
        auto pisoSolutionText = read(pisoCase / "system/fvSolution");
        const auto pimpleToken = pisoSolutionText.find("PIMPLE");
        check(pimpleToken != std::string::npos, "transient fixture includes the expected PIMPLE control block before PISO conversion");
        if (pimpleToken != std::string::npos) {
            pisoSolutionText.replace(pimpleToken, std::string("PIMPLE").size(), "PISO");
            write(pisoCase / "system/fvSolution", pisoSolutionText);
        }
        const auto pisoDefinitions = PhysicsConfigurationService::discoverPatches(pisoCase);
        auto pisoConfiguration = makeConfiguration(pisoCase, pisoDefinitions, TurbulenceModel::Laminar);
        for (auto& patch : pisoConfiguration.patches) {
            if (patch.name == "topWall") patch.role = BoundaryRole::MovingWall;
            else if (patch.meshType == "empty") patch.role = BoundaryRole::Empty;
            else patch.role = BoundaryRole::Wall;
        }
        pisoConfiguration.ddtScheme = "backward";
        check(PhysicsConfigurationService::validateConfiguration(pisoConfiguration).empty(),
              "accept transient backward ddt scheme with PISO controls");
        (void)PhysicsConfigurationService{}.apply(pisoConfiguration);
        check(read(pisoCase / "system/fvSolution").find("PISO") != std::string::npos,
              "write pressure-reference settings to the active PISO block without creating SIMPLE controls");

        const auto explicitResult = PhysicsConfigurationService{}.apply(explicitCavity);
        const auto explicitU = read(cavitySeed.targetDirectory / "0/U");
        const auto explicitSchemes = read(cavitySeed.targetDirectory / "system/fvSchemes");
        check(explicitU.find("type            codedFixedValue;") != std::string::npos
              && explicitU.find("name movingLid;") != std::string::npos
              && explicitU.find("return vector(1.25, 0, 0);") != std::string::npos,
              "write custom nested OpenFOAM condition entries without overwriting the selected type");
        check(explicitSchemes.find("default backward;") != std::string::npos
              && explicitSchemes.find("default leastSquares;") != std::string::npos
              && explicitSchemes.find("div(phi,U) Gauss limitedLinearV 1;") != std::string::npos
              && explicitSchemes.find("default cubic;") != std::string::npos
              && explicitSchemes.find("default limited corrected 0.5;") != std::string::npos,
              "write independent ddt, gradient, convection, interpolation and snGrad selections");
        check(!explicitResult.filesWritten.empty(), "apply explicit Foundation 14 field conditions and schemes");
        auto invalidExtra = explicitCavity;
        invalidExtra.patches.front().velocityAdditionalEntries = "code #{ unmatched;";
        check(!PhysicsConfigurationService::validateConfiguration(invalidExtra).empty(),
              "reject unbalanced custom OpenFOAM sub-dictionaries");
        (void)cavityGenerated;

        // Verify discovery and patch-type update from a converted polyMesh
        // boundary file rather than blockMeshDict.
        const auto convertedCase = temp / "converted";
        std::filesystem::create_directories(convertedCase / "system");
        write(convertedCase / "system/controlDict", "solver incompressibleFluid;\n");
        write(convertedCase / "system/fvSchemes", "divSchemes { default none; }\n");
        write(convertedCase / "system/fvSolution", "solvers { p { solver GAMG; } }\nPIMPLE { }\n");
        write(convertedCase / "constant/polyMesh/boundary",
            "FoamFile { class polyBoundaryMesh; object boundary; }\n2\n(\n"
            "inlet { type patch; nFaces 4; startFace 8; }\n"
            "outlet { type patch; nFaces 4; startFace 12; }\n"
            "walls.side { type patch; nFaces 8; startFace 16; }\n)\n");
        const auto convertedDefs = PhysicsConfigurationService::discoverPatches(convertedCase);
        check(convertedDefs.size() == 3, "discover patches from OpenFOAM boundary file");
        auto converted = makeConfiguration(convertedCase, convertedDefs, TurbulenceModel::Laminar);
        converted.patches[2].role = BoundaryRole::Wall;
        const auto convertedResult = PhysicsConfigurationService{}.apply(converted);
        check(!convertedResult.filesWritten.empty(), "apply physics to imported polyMesh case");
        check(read(convertedCase / "constant/polyMesh/boundary").find("walls.side { type wall;") != std::string::npos,
              "promote dotted imported patch name to wall polyPatch without regex wildcard matching");

        // Simulation Tree tasks have strict dictionary ownership boundaries.
        // Materials may only write physicalProperties.
        OpenFoamCaseConfiguration scopedSeed;
        scopedSeed.caseName = "ScopedPhysicsFixture";
        scopedSeed.targetDirectory = temp / "scoped";
        (void)OpenFoamCaseGenerator{}.generate(scopedSeed);
        const auto scopedDefinitions = PhysicsConfigurationService::discoverPatches(scopedSeed.targetDirectory);
        auto scoped = makeConfiguration(scopedSeed.targetDirectory, scopedDefinitions, TurbulenceModel::Laminar);
        const auto originalScopedU = read(scopedSeed.targetDirectory / "0/U");
        const auto originalScopedP = read(scopedSeed.targetDirectory / "0/p");
        const auto originalScopedSchemes = read(scopedSeed.targetDirectory / "system/fvSchemes");
        const auto originalScopedTransport = read(scopedSeed.targetDirectory / "constant/momentumTransport");
        const auto originalScopedBoundary = read(scopedSeed.targetDirectory / "constant/polyMesh/boundary");
        scoped.dynamicViscosity = 0.002;
        const auto materialsOnly = PhysicsConfigurationService{}.apply(scoped, PhysicsConfigurationScope::Materials);
        check(materialsOnly.filesWritten.size() == 1
              && materialsOnly.filesWritten.front().filename() == "physicalProperties",
              "Materials task writes only constant/physicalProperties");
        check(read(scopedSeed.targetDirectory / "0/U") == originalScopedU
              && read(scopedSeed.targetDirectory / "0/p") == originalScopedP
              && read(scopedSeed.targetDirectory / "system/fvSchemes") == originalScopedSchemes
              && read(scopedSeed.targetDirectory / "constant/momentumTransport") == originalScopedTransport
              && read(scopedSeed.targetDirectory / "constant/polyMesh/boundary") == originalScopedBoundary,
              "Materials task leaves field, scheme, transport and mesh dictionaries unchanged");
        auto materialsWithoutBoundarySetup = scoped;
        materialsWithoutBoundarySetup.patches.clear();
        materialsWithoutBoundarySetup.dynamicViscosity = 0.003;
        const auto materialsDespiteUnrelatedBoundary = PhysicsConfigurationService{}.apply(
            materialsWithoutBoundarySetup, PhysicsConfigurationScope::Materials);
        check(materialsDespiteUnrelatedBoundary.filesWritten.size() == 1
              && materialsDespiteUnrelatedBoundary.filesWritten.front().filename() == "physicalProperties",
              "Materials validation ignores unrelated boundary setup and still owns only physicalProperties");

        // Simulate a legacy user case created before Phase 4 added this
        // dictionary. Applying the Numerical Schemes task must append it safely.
        auto legacyScopedSchemes = originalScopedSchemes;
        legacyScopedSchemes = std::regex_replace(legacyScopedSchemes,
            std::regex(R"(d2dt2Schemes\s*\{\s*default\s+Euler\s*;\s*\})"), "");
        write(scopedSeed.targetDirectory / "system/fvSchemes", legacyScopedSchemes);
        scoped.gradientScheme = "Gauss linear";
        scoped.d2dt2Scheme = "Euler";
        const auto schemesOnly = PhysicsConfigurationService{}.apply(scoped, PhysicsConfigurationScope::NumericalSchemes);
        check(schemesOnly.filesWritten.size() == 1
              && schemesOnly.filesWritten.front().filename() == "fvSchemes",
              "Numerical Schemes task writes only system/fvSchemes");
        check(std::regex_search(read(scopedSeed.targetDirectory / "system/fvSchemes"),
                                std::regex(R"(d2dt2Schemes\s*\{\s*default\s+Euler\s*;\s*\})")),
              "Numerical Schemes task inserts d2dt2Schemes/default into a legacy case without changing other dictionary ownership");
        check(read(scopedSeed.targetDirectory / "0/U") == originalScopedU
              && read(scopedSeed.targetDirectory / "0/p") == originalScopedP
              && read(scopedSeed.targetDirectory / "constant/momentumTransport") == originalScopedTransport,
              "Numerical Schemes task leaves materials, transport and initial fields unchanged");

        const auto solutionBeforeFluidModel = read(scopedSeed.targetDirectory / "system/fvSolution");
        const auto schemesBeforeFluidModel = read(scopedSeed.targetDirectory / "system/fvSchemes");
        scoped.turbulenceModel = TurbulenceModel::KEpsilon;
        const auto fluidModelOnly = PhysicsConfigurationService{}.apply(scoped, PhysicsConfigurationScope::FluidModels);
        check(std::filesystem::exists(scopedSeed.targetDirectory / "constant/momentumTransport")
              && std::filesystem::exists(scopedSeed.targetDirectory / "0/k")
              && std::filesystem::exists(scopedSeed.targetDirectory / "0/epsilon")
              && std::filesystem::exists(scopedSeed.targetDirectory / "0/nut"),
              "Fluid Models task generates model-specific fields required by RAS");
        check(read(scopedSeed.targetDirectory / "0/U") == originalScopedU
              && read(scopedSeed.targetDirectory / "0/p") == originalScopedP,
              "Fluid Models task leaves U and p fields untouched");
        check(std::any_of(fluidModelOnly.filesWritten.begin(), fluidModelOnly.filesWritten.end(),
              [](const auto& path) { return path.filename() == "momentumTransport"; }),
              "Fluid Models task owns constant/momentumTransport");
        const auto solutionAfterFluidModel = read(scopedSeed.targetDirectory / "system/fvSolution");
        const auto schemesAfterFluidModel = read(scopedSeed.targetDirectory / "system/fvSchemes");
        check(schemesAfterFluidModel.find("div(phi,k)") != std::string::npos
              && schemesAfterFluidModel.find("div(phi,epsilon)") != std::string::npos
              && solutionAfterFluidModel.find("k") != std::string::npos
              && solutionAfterFluidModel.find("epsilon") != std::string::npos
              && std::any_of(fluidModelOnly.filesWritten.begin(), fluidModelOnly.filesWritten.end(),
                  [](const auto& path) { return path.filename() == "fvSchemes"; })
              && std::any_of(fluidModelOnly.filesWritten.begin(), fluidModelOnly.filesWritten.end(),
                  [](const auto& path) { return path.filename() == "fvSolution"; }),
              "Fluid Models task updates model-specific convection and linear-solver entries");
        check(schemesAfterFluidModel.find("gradSchemes") != std::string::npos
              && schemesAfterFluidModel.find("d2dt2Schemes") != std::string::npos,
              "Fluid Models task preserves unrelated finite-volume schemes");
        const auto referenceEntry = [](const std::string& contents) {
            const auto position = contents.find("pRefCell");
            if (position == std::string::npos) return std::string{};
            const auto end = contents.find(';', position);
            return contents.substr(position, end == std::string::npos ? std::string::npos : end - position + 1);
        };
        check(referenceEntry(solutionBeforeFluidModel) == referenceEntry(solutionAfterFluidModel),
              "Fluid Models task preserves existing pressure reference controls in fvSolution");

        const auto beforeBoundaryEditU = read(scopedSeed.targetDirectory / "0/U");
        const auto beforeBoundaryEditP = read(scopedSeed.targetDirectory / "0/p");
        const auto beforeBoundaryEditInternalU = beforeBoundaryEditU.substr(
            beforeBoundaryEditU.find("internalField"), beforeBoundaryEditU.find(';', beforeBoundaryEditU.find("internalField"))
                - beforeBoundaryEditU.find("internalField") + 1);
        scoped.patches.front().velocityCondition = "fixedValue";
        scoped.patches.front().pressureCondition = "zeroGradient";
        const auto boundariesOnly = PhysicsConfigurationService{}.apply(scoped, PhysicsConfigurationScope::BoundaryConditions);
        const auto afterBoundaryEditU = read(scopedSeed.targetDirectory / "0/U");
        const auto afterBoundaryEditP = read(scopedSeed.targetDirectory / "0/p");
        check(boundariesOnly.filesWritten.size() == 2,
              "Boundary Conditions task writes only the U and p field files");
        check(afterBoundaryEditU.find(beforeBoundaryEditInternalU) != std::string::npos
              && beforeBoundaryEditP.find("internalField") != std::string::npos
              && afterBoundaryEditP.find("internalField") != std::string::npos,
              "Boundary Conditions task preserves existing U and p internalField values");

        // A converted VOF/snappy case has a mesh and its VOF marker before
        // ordinary simulation dictionaries are necessarily created. Applying
        // U/p_rgh conditions must create 0/ and write p_rgh, never a single-
        // phase 0/p field.
        const auto vofMeshOnlyCase = temp / "vof-mesh-only";
        write(vofMeshOnlyCase / "constant/polyMesh/boundary",
            "FoamFile { class polyBoundaryMesh; object boundary; }\n3\n(\n"
            "inlet { type patch; nFaces 4; startFace 0; }\n"
            "outlet { type patch; nFaces 4; startFace 4; }\n"
            "hull { type wall; nFaces 8; startFace 8; }\n)\n");
        write(vofMeshOnlyCase / ".cfdworkbench-vof-generated",
              "format=1\napplication=CFDWorkbench\nphysicsModel=VOF\n");
        const auto vofPatches = PhysicsConfigurationService::discoverPatches(vofMeshOnlyCase);
        auto vofBoundarySetup = makeConfiguration(vofMeshOnlyCase, vofPatches, TurbulenceModel::Laminar);
        for (auto& patch : vofBoundarySetup.patches) {
            if (patch.role == BoundaryRole::Inlet) {
                patch.velocityCondition = "fixedValue";
                patch.pressureCondition = "zeroGradient";
            } else if (patch.role == BoundaryRole::Outlet) {
                patch.velocityCondition = "pressureInletOutletVelocity";
                patch.pressureCondition = "fixedValue";
                patch.pressureValue = 120.0;
            } else if (patch.role == BoundaryRole::Wall) {
                patch.velocityCondition = "noSlip";
                patch.pressureCondition = "fixedFluxPressure";
            } else {
                patch.velocityCondition = "noSlip";
                patch.pressureCondition = "fixedFluxPressure";
            }
        }
        vofBoundarySetup.initialKinematicPressure = 35.0;
        const auto vofBoundaryResult = PhysicsConfigurationService{}.apply(
            vofBoundarySetup, PhysicsConfigurationScope::BoundaryConditions);
        check(std::filesystem::is_regular_file(vofMeshOnlyCase / "0/U")
              && std::filesystem::is_regular_file(vofMeshOnlyCase / "0/p_rgh"),
              "Boundary Conditions task creates U and p_rgh in a mesh-only VOF case");
        check(!std::filesystem::exists(vofMeshOnlyCase / "0/p")
              && read(vofMeshOnlyCase / "0/p_rgh").find("dimensions      [1 -1 -2 0 0 0 0];") != std::string::npos
              && read(vofMeshOnlyCase / "0/p_rgh").find("uniform 35;") != std::string::npos,
              "VOF boundary editor writes dynamic-pressure p_rgh in Pa and does not create incompatible 0/p");
        check(vofBoundaryResult.filesWritten.size() == 2,
              "VOF Boundary Conditions task only owns U and p_rgh fields");

        scoped.initialVelocity = {{0.25, 0.0, 0.0}};
        const auto beforeInitializationBoundary = afterBoundaryEditU.substr(afterBoundaryEditU.find("boundaryField"));
        const auto initializationOnly = PhysicsConfigurationService{}.apply(scoped, PhysicsConfigurationScope::Initialization);
        const auto afterInitializationU = read(scopedSeed.targetDirectory / "0/U");
        const auto afterInitializationBoundary = afterInitializationU.substr(afterInitializationU.find("boundaryField"));
        check(std::any_of(initializationOnly.filesWritten.begin(), initializationOnly.filesWritten.end(),
              [](const auto& path) { return path.filename() == "U"; }),
              "Initialization task owns the U initial field entry");
        check(afterInitializationU.find("internalField   uniform (0.25 0 0);") != std::string::npos
              && afterInitializationBoundary == beforeInitializationBoundary,
              "Initialization task changes internalField but preserves boundaryField");

        // A malformed case must be rejected before any dictionary is modified.
        const auto before = read(caseConfiguration.targetDirectory / "constant/physicalProperties");
        invalid = laminar;
        invalid.caseDirectory = temp / "missing";
        check(!PhysicsConfigurationService::validateConfiguration(invalid).empty(),
              "reject missing OpenFOAM case");
        invalid = laminar;
        invalid.density = 0.0;
        check(!PhysicsConfigurationService::validateConfiguration(invalid).empty(),
              "reject non-positive fluid density");
        invalid = laminar;
        invalid.dynamicViscosity = std::numeric_limits<double>::quiet_NaN();
        check(!PhysicsConfigurationService::validateConfiguration(invalid).empty(),
              "reject non-finite dynamic viscosity");
        invalid = laminar;
        invalid.d2dt2Scheme = "backward";
        check(!PhysicsConfigurationService::validateConfiguration(invalid).empty(),
              "reject an unsupported Foundation 14 d2dt2 scheme before changing case files");
        invalid = laminar;
        invalid.inletVelocity = {{0.0, 0.0, 0.0}};
        check(!PhysicsConfigurationService::validateConfiguration(invalid).empty(),
              "reject zero inlet velocity in inlet/outlet case template");
        check(read(caseConfiguration.targetDirectory / "constant/physicalProperties") == before,
              "invalid request leaves existing case unchanged");
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "UNEXPECTED EXCEPTION: " << error.what() << '\n';
    }

    std::filesystem::remove_all(temp, ignored);
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
