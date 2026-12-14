#include "backends/openfoam/three_d_case_generator.h"
#include "backends/openfoam/solver_execution.h"
#include "mesh/mesh_io.h"
#include "physics/engineering_model_setup.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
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
    if (!stream) return {};
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

void write(const std::filesystem::path& path, const std::string& contents)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << contents;
}

bool replaceFirst(std::string& value, const std::string& before, const std::string& after)
{
    const auto position = value.find(before);
    if (position == std::string::npos) return false;
    value.replace(position, before.size(), after);
    return true;
}

cfdworkbench::openfoam::ThreeDCaseConfiguration makeConfiguration(
    const cfdworkbench::mesh::MeshData& mesh,
    const std::filesystem::path& target)
{
    cfdworkbench::openfoam::ThreeDCaseConfiguration configuration;
    configuration.caseName = "Tetra3D";
    configuration.targetDirectory = target;
    configuration.sourceMeshPath = mesh.source_path;
    configuration.engineeringModel = cfdworkbench::physics::makeDefaultEngineeringModelConfiguration(mesh);
    configuration.timeMode = cfdworkbench::openfoam::CaseTimeMode::Steady;
    configuration.endTime = 400;
    configuration.deltaT = 1;
    configuration.writeInterval = 20;
    return configuration;
}

} // namespace

int main()
{
    namespace fs = std::filesystem;
    using namespace cfdworkbench;
    const fs::path root(CFDWORKBENCH_SOURCE_DIR);
    const fs::path fixture = root / "tests/fixtures/gmsh22_tetra_fourpatch.msh";
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path temporary = fs::temp_directory_path() / ("cfdworkbench-m5-tests-" + std::to_string(stamp));

    try {
        const auto loaded = mesh::readGmsh(fixture);
        const auto& meshData = loaded.mesh;
        check(meshData.topological_dimension == 3 && meshData.cell_count == 1,
              "load the 3D tetrahedral MSH fixture");
        check(meshData.boundary_patches.size() == 4,
              "discover all four named physical boundary patches from the fixture");

        const auto model = physics::makeDefaultEngineeringModelConfiguration(meshData);
        check(physics::validateEngineeringModelConfiguration(meshData, model).empty(),
              "M4 saved engineering model is valid against the M5 mesh source");

        const auto laminarTarget = temporary / "laminar";
        auto laminar = makeConfiguration(meshData, laminarTarget);
        const auto issues = openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, laminar);
        check(issues.empty(), "accept valid laminar steady 3D case configuration");
        openfoam::ThreeDCaseGenerator generator;
        const auto generated = generator.generate(meshData, laminar);
        check(generated.caseDirectory == fs::absolute(laminarTarget).lexically_normal(),
              "return the resolved generated case directory");
        check(generated.kinematicViscosity > 0.0
              && std::abs(generated.kinematicViscosity - 1.0e-6) < 1e-15,
              "derive kinematic viscosity from dynamic viscosity and density");
        check(generated.filesWritten.size() == 14,
              "record all generated laminar case files and the generation marker");
        check(fs::is_directory(laminarTarget / "system/functions"),
              "create the optional native system/functions include directory in each generated case");
        auto parallelConfig = makeConfiguration(meshData, temporary / "parallel");
        parallelConfig.parallelProcessingEnabled = true;
        parallelConfig.decomposeParDictionary = "numberOfSubdomains 8;\nmethod scotch;\n";
        const auto parallelGenerated = generator.generate(meshData, parallelConfig);
        check(read(parallelGenerated.caseDirectory / "system/decomposeParDict") == parallelConfig.decomposeParDictionary,
              "project-level parallel processing writes the native system/decomposeParDict verbatim");
        check(openfoam::ThreeDCaseGenerator::validateGeneratedCase(laminarTarget).empty(),
              "pass local structural validation for the generated 3D case");
        bool unconvertedM5Rejected = false;
        try { (void)openfoam::inspectSolverCase(laminarTarget); }
        catch (const std::exception& error) {
            const std::string message = error.what();
            unconvertedM5Rejected = message.find("not converted") != std::string::npos
                || message.find("constant/polyMesh") != std::string::npos;
        }
        check(unconvertedM5Rejected,
              "refuse to launch an M5 3D case before its polyMesh has been converted and checked");

        const auto generationMarker = laminarTarget / ".cfdworkbench-generated";
        const auto savedMarkerContents = read(generationMarker);
        fs::remove(generationMarker);
        bool markerSymlinkCreated = false;
        try {
            fs::create_symlink(laminarTarget / "missing-marker-target", generationMarker);
            markerSymlinkCreated = true;
        } catch (const fs::filesystem_error&) {
            // Windows test hosts may not grant symbolic-link creation privileges.
        }
        if (markerSymlinkCreated) {
            bool markerSymlinkRejected = false;
            try { (void)openfoam::inspectSolverCase(laminarTarget); }
            catch (const std::exception& error) {
                markerSymlinkRejected = std::string(error.what()).find("marker") != std::string::npos;
            }
            check(markerSymlinkRejected,
                  "reject a symbolic-link M5 marker instead of downgrading it to a legacy case");
            fs::remove(generationMarker);
            write(generationMarker, savedMarkerContents);
        } else {
            write(generationMarker, savedMarkerContents);
        }

        const auto polyMeshFixture = root / "tests/fixtures/openfoam_cube/constant/polyMesh";
        const auto mockPolyMesh = laminarTarget / "constant/polyMesh";
        fs::copy(polyMeshFixture, mockPolyMesh, fs::copy_options::recursive);
        auto mockBoundary = read(mockPolyMesh / "boundary");
        const auto wallName = mockBoundary.find("walls");
        if (wallName != std::string::npos) mockBoundary.replace(wallName, 5, "inlet");
        const auto wallType = mockBoundary.find("type wall;");
        if (wallType != std::string::npos) mockBoundary.replace(wallType, 10, "type patch;");
        write(mockPolyMesh / "boundary", mockBoundary);
        write(mockPolyMesh / "cellZones",
              "FoamFile\n{ version 2.0; format ascii; class regIOobject; object cellZones; }\n"
              "1\n(\nfluid\n{ type cellZone; cellLabels List<label> 1 (0); }\n)\n");
        const auto originalPatchTypesManifest = read(laminarTarget / "system/cfdw-patch-types.tsv");
        const auto originalCellZoneManifest = read(laminarTarget / "system/cfdw-cell-zones.tsv");
        const auto originalCellZonesFile = read(mockPolyMesh / "cellZones");


        const auto control = read(laminarTarget / "system/controlDict");
        const auto schemes = read(laminarTarget / "system/fvSchemes");
        const auto solution = read(laminarTarget / "system/fvSolution");
        const auto properties = read(laminarTarget / "constant/physicalProperties");
        const auto velocity = read(laminarTarget / "0/U");
        const auto pressure = read(laminarTarget / "0/p");
        check(control.find("application") == std::string::npos
              && control.find("solver          incompressibleFluid;") != std::string::npos,
              "select the Foundation 14 incompressibleFluid module (launched by foamRun)");
        check(schemes.find("default         steadyState;") != std::string::npos
              && schemes.find("bounded Gauss linearUpwind grad(U)") != std::string::npos,
              "steady case uses steadyState and bounded convection schemes");
        check(schemes.find("d2dt2Schemes\n{\n    default         Euler;") != std::string::npos,
              "all generated Foundation 14 cases explicitly write the supported d2dt2 Euler scheme");
        check(solution.find("SIMPLE") != std::string::npos
              && solution.find("pRefCell       0;") != std::string::npos
              && solution.find("PIMPLE") == std::string::npos,
              "steady case uses SIMPLE with the M4 pressure reference");
        check(properties.find("viscosityModel  constant;") != std::string::npos
              && properties.find("nu              1e-06;") != std::string::npos
              && properties.find("\nrho             1000;") != std::string::npos
              && read(laminarTarget / "system/cfdw-model.properties").find("density_kg_m3=1000\n") != std::string::npos
              && read(laminarTarget / "system/cfdw-model.properties").find("dynamic_viscosity_pa_s=0.001\n") != std::string::npos,
              "write Foundation 14 constant viscosityModel, kinematic nu and density rho while preserving Workbench density/mu metadata");
        check(velocity.find("frontAndBack") == std::string::npos
              && pressure.find("empty") == std::string::npos,
              "do not leak the old 2D empty/frontAndBack patches into the true 3D case");
        check(velocity.find("inlet") != std::string::npos
              && velocity.find("outlet") != std::string::npos
              && velocity.find("walls_top") != std::string::npos
              && pressure.find("walls_bottom") != std::string::npos,
              "write all exact M4 physical patch names into U and p fields");
        check(fs::is_regular_file(laminarTarget / "constant/geometry/source.msh")
              && fs::file_size(laminarTarget / "constant/geometry/source.msh") == fs::file_size(fixture),
              "copy the exact source MSH into the generated case for reproducibility");
        check(read(laminarTarget / "system/cfdw-patch-types.tsv").find("walls_top\twall") != std::string::npos,
              "map no-slip engineering walls to OpenFOAM wall polyPatches");
        check(read(laminarTarget / "system/cfdw-patch-types.tsv").find("inlet\tpatch") != std::string::npos,
              "keep velocity inlet polyPatches as generic patch types");

        write(laminarTarget / "system/cfdw-patch-types.tsv",
              "# patchName\tpolyMeshPatchType\tengineeringBoundaryCondition\n"
              "inlet\tpatch\tVelocity inlet\n");
        const auto solverInfo = openfoam::inspectSolverCase(laminarTarget);
        check(solverInfo.solver == "incompressibleFluid" && solverInfo.end_time.has_value()
              && std::abs(*solverInfo.end_time - 400.0) < 1e-12,
              "pass the generated M5 controlDict through the existing foamRun case preflight");
        check(solverInfo.workbench_3d_case && solverInfo.mesh_cell_count == 1,
              "accept M5 preflight only after parsing the converted 3D polyMesh and verifying its patches and cell zones");

        mockBoundary.replace(mockBoundary.find("type patch;"), 11, "type wall;");
        write(mockPolyMesh / "boundary", mockBoundary);
        bool wrongPatchTypeRejected = false;
        try { (void)openfoam::inspectSolverCase(laminarTarget); }
        catch (const std::exception& error) {
            wrongPatchTypeRejected = std::string(error.what()).find("expected 'patch'") != std::string::npos;
        }
        check(wrongPatchTypeRejected,
              "reject M5 solver launch when the converted polyPatch type differs from the engineering-model manifest");
        mockBoundary.replace(mockBoundary.find("type wall;"), 10, "type patch;");
        write(mockPolyMesh / "boundary", mockBoundary);
        write(mockPolyMesh / "cellZones",
              "FoamFile\n{ version 2.0; format ascii; class regIOobject; object cellZones; }\n"
              "0\n(\n)\n");
        bool missingCellZoneRejected = false;
        try { (void)openfoam::inspectSolverCase(laminarTarget); }
        catch (const std::exception& error) {
            missingCellZoneRejected = std::string(error.what()).find("missing physical cell zone 'fluid'") != std::string::npos;
        }
        check(missingCellZoneRejected,
              "reject M5 solver launch when a required physical volume cellZone is absent");
        check(read(laminarTarget / "system/cfdw-cell-zones.tsv").find("fluid\t21\t1\tFluid region\tWater") != std::string::npos,
              "preserve the M4 named physical volume region as a cell-zone manifest");

        auto closedDomain = makeConfiguration(meshData, temporary / "closed-domain");
        for (auto& patch : closedDomain.engineeringModel.boundaryConditions) {
            patch.type = physics::BoundaryConditionType::NoSlipWall;
            patch.velocity = {{0.0, 0.0, 0.0}};
        }
        check(openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, closedDomain).empty(),
              "accept a closed all-wall laminar 3D case for mesh conversion/checkMesh");
        const auto closedResult = generator.generate(meshData, closedDomain);
        check(!closedResult.filesWritten.empty()
              && openfoam::ThreeDCaseGenerator::validateGeneratedCase(closedDomain.targetDirectory).empty(),
              "generate and structurally validate a closed-domain Foundation 14 case");
        const auto closedU = read(closedDomain.targetDirectory / "0/U");
        const auto closedP = read(closedDomain.targetDirectory / "0/p");
        check(closedU.find("type            noSlip;") != std::string::npos
              && closedU.find("type            fixedValue;") == std::string::npos,
              "write no-slip velocity conditions for a closed domain without requiring inlet/outlet fixed values");
        check(closedP.find("type            zeroGradient;") != std::string::npos
              && read(closedDomain.targetDirectory / "system/fvSolution").find("pRefCell       0;") != std::string::npos,
              "write zero-gradient closed-domain pressure with an explicit reference cell");

        auto zeroGradient = makeConfiguration(meshData, temporary / "zero-gradient");
        const auto zeroGradientPatch = std::find_if(zeroGradient.engineeringModel.boundaryConditions.begin(),
            zeroGradient.engineeringModel.boundaryConditions.end(),
            [](const auto& patch) { return patch.name == "walls_bottom"; });
        check(zeroGradientPatch != zeroGradient.engineeringModel.boundaryConditions.end(),
              "locate a patch for the explicit zeroGradient regression case");
        if (zeroGradientPatch != zeroGradient.engineeringModel.boundaryConditions.end()) {
            zeroGradientPatch->type = physics::BoundaryConditionType::ZeroGradient;
            const auto zeroGradientResult = generator.generate(meshData, zeroGradient);
            check(!zeroGradientResult.filesWritten.empty(),
                  "generate a complete case for the zeroGradient patch assignment");
            const auto zeroGradientU = read(zeroGradient.targetDirectory / "0/U");
            const std::string zeroGradientEntry = "    walls_bottom\n";
            const auto first = zeroGradientU.find(zeroGradientEntry);
            check(first != std::string::npos
                  && zeroGradientU.find(zeroGradientEntry, first + zeroGradientEntry.size()) == std::string::npos,
                  "write a zeroGradient velocity patch exactly once");
            check(openfoam::ThreeDCaseGenerator::validateGeneratedCase(zeroGradient.targetDirectory).empty(),
                  "structurally validate a case containing a zeroGradient patch");
        }
        auto independentFields = makeConfiguration(meshData, temporary / "independent-fields");
        const auto configurePatch = [&](const std::string& name, const std::string& meshType,
                                        const std::string& u, const std::string& p,
                                        const std::array<double, 3>& velocityValue, double pressureValue) {
            const auto found = std::find_if(independentFields.engineeringModel.boundaryConditions.begin(),
                independentFields.engineeringModel.boundaryConditions.end(),
                [&](const auto& patch) { return patch.name == name; });
            if (found != independentFields.engineeringModel.boundaryConditions.end()) {
                found->meshPatchType = meshType;
                found->velocityCondition = u;
                found->pressureCondition = p;
                found->velocity = velocityValue;
                found->kinematicPressure = pressureValue;
            }
        };
        configurePatch("inlet", "patch", "fixedValue", "zeroGradient", {{2.0, 0.0, 0.0}}, 0.0);
        configurePatch("outlet", "patch", "pressureInletOutletVelocity", "fixedValue", {{0.0, 0.0, 0.0}}, 5.0);
        configurePatch("walls_top", "wall", "movingWallVelocity", "fixedFluxPressure", {{1.0, 0.0, 0.0}}, 0.0);
        configurePatch("walls_bottom", "wall", "noSlip", "zeroGradient", {{0.0, 0.0, 0.0}}, 0.0);
        check(openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, independentFields).empty(),
              "accept independent moving-wall, no-slip, velocity inlet/outlet, fixed-pressure and fixed-flux patch conditions");
        const auto independentResult = generator.generate(meshData, independentFields);
        const auto independentU = read(independentFields.targetDirectory / "0/U");
        const auto independentP = read(independentFields.targetDirectory / "0/p");
        check(!independentResult.filesWritten.empty()
              && independentU.find("type            movingWallVelocity;") != std::string::npos
              && independentU.find("value           uniform (1 0 0);") != std::string::npos
              && independentU.find("type            noSlip;") != std::string::npos
              && independentU.find("type            pressureInletOutletVelocity;") != std::string::npos,
              "write movingWallVelocity, its vector value, noSlip and pressureInletOutletVelocity into U");
        check(independentP.find("type            fixedFluxPressure;") != std::string::npos
              && independentP.find("type            fixedValue;") != std::string::npos
              && independentP.find("value           uniform 5;") != std::string::npos,
              "write fixedFluxPressure and fixedValue independently into p");
        check(openfoam::ThreeDCaseGenerator::validateGeneratedCase(independentFields.targetDirectory).empty(),
              "structurally validate the generated case with field-specific boundary settings");

        auto additionalFields = makeConfiguration(meshData, temporary / "additional-fields");
        const auto configureAdditional = [&](const std::string& name, const std::string& meshType,
                                              const std::string& u, const std::string& p) {
            const auto found = std::find_if(additionalFields.engineeringModel.boundaryConditions.begin(),
                additionalFields.engineeringModel.boundaryConditions.end(),
                [&](const auto& patch) { return patch.name == name; });
            if (found != additionalFields.engineeringModel.boundaryConditions.end()) {
                found->meshPatchType = meshType;
                found->velocityCondition = u;
                found->pressureCondition = p;
            }
        };
        configureAdditional("inlet", "patch", "fixedGradient", "inletOutlet");
        configureAdditional("outlet", "patch", "freestream", "totalPressure");
        configureAdditional("walls_top", "wall", "slip", "calculated");
        configureAdditional("walls_bottom", "wall", "zeroGradient", "zeroGradient");
        check(openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, additionalFields).empty(),
              "accept fixedGradient, inletOutlet, freestream, totalPressure, slip, calculated and zeroGradient");
        (void)generator.generate(meshData, additionalFields);
        const auto additionalU = read(additionalFields.targetDirectory / "0/U");
        const auto additionalP = read(additionalFields.targetDirectory / "0/p");
        check(additionalU.find("type            fixedGradient;") != std::string::npos
              && additionalU.find("gradient        uniform (1 0 0);") != std::string::npos
              && additionalU.find("type            freestream;") != std::string::npos
              && additionalU.find("freestreamValue uniform (0 0 0);") != std::string::npos
              && additionalU.find("freestreamValue uniform (0 0 0);\n        value") == std::string::npos
              && additionalU.find("type            slip;") != std::string::npos,
              "write the fixed-gradient, generic freestream and slip velocity dictionaries");
        check(additionalP.find("type            inletOutlet;") != std::string::npos
              && additionalP.find("inletValue      uniform 0;") != std::string::npos
              && additionalP.find("type            totalPressure;") != std::string::npos
              && additionalP.find("p0              uniform 0;") != std::string::npos
              && additionalP.find("type            calculated;") != std::string::npos,
              "write inletOutlet, totalPressure and calculated pressure dictionaries with required entries");

        auto symmetryFields = makeConfiguration(meshData, temporary / "symmetry-fields");
        for (auto& patch : symmetryFields.engineeringModel.boundaryConditions) {
            patch.meshPatchType = "wall";
            patch.velocityCondition = "noSlip";
            patch.pressureCondition = "zeroGradient";
            patch.type = physics::BoundaryConditionType::NoSlipWall;
        }
        auto& symmetryPatch = symmetryFields.engineeringModel.boundaryConditions[2];
        symmetryPatch.meshPatchType = "symmetryPlane";
        symmetryPatch.velocityCondition = "symmetry";
        symmetryPatch.pressureCondition = "symmetry";
        symmetryPatch.type = physics::BoundaryConditionType::Symmetry;
        check(openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, symmetryFields).empty(),
              "accept symmetry field conditions only when paired with a symmetryPlane mesh patch");
        (void)generator.generate(meshData, symmetryFields);
        check(read(symmetryFields.targetDirectory / "0/U").find("type            symmetryPlane;") != std::string::npos
              && read(symmetryFields.targetDirectory / "system/cfdw-patch-types.tsv").find("walls_top\tsymmetryPlane") != std::string::npos,
              "write matching symmetry fields and symmetryPlane mesh metadata");

        auto wedgeFields = makeConfiguration(meshData, temporary / "wedge-fields");
        for (auto& patch : wedgeFields.engineeringModel.boundaryConditions) {
            patch.meshPatchType = "wall";
            patch.velocityCondition = "noSlip";
            patch.pressureCondition = "zeroGradient";
            patch.type = physics::BoundaryConditionType::NoSlipWall;
        }
        for (const auto& name : {std::string("walls_top"), std::string("walls_bottom")}) {
            const auto found = std::find_if(wedgeFields.engineeringModel.boundaryConditions.begin(),
                wedgeFields.engineeringModel.boundaryConditions.end(),
                [&](const auto& patch) { return patch.name == name; });
            if (found != wedgeFields.engineeringModel.boundaryConditions.end()) {
                found->meshPatchType = "wedge";
                found->velocityCondition = "wedge";
                found->pressureCondition = "wedge";
            }
        }
        check(openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, wedgeFields).empty(),
              "accept wedge field conditions paired with wedge mesh patches");
        (void)generator.generate(meshData, wedgeFields);
        check(read(wedgeFields.targetDirectory / "0/U").find("type            wedge;") != std::string::npos
              && read(wedgeFields.targetDirectory / "system/cfdw-patch-types.tsv").find("walls_top\twedge") != std::string::npos,
              "write wedge field and polyPatch types");

        auto invalidField = makeConfiguration(meshData, temporary / "invalid-empty");
        for (auto& patch : invalidField.engineeringModel.boundaryConditions) {
            patch.meshPatchType = "wall";
            patch.velocityCondition = "noSlip";
            patch.pressureCondition = "zeroGradient";
        }
        invalidField.engineeringModel.boundaryConditions.front().velocityCondition = "empty";
        invalidField.engineeringModel.boundaryConditions.front().pressureCondition = "empty";
        const auto emptyIssues = openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, invalidField);
        check(!emptyIssues.empty(),
              "reject empty field conditions in an imported 3D case; use the true 2D workflow instead");

        auto ransFields = makeConfiguration(meshData, temporary / "rans-field-boundaries");
        ransFields.engineeringModel.turbulenceModel = openfoam::TurbulenceModel::KEpsilon;
        const auto configureRansPatch = [&](const std::string& name, const std::string& meshType,
                                            const std::string& u, const std::string& p,
                                            physics::BoundaryConditionType legacyType,
                                            const std::array<double, 3>& velocityValue) {
            const auto found = std::find_if(ransFields.engineeringModel.boundaryConditions.begin(),
                ransFields.engineeringModel.boundaryConditions.end(),
                [&](const auto& patch) { return patch.name == name; });
            if (found != ransFields.engineeringModel.boundaryConditions.end()) {
                found->meshPatchType = meshType;
                found->velocityCondition = u;
                found->pressureCondition = p;
                found->type = legacyType;
                found->velocity = velocityValue;
            }
        };
        configureRansPatch("inlet", "patch", "fixedValue", "zeroGradient",
                           physics::BoundaryConditionType::VelocityInlet, {{1.0, 0.0, 0.0}});
        configureRansPatch("outlet", "patch", "pressureInletOutletVelocity", "fixedValue",
                           physics::BoundaryConditionType::PressureOutlet, {{0.0, 0.0, 0.0}});
        configureRansPatch("walls_top", "wall", "slip", "zeroGradient",
                           physics::BoundaryConditionType::ZeroGradient, {{0.0, 0.0, 0.0}});
        configureRansPatch("walls_bottom", "wall", "noSlip", "zeroGradient",
                           physics::BoundaryConditionType::NoSlipWall, {{0.0, 0.0, 0.0}});
        check(openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, ransFields).empty(),
              "accept RANS configuration with inlet/outlet and slip/no-slip wall distinctions");
        (void)generator.generate(meshData, ransFields);
        const auto ransK = read(ransFields.targetDirectory / "0/k");
        const auto ransEpsilon = read(ransFields.targetDirectory / "0/epsilon");
        const auto ransNut = read(ransFields.targetDirectory / "0/nut");
        check(ransK.find("walls_top\n    {\n        type            zeroGradient;") != std::string::npos
              && ransNut.find("walls_top\n    {\n        type            calculated;") != std::string::npos,
              "write physically appropriate slip-wall turbulence boundaries instead of no-slip wall functions");
        check(ransK.find("walls_bottom\n    {\n        type            kqRWallFunction;") != std::string::npos
              && ransEpsilon.find("walls_bottom\n    {\n        type            epsilonWallFunction;") != std::string::npos,
              "retain wall functions for the stationary no-slip RANS wall");

        auto wedgeRansFields = makeConfiguration(meshData, temporary / "wedge-rans-field-boundaries");
        wedgeRansFields.engineeringModel.turbulenceModel = openfoam::TurbulenceModel::KEpsilon;
        for (auto& patch : wedgeRansFields.engineeringModel.boundaryConditions) {
            if (patch.name == "inlet") {
                patch.meshPatchType = "patch";
                patch.velocityCondition = "fixedValue";
                patch.pressureCondition = "zeroGradient";
                patch.type = physics::BoundaryConditionType::VelocityInlet;
                patch.velocity = {{1.0, 0.0, 0.0}};
            } else if (patch.name == "outlet") {
                patch.meshPatchType = "patch";
                patch.velocityCondition = "pressureInletOutletVelocity";
                patch.pressureCondition = "fixedValue";
                patch.type = physics::BoundaryConditionType::PressureOutlet;
            } else {
                patch.meshPatchType = "wedge";
                patch.velocityCondition = "wedge";
                patch.pressureCondition = "wedge";
            }
        }
        check(openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, wedgeRansFields).empty(),
              "accept RANS with paired wedge patches and a valid inlet/outlet pair");
        (void)generator.generate(meshData, wedgeRansFields);
        const auto wedgeK = read(wedgeRansFields.targetDirectory / "0/k");
        const auto wedgeNut = read(wedgeRansFields.targetDirectory / "0/nut");
        check(wedgeK.find("walls_top\n    {\n        type            wedge;") != std::string::npos
              && wedgeNut.find("walls_bottom\n    {\n        type            wedge;") != std::string::npos
              && wedgeK.find("type            wedge;\n        value") == std::string::npos,
              "write geometric wedge constraints consistently to RANS scalar fields without incompatible value entries");

        const auto conversionScript = read(laminarTarget / "system/cfdw-convert-gmsh-to-foam.sh");
        check(conversionScript.find("-format msh2 -setnumber Mesh.Binary 0 -o \"$converted_mesh\" -save") != std::string::npos
              && conversionScript.find("gmshToFoam \"$converted_mesh\"") != std::string::npos
              && conversionScript.find("foamDictionary") != std::string::npos
              && conversionScript.find("checkMesh -allTopology -allGeometry 2>&1") != std::string::npos
              && conversionScript.find("__CFDW_CHECKMESH_BEGIN__") != std::string::npos
              && conversionScript.find("__CFDW_CHECKMESH_END__") != std::string::npos,
              "stage the original MSH as ASCII MSH 2.2, map patches and delimit comprehensive checkMesh output");
        check(conversionScript.find("system/cfdw-patch-types.tsv") != std::string::npos
              && conversionScript.find("system/cfdw-cell-zones.tsv") != std::string::npos
              && conversionScript.find("^\\$PhysicalNames$") != std::string::npos,
              "verify that physical patch and cell-zone names survive MSH format conversion");
        const std::string polyReadback =
            "actual_poly_type=$(foamDictionary -entry \"$patch_type_entry\" -value constant/polyMesh/boundary)";
        const std::string physicalReadback =
            "actual_physical_type=$(foamDictionary -entry \"$patch_physical_type_entry\" -value constant/polyMesh/boundary)";
        check(conversionScript.find(polyReadback) != std::string::npos
              && conversionScript.find(physicalReadback) != std::string::npos
              && conversionScript.find("actual_poly_type=$(foamDictionary -entry \"$patch_type_entry\" constant/polyMesh/boundary)") == std::string::npos
              && conversionScript.find("actual_physical_type=$(foamDictionary -entry \"$patch_physical_type_entry\" constant/polyMesh/boundary)") == std::string::npos,
              "generate both patch-type readbacks with foamDictionary -value, never formatted dictionary output");

        // Model an older case whose helper was generated by an earlier build.
        // Rebuilding the application cannot update a case-local shell script;
        // the conversion entry point must refresh only this helper before use.
        auto staleConversionScript = conversionScript;
        const bool stalePolyReplaced = replaceFirst(staleConversionScript,
            "foamDictionary -entry \"$patch_type_entry\" -value constant/polyMesh/boundary",
            "foamDictionary -entry \"$patch_type_entry\" constant/polyMesh/boundary");
        const bool stalePhysicalReplaced = replaceFirst(staleConversionScript,
            "foamDictionary -entry \"$patch_physical_type_entry\" -value constant/polyMesh/boundary",
            "foamDictionary -entry \"$patch_physical_type_entry\" constant/polyMesh/boundary");
        check(stalePolyReplaced && stalePhysicalReplaced,
              "construct a regression fixture containing the previously deployed stale readback commands");
        write(laminarTarget / "system/cfdw-convert-gmsh-to-foam.sh", staleConversionScript);
        const auto controlBeforeRefresh = read(laminarTarget / "system/controlDict");
        const auto sourceMeshBeforeRefresh = read(laminarTarget / "constant/geometry/source.msh");
        bool refreshedExistingCase = true;
        try {
            openfoam::ThreeDCaseGenerator::refreshConversionScript(laminarTarget);
        } catch (const std::exception& error) {
            refreshedExistingCase = false;
            std::cerr << "Unexpected existing-case conversion helper refresh error: " << error.what() << '\n';
        }
        const auto refreshedConversionScript = read(laminarTarget / "system/cfdw-convert-gmsh-to-foam.sh");
        check(refreshedExistingCase
              && refreshedConversionScript.find(polyReadback) != std::string::npos
              && refreshedConversionScript.find(physicalReadback) != std::string::npos,
              "refresh an already-generated M5 case helper to the current -value implementation before conversion");
        check(read(laminarTarget / "system/controlDict") == controlBeforeRefresh
              && read(laminarTarget / "constant/geometry/source.msh") == sourceMeshBeforeRefresh,
              "refreshing a stale conversion helper leaves all other generated case files unchanged");
        const auto nonM5Target = temporary / "not-an-m5-case";
        fs::create_directories(nonM5Target / "system");
        write(nonM5Target / ".cfdworkbench-generated", "generator=Other\n");
        write(nonM5Target / "system/cfdw-convert-gmsh-to-foam.sh", "do-not-overwrite\n");
        bool rejectedNonM5Target = false;
        try {
            openfoam::ThreeDCaseGenerator::refreshConversionScript(nonM5Target);
        } catch (const openfoam::ThreeDCaseGenerationError&) {
            rejectedNonM5Target = true;
        }
        check(rejectedNonM5Target
              && read(nonM5Target / "system/cfdw-convert-gmsh-to-foam.sh") == "do-not-overwrite\n",
              "refuse to refresh a non-M5 folder or overwrite its unrelated helper");
        check(conversionScript.find("backup=\"$case_root/constant/polyMesh.cfdw-backup\"") != std::string::npos
              && conversionScript.find("mktemp -d /tmp/cfdw-m5-convert.XXXXXX") != std::string::npos
              && conversionScript.find("deployment_started=1") != std::string::npos
              && conversionScript.find("rm -rf -- \"$poly_mesh\"") != std::string::npos,
              "run conversion in a space-free WSL staging directory and transactionally restore the previous polyMesh on failure");
        const auto checkMeshScript = read(laminarTarget / "system/cfdw-check-mesh.sh");
        check(checkMeshScript.find("mktemp -d /tmp/cfdw-m5-checkmesh.XXXXXX") != std::string::npos
              && checkMeshScript.find("checkMesh -allTopology -allGeometry") != std::string::npos,
              "generate a standalone space-safe checkMesh helper for already converted M5 cases");
        check(!fs::exists(laminarTarget / "system/cfdw-convert-msh22.geo"),
              "use Gmsh's format-export command rather than an unnecessary .geo merge wrapper");
        if (std::system("bash -c 'exit 0' >/dev/null 2>&1") == 0) {
            const std::string syntaxCommand = "bash -n \"" + (laminarTarget / "system/cfdw-convert-gmsh-to-foam.sh").string() + "\" && bash -n \"" + (laminarTarget / "system/cfdw-check-mesh.sh").string() + "\"";
            check(std::system(syntaxCommand.c_str()) == 0,
                  "generated Foundation 14 conversion and direct checkMesh helpers pass bash -n syntax validation");
        }
#ifndef _WIN32
        // Exercise the conversion helper's control flow with stub executables.
        // This validates quoting, manifests, process order and polyMesh rollback;
        // it is not represented as an actual Gmsh/OpenFOAM conversion.
        const auto mockBin = temporary / "mock-bin";
        fs::create_directories(mockBin);
        write(mockBin / "gmsh", R"mock(#!/usr/bin/env bash
set -euo pipefail
input="$1"
shift
output=""
while (($#)); do
  if [[ "$1" == "-o" ]]; then output="$2"; shift 2; else shift; fi
done
[[ -n "$output" ]]
cp -- "$input" "$output"
)mock");
        write(mockBin / "gmshToFoam", R"mock(#!/usr/bin/env bash
set -euo pipefail
mkdir -p constant/polyMesh
for item in points faces owner neighbour cellZones; do
  printf 'mock %s\n' "$item" > "constant/polyMesh/$item"
done
cat > constant/polyMesh/boundary <<'EOF'
FoamFile { class polyBoundaryMesh; object boundary; }
4
(
inlet
{
    type patch;
    physicalType patch;
    nFaces 1;
    startFace 0;
}
outlet
{
    type patch;
    physicalType patch;
    nFaces 1;
    startFace 1;
}
walls_top
{
    type patch;
    physicalType patch;
    nFaces 1;
    startFace 2;
}
walls_bottom
{
    type patch;
    physicalType patch;
    nFaces 1;
    startFace 3;
}
)
EOF
)mock");
        write(mockBin / "foamDictionary", R"mock(#!/usr/bin/env bash
set -euo pipefail
entry=""; set_value=""; file=""
while (($#)); do
  case "$1" in
    -entry) entry="$2"; shift 2 ;;
    -set) set_value="$2"; shift 2 ;;
    *) file="$1"; shift ;;
  esac
done
IFS=/ read -r list_entry patch_name field_name <<< "$entry"
[[ "$list_entry" == "entry0" && -n "$patch_name" && -n "$field_name" && -f "$file" ]]
tmp=$(mktemp)
value_file=$(mktemp)
awk -v patch="$patch_name" -v key="$field_name" -v replacement="$set_value" -v value_file="$value_file" '
  $1 == patch { in_patch=1 }
  in_patch && $1 == key {
    found=1
    current=$2; sub(/;.*/, "", current)
    if (replacement != "") { print "    " key " " replacement ";"; next }
  }
  in_patch && $1 == "}" { in_patch=0 }
  { print }
  END {
    if (!found) exit 4
    if (replacement == "") print current > value_file
  }
' "$file" > "$tmp"
if [[ -n "$set_value" ]]; then
  mv -- "$tmp" "$file"
  rm -f -- "$value_file"
else
  cat "$value_file"
  rm -f -- "$tmp" "$value_file"
fi
)mock");
        write(mockBin / "checkMesh", R"mock(#!/usr/bin/env bash
set -euo pipefail
if [[ "${CFDW_CHECKMESH_FAIL:-0}" == "1" ]]; then exit 42; fi
exit 0
)mock");
        for (const auto& tool : {"gmsh", "gmshToFoam", "foamDictionary", "checkMesh"}) {
            fs::permissions(mockBin / tool, fs::perms::owner_exec | fs::perms::owner_read | fs::perms::owner_write,
                            fs::perm_options::add);
        }
        const auto quote = [](const fs::path& path) { return std::string("\"") + path.string() + "\""; };
        const std::string successCommand = "cd " + quote(laminarTarget)
            + " && PATH=" + quote(mockBin.string() + ":$PATH")
            + " bash system/cfdw-convert-gmsh-to-foam.sh";
        const int conversionSuccess = std::system(successCommand.c_str());
        check(conversionSuccess == 0
              && fs::is_regular_file(laminarTarget / "constant/polyMesh/cellZones"),
              "conversion helper completes with mocked Gmsh/OpenFOAM tools and creates polyMesh/cellZones");
        write(laminarTarget / "constant/polyMesh/original-preserved.txt", "previous accepted mesh\n");
        const std::string rollbackCommand = "cd " + quote(laminarTarget)
            + " && CFDW_CHECKMESH_FAIL=1 PATH=" + quote(mockBin.string() + ":$PATH")
            + " bash system/cfdw-convert-gmsh-to-foam.sh";
        const int conversionFailure = std::system(rollbackCommand.c_str());
        check(conversionFailure != 0
              && read(laminarTarget / "constant/polyMesh/original-preserved.txt") == "previous accepted mesh\n"
              && !fs::exists(laminarTarget / "constant/polyMesh.cfdw-backup"),
              "failed checkMesh restores the previous polyMesh and removes the temporary backup");
#endif


        auto kepsilon = makeConfiguration(meshData, temporary / "kepsilon");
        kepsilon.engineeringModel.turbulenceModel = openfoam::TurbulenceModel::KEpsilon;
        const auto kResult = generator.generate(meshData, kepsilon);
        check(kResult.turbulenceValues.k > 0.0 && kResult.turbulenceValues.epsilon > 0.0,
              "derive positive k and epsilon initial values from inlet speed, intensity and length scale");
        check(read(kepsilon.targetDirectory / "constant/momentumTransport").find("model           kEpsilon;") != std::string::npos,
              "write Foundation 14 kEpsilon RAS model selection");
        check(read(kepsilon.targetDirectory / "constant/momentumTransport").find("viscosityModel  Newtonian;") != std::string::npos
              && read(kepsilon.targetDirectory / "constant/physicalProperties").find("nu              1e-06;") != std::string::npos
              && read(kepsilon.targetDirectory / "constant/physicalProperties").find("rho             1000") != std::string::npos,
              "use Foundation 14 Newtonian RAS declaration and write nu plus rho to physicalProperties");
        check(fs::is_regular_file(kepsilon.targetDirectory / "0/k")
              && fs::is_regular_file(kepsilon.targetDirectory / "0/epsilon")
              && fs::is_regular_file(kepsilon.targetDirectory / "0/nut"),
              "generate k-epsilon turbulence fields");
        check(read(kepsilon.targetDirectory / "0/k").find("kqRWallFunction") != std::string::npos
              && read(kepsilon.targetDirectory / "0/epsilon").find("epsilonWallFunction") != std::string::npos
              && read(kepsilon.targetDirectory / "0/nut").find("nutkWallFunction") != std::string::npos,
              "use wall-function boundary fields on patches whose polyPatch type is wall");
        check(openfoam::ThreeDCaseGenerator::validateGeneratedCase(kepsilon.targetDirectory).empty(),
              "structurally validate the complete k-epsilon case");

        auto sst = makeConfiguration(meshData, temporary / "sst");
        sst.engineeringModel.turbulenceModel = openfoam::TurbulenceModel::KOmegaSST;
        const auto sstResult = generator.generate(meshData, sst);
        check(sstResult.filesWritten.size() > 0, "generate a complete k-omega SST case");
        check(read(sst.targetDirectory / "constant/momentumTransport").find("model           kOmegaSST;") != std::string::npos,
              "write Foundation 14 kOmegaSST RAS model selection");
        check(fs::is_regular_file(sst.targetDirectory / "0/k")
              && fs::is_regular_file(sst.targetDirectory / "0/omega")
              && !fs::exists(sst.targetDirectory / "0/epsilon"),
              "generate k-omega SST fields without an epsilon field");

        auto kOmega = makeConfiguration(meshData, temporary / "komega");
        kOmega.engineeringModel.turbulenceModel = openfoam::TurbulenceModel::KOmega;
        const auto kOmegaResult = generator.generate(meshData, kOmega);
        check(kOmegaResult.turbulenceValues.k > 0.0 && kOmegaResult.turbulenceValues.omega > 0.0,
              "derive positive standard k-omega fields");
        check(read(kOmega.targetDirectory / "constant/momentumTransport").find("model           kOmega;") != std::string::npos,
              "write Foundation 14 standard kOmega RAS model selection");
        check(fs::is_regular_file(kOmega.targetDirectory / "0/k")
              && fs::is_regular_file(kOmega.targetDirectory / "0/omega")
              && !fs::exists(kOmega.targetDirectory / "0/epsilon"),
              "generate standard k-omega fields without epsilon");
        check(openfoam::ThreeDCaseGenerator::validateGeneratedCase(kOmega.targetDirectory).empty(),
              "structurally validate the complete standard k-omega case");

        auto kOmegaSpalding = makeConfiguration(meshData, temporary / "komega_spalding");
        kOmegaSpalding.engineeringModel.turbulenceModel = openfoam::TurbulenceModel::KOmegaSST;
        kOmegaSpalding.engineeringModel.turbulenceWallTreatment = openfoam::TurbulenceWallTreatment::ContinuousSpalding;
        const auto kOmegaSpaldingResult = generator.generate(meshData, kOmegaSpalding);
        const auto spaldingNut = read(kOmegaSpalding.targetDirectory / "0/nut");
        check(!kOmegaSpaldingResult.filesWritten.empty()
              && spaldingNut.find("nutUSpaldingWallFunction") != std::string::npos
              && spaldingNut.find("nutkWallFunction") == std::string::npos,
              "generate the selected continuous Spalding nut wall function for k-omega SST");
        check(openfoam::ThreeDCaseGenerator::validateGeneratedCase(kOmegaSpalding.targetDirectory).empty(),
              "structurally validate the k-omega SST Spalding-wall-function case");

        for (const auto& entry : std::vector<std::pair<openfoam::TurbulenceModel, std::string>>{
                 {openfoam::TurbulenceModel::RNGkEpsilon, "RNGkEpsilon"},
                 {openfoam::TurbulenceModel::RealizableKE, "realizableKE"}}) {
            auto caseConfig = makeConfiguration(meshData, temporary / ("ras_" + entry.second));
            caseConfig.engineeringModel.turbulenceModel = entry.first;
            const auto generated = generator.generate(meshData, caseConfig);
            const auto momentum = read(caseConfig.targetDirectory / "constant/momentumTransport");
            const auto schemes = read(caseConfig.targetDirectory / "system/fvSchemes");
            const auto solution = read(caseConfig.targetDirectory / "system/fvSolution");
            check(!generated.filesWritten.empty()
                  && momentum.find("model           " + entry.second + ";") != std::string::npos
                  && fs::is_regular_file(caseConfig.targetDirectory / "0/k")
                  && fs::is_regular_file(caseConfig.targetDirectory / "0/epsilon")
                  && !fs::exists(caseConfig.targetDirectory / "0/omega")
                  && schemes.find("div(phi,epsilon)") != std::string::npos
                  && schemes.find("div(phi,omega)") == std::string::npos
                  && solution.find("U|k|epsilon") != std::string::npos,
                  "generate complete k-epsilon-family model fields and solver contracts for " + entry.second);
            check(openfoam::ThreeDCaseGenerator::validateGeneratedCase(caseConfig.targetDirectory).empty(),
                  "validate generated " + entry.second + " case");
        }
        for (const auto& entry : std::vector<std::pair<openfoam::TurbulenceModel, std::string>>{
                 {openfoam::TurbulenceModel::KOmega2006, "kOmega2006"},
                 {openfoam::TurbulenceModel::KOmegaSSTSAS, "kOmegaSSTSAS"}}) {
            auto caseConfig = makeConfiguration(meshData, temporary / ("ras_" + entry.second));
            caseConfig.engineeringModel.turbulenceModel = entry.first;
            const auto generated = generator.generate(meshData, caseConfig);
            const auto momentum = read(caseConfig.targetDirectory / "constant/momentumTransport");
            const auto schemes = read(caseConfig.targetDirectory / "system/fvSchemes");
            const auto solution = read(caseConfig.targetDirectory / "system/fvSolution");
            check(!generated.filesWritten.empty()
                  && momentum.find("model           " + entry.second + ";") != std::string::npos
                  && fs::is_regular_file(caseConfig.targetDirectory / "0/k")
                  && fs::is_regular_file(caseConfig.targetDirectory / "0/omega")
                  && !fs::exists(caseConfig.targetDirectory / "0/epsilon")
                  && schemes.find("div(phi,omega)") != std::string::npos
                  && solution.find("U|k|omega") != std::string::npos,
                  "generate complete k-omega-family model fields and solver contracts for " + entry.second);
            check(openfoam::ThreeDCaseGenerator::validateGeneratedCase(caseConfig.targetDirectory).empty(),
                  "validate generated " + entry.second + " case");
        }

        auto spalart = makeConfiguration(meshData, temporary / "ras_SpalartAllmaras");
        spalart.engineeringModel.turbulenceModel = openfoam::TurbulenceModel::SpalartAllmaras;
        const auto spalartResult = generator.generate(meshData, spalart);
        const auto spalartMomentum = read(spalart.targetDirectory / "constant/momentumTransport");
        const auto spalartSchemes = read(spalart.targetDirectory / "system/fvSchemes");
        const auto spalartSolution = read(spalart.targetDirectory / "system/fvSolution");
        const auto spalartNut = read(spalart.targetDirectory / "0/nut");
        check(!spalartResult.filesWritten.empty()
              && spalartMomentum.find("model           SpalartAllmaras;") != std::string::npos
              && fs::is_regular_file(spalart.targetDirectory / "0/nuTilda")
              && fs::is_regular_file(spalart.targetDirectory / "0/nut")
              && !fs::exists(spalart.targetDirectory / "0/k")
              && spalartSchemes.find("div(phi,nuTilda)") != std::string::npos
              && spalartSolution.find("U|nuTilda") != std::string::npos
              && spalartNut.find("type            calculated;") != std::string::npos
              && spalartNut.find("nutkWallFunction") == std::string::npos,
              "generate Spalart-Allmaras model with nuTilda, calculated nut wall treatment, schemes and solver controls");
        check(openfoam::ThreeDCaseGenerator::validateGeneratedCase(spalart.targetDirectory).empty(),
              "validate complete Spalart-Allmaras Foundation 14 case structure");

        auto lesKEqn = makeConfiguration(meshData, temporary / "les_keqn");
        lesKEqn.engineeringModel.turbulenceModel = openfoam::TurbulenceModel::LESkEqn;
        const auto lesKEqnResult = generator.generate(meshData, lesKEqn);
        const auto lesKEqnMomentum = read(lesKEqn.targetDirectory / "constant/momentumTransport");
        const auto lesKEqnSchemes = read(lesKEqn.targetDirectory / "system/fvSchemes");
        const auto lesKEqnSolution = read(lesKEqn.targetDirectory / "system/fvSolution");
        check(!lesKEqnResult.filesWritten.empty()
              && lesKEqnMomentum.find("simulationType  LES;") != std::string::npos
              && lesKEqnMomentum.find("model           kEqn;") != std::string::npos
              && fs::is_regular_file(lesKEqn.targetDirectory / "0/k")
              && fs::is_regular_file(lesKEqn.targetDirectory / "0/nut")
              && lesKEqnSchemes.find("div(phi,k)") != std::string::npos
              && lesKEqnSchemes.find("div(phi,omega)") == std::string::npos
              && lesKEqnSolution.find("U|k") != std::string::npos,
              "generate LES kEqn with its own transported k field, schemes and matrix solver selection");

        auto wale = makeConfiguration(meshData, temporary / "les_wale");
        wale.engineeringModel.turbulenceModel = openfoam::TurbulenceModel::LESWALE;
        const auto waleResult = generator.generate(meshData, wale);
        const auto waleMomentum = read(wale.targetDirectory / "constant/momentumTransport");
        const auto waleSchemes = read(wale.targetDirectory / "system/fvSchemes");
        const auto waleSolution = read(wale.targetDirectory / "system/fvSolution");
        check(!waleResult.filesWritten.empty()
              && waleMomentum.find("simulationType  LES;") != std::string::npos
              && waleMomentum.find("model           WALE;") != std::string::npos
              && waleMomentum.find("delta           cubeRootVol;") != std::string::npos,
              "generate Foundation 14 LES/WALE momentumTransport with its required delta model");
        check(fs::is_regular_file(wale.targetDirectory / "0/nut")
              && !fs::exists(wale.targetDirectory / "0/k")
              && !fs::exists(wale.targetDirectory / "0/epsilon")
              && !fs::exists(wale.targetDirectory / "0/omega"),
              "generate LES effective viscosity without unrelated RAS transport fields");
        check(waleSchemes.find("div(phi,k)") == std::string::npos
              && waleSchemes.find("div(phi,omega)") == std::string::npos
              && waleSolution.find("U|k|omega") == std::string::npos,
              "LES/WALE case excludes RAS-only transported field schemes and linear solver controls");
        check(openfoam::ThreeDCaseGenerator::validateGeneratedCase(wale.targetDirectory).empty(),
              "structurally validate Foundation 14 LES/WALE case");

        auto smagorinsky = makeConfiguration(meshData, temporary / "les_smagorinsky");
        smagorinsky.engineeringModel.turbulenceModel = openfoam::TurbulenceModel::LESSmagorinsky;
        const auto smagorinskyResult = generator.generate(meshData, smagorinsky);
        check(!smagorinskyResult.filesWritten.empty()
              && read(smagorinsky.targetDirectory / "constant/momentumTransport").find("model           Smagorinsky;") != std::string::npos
              && openfoam::ThreeDCaseGenerator::validateGeneratedCase(smagorinsky.targetDirectory).empty(),
              "generate and validate Foundation 14 LES/Smagorinsky case");

        auto transient = makeConfiguration(meshData, temporary / "transient");
        transient.timeMode = openfoam::CaseTimeMode::Transient;
        transient.endTime = 2.5;
        transient.deltaT = 0.002;
        transient.writeInterval = 25;
        transient.nCorrectors = 3;
        const auto transientResult = generator.generate(meshData, transient);
        check(transientResult.filesWritten.size() > 0, "generate a complete transient laminar case");
        check(read(transient.targetDirectory / "system/fvSchemes").find("default         Euler;") != std::string::npos,
              "transient case uses Euler time discretisation");
        check(read(transient.targetDirectory / "system/fvSolution").find("PIMPLE") != std::string::npos
              && read(transient.targetDirectory / "system/fvSolution").find("nCorrectors 3;") != std::string::npos,
              "transient case uses PIMPLE with configured corrector count");
        check(read(transient.targetDirectory / "system/fvSolution").find("SIMPLE") == std::string::npos,
              "transient case does not contain a steady SIMPLE algorithm block");
        auto pisoStyle = transient;
        pisoStyle.targetDirectory = temporary / "transient_piso_style";
        pisoStyle.pressureVelocityCoupling = openfoam::PressureVelocityCoupling::PISO;
        const auto pisoResult = generator.generate(meshData, pisoStyle);
        const auto pisoSolution = read(pisoStyle.targetDirectory / "system/fvSolution");
        check(!pisoResult.filesWritten.empty()
              && pisoSolution.find("PIMPLE") != std::string::npos
              && pisoSolution.find("nOuterCorrectors 1;") != std::string::npos
              && pisoSolution.find("PISO\n{") == std::string::npos,
              "PISO-style transient mode maps to Foundation 14 PIMPLE with exactly one outer corrector");

        auto pimpleConfigured = transient;
        pimpleConfigured.targetDirectory = temporary / "transient_pimple_configured";
        pimpleConfigured.pressureVelocityCoupling = openfoam::PressureVelocityCoupling::PIMPLE;
        pimpleConfigured.nOuterCorrectors = 4;
        const auto pimpleResult = generator.generate(meshData, pimpleConfigured);
        check(!pimpleResult.filesWritten.empty()
              && read(pimpleConfigured.targetDirectory / "system/fvSolution").find("nOuterCorrectors 4;") != std::string::npos,
              "PIMPLE exposes and writes its configured outer-corrector count independently of pressure correctors");

        auto invalidSteadyPiso = makeConfiguration(meshData, temporary / "invalid_steady_piso");
        invalidSteadyPiso.pressureVelocityCoupling = openfoam::PressureVelocityCoupling::PISO;
        check(!openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, invalidSteadyPiso).empty(),
              "reject unsupported steady plus PISO algorithm combinations before writing a case");
        auto invalidTransientSimple = transient;
        invalidTransientSimple.pressureVelocityCoupling = openfoam::PressureVelocityCoupling::SIMPLE;
        check(!openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, invalidTransientSimple).empty(),
              "reject unsupported transient plus SIMPLE algorithm combinations before writing a case");
        const auto transientSolution = read(transient.targetDirectory / "system/fvSolution");
        check(transientSolution.find("UFinal") != std::string::npos
              && transientSolution.find("UFinal\"\n    {\n        $U;\n        relTol          0;") != std::string::npos,
              "transient PIMPLE case writes Foundation 14 UFinal solver inheritance with relTol 0");
        const auto steadySolution = read(laminarTarget / "system/fvSolution");
        check(steadySolution.find("UFinal") == std::string::npos,
              "steady SIMPLE case does not receive transient-only UFinal entry");

        auto transientKepsilon = makeConfiguration(meshData, temporary / "transient_kepsilon");
        transientKepsilon.timeMode = openfoam::CaseTimeMode::Transient;
        transientKepsilon.engineeringModel.turbulenceModel = openfoam::TurbulenceModel::KEpsilon;
        const auto transientKepsilonResult = generator.generate(meshData, transientKepsilon);
        check(!transientKepsilonResult.filesWritten.empty(), "generate transient k-epsilon case");
        const auto transientKepsilonSolution = read(transientKepsilon.targetDirectory / "system/fvSolution");
        check(transientKepsilonSolution.find("(U|k|epsilon)Final") != std::string::npos,
              "transient RAS case writes a final solver pattern for velocity and transported turbulence fields");
        auto ransSchemes = transientKepsilon;
        ransSchemes.targetDirectory = temporary / "rans_schemes";
        ransSchemes.turbulenceConvectionScheme = "Gauss vanLeer";
        ransSchemes.wallDistanceMethod = "Poisson";
        const auto ransSchemesResult = generator.generate(meshData, ransSchemes);
        check(!ransSchemesResult.filesWritten.empty(), "generate RANS case with selected scalar convection and wall-distance methods");
        const auto ransFvSchemes = read(ransSchemes.targetDirectory / "system/fvSchemes");
        check(ransFvSchemes.find("div(phi,k)      Gauss vanLeer;") != std::string::npos
              && ransFvSchemes.find("div(phi,epsilon) Gauss vanLeer;") != std::string::npos
              && ransFvSchemes.find("method          Poisson;") != std::string::npos,
              "write scalar turbulence convection and wall-distance selections independently from vector momentum convection");

        auto higherOrder = makeConfiguration(meshData, temporary / "higher_order");
        higherOrder.timeMode = openfoam::CaseTimeMode::Transient;
        higherOrder.ddtScheme = "backward";
        higherOrder.gradientScheme = "leastSquares";
        higherOrder.convectionScheme = "Gauss linearUpwindV grad(U)";
        higherOrder.turbulenceConvectionScheme = "Gauss vanLeer";
        higherOrder.wallDistanceMethod = "Poisson";
        higherOrder.laplacianScheme = "Gauss linear limited corrected 0.33";
        higherOrder.interpolationScheme = "cubic";
        higherOrder.surfaceNormalGradientScheme = "limited corrected 0.5";
        const auto higherOrderResult = generator.generate(meshData, higherOrder);
        check(!higherOrderResult.filesWritten.empty(), "generate 3D case with selectable higher-order schemes");
        const auto higherOrderSchemes = read(higherOrder.targetDirectory / "system/fvSchemes");
        check(higherOrderSchemes.find("default         backward;") != std::string::npos
              && higherOrderSchemes.find("default         leastSquares;") != std::string::npos
              && higherOrderSchemes.find("div(phi,U)      Gauss linearUpwindV grad(U);") != std::string::npos
              && higherOrderSchemes.find("default         cubic;") != std::string::npos
              && higherOrderSchemes.find("limited corrected 0.5") != std::string::npos,
              "write independent transient and spatial high-order scheme selections in 3D fvSchemes");

        auto badSignature = laminar;
        badSignature.engineeringModel.meshSignature = "stale-signature";
        check(!openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, badSignature).empty(),
              "reject an M4 model bound to a different mesh signature");
        auto badTime = laminar;
        badTime.deltaT = 0.0;
        check(!openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, badTime).empty(),
              "reject non-positive time step");
        auto incompatibleSteadyTime = laminar;
        incompatibleSteadyTime.ddtScheme = "backward";
        check(!openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, incompatibleSteadyTime).empty(),
              "reject backward time integration paired with steady SIMPLE");
        auto incompatibleTransientTime = transient;
        incompatibleTransientTime.ddtScheme = "steadyState";
        check(!openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, incompatibleTransientTime).empty(),
              "reject steadyState paired with transient PIMPLE");
        auto badName = laminar;
        badName.caseName = "../unsafe";
        check(!openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, badName).empty(),
              "reject path traversal in case names");
        auto wrongMesh = meshData;
        wrongMesh.topological_dimension = 2;
        check(!openfoam::ThreeDCaseGenerator::validateConfiguration(wrongMesh, laminar).empty(),
              "reject 2D meshes from the imported-mesh 3D case generator");
        auto badPatch = laminar;
        badPatch.engineeringModel.boundaryConditions.front().name = "bad patch name";
        check(!openfoam::ThreeDCaseGenerator::validateConfiguration(meshData, badPatch).empty(),
              "reject patch names that cannot map safely to OpenFOAM dictionary words");

        const auto unmanaged = temporary / "unmanaged";
        fs::create_directories(unmanaged);
        write(unmanaged / "keep.txt", "user data\n");
        auto unsafeTarget = makeConfiguration(meshData, unmanaged);
        bool unmanagedRejected = false;
        try { (void)generator.generate(meshData, unsafeTarget); }
        catch (const openfoam::ThreeDCaseGenerationError&) { unmanagedRejected = true; }
        check(unmanagedRejected && read(unmanaged / "keep.txt") == "user data\n",
              "refuse to overwrite an unmanaged non-empty directory and preserve its user file");

        // An already generated M5 case can be refreshed transactionally. Native
        // user files, optional function include fragments, and mesh-dependent
        // results must survive when the mesh and physical-group contracts are
        // unchanged; generated managed dictionaries are refreshed from project
        // settings and an incompatible old polyMesh must never be retained.
        fs::create_directories(laminarTarget / "system/functions");
        write(laminarTarget / "system/functions/userResiduals", "userResiduals { type residuals; }\n");
        write(laminarTarget / "system/customNativeDictionary", "customNativeEntry 42;\n");
        write(laminarTarget / "0/alpha.water", "userPhaseFieldPlaceholder\n");
        fs::create_directories(laminarTarget / "0.10");
        write(laminarTarget / "0.10/U", "completed-time-field\n");
        fs::create_directories(laminarTarget / "postProcessing/forceCoeffs/0");
        write(laminarTarget / "postProcessing/forceCoeffs/0/forceCoeffs.dat", "0.10 1.2 0.03\n");
        write(laminarTarget / "constant/polyMesh/userMeshNote", "accepted mesh note\n");
        // Restore metadata after deliberate negative preflight tests above so
        // this regeneration models an unchanged mesh/physical patch contract.
        write(laminarTarget / "system/cfdw-patch-types.tsv", originalPatchTypesManifest);
        write(laminarTarget / "system/cfdw-cell-zones.tsv", originalCellZoneManifest);
        write(laminarTarget / "constant/polyMesh/cellZones", originalCellZonesFile);

        // An already generated M5 case can be replaced transactionally, while
        // an invalid new configuration must leave the prior accepted case intact.
        auto replacement = laminar;
        replacement.endTime = 777.0;
        const auto replacementResult = generator.generate(meshData, replacement);
        check(replacementResult.filesWritten.size() > 0, "regenerate the existing managed case");
        const auto acceptedControl = read(laminarTarget / "system/controlDict");
        check(acceptedControl.find("endTime         777;") != std::string::npos,
              "safely replace an existing, recognized complete M5 case");
        check(read(laminarTarget / "system/functions/userResiduals") == "userResiduals { type residuals; }\n"
              && read(laminarTarget / "system/customNativeDictionary") == "customNativeEntry 42;\n"
              && read(laminarTarget / "0/alpha.water") == "userPhaseFieldPlaceholder\n",
              "preserve non-colliding user-created native dictionaries, function include fragments and custom initial fields on case regeneration");
        check(read(laminarTarget / "0.10/U") == "completed-time-field\n"
              && read(laminarTarget / "postProcessing/forceCoeffs/0/forceCoeffs.dat") == "0.10 1.2 0.03\n"
              && read(laminarTarget / "constant/polyMesh/userMeshNote") == "accepted mesh note\n",
              "preserve time directories, monitoring output and converted polyMesh when mesh/patch/cell-zone contracts are unchanged");

        // A changed source mesh must invalidate the old polyMesh and mesh-bound
        // results, while still retaining non-colliding user dictionaries.
        const auto changedSourceMesh = temporary / "same_geometry_new_source.msh";
        fs::copy_file(fixture, changedSourceMesh, fs::copy_options::overwrite_existing);
        {
            std::ofstream append(changedSourceMesh, std::ios::binary | std::ios::app);
            append << "\n"; // MSH permits trailing whitespace; bytes differ from the previous source.
        }
        auto changedMeshConfiguration = replacement;
        changedMeshConfiguration.sourceMeshPath = changedSourceMesh;
        auto changedSourceMeshData = meshData;
        changedSourceMeshData.source_path = changedSourceMesh;
        const auto changedMeshResult = generator.generate(changedSourceMeshData, changedMeshConfiguration);
        check(!changedMeshResult.filesWritten.empty()
              && read(laminarTarget / "system/functions/userResiduals") == "userResiduals { type residuals; }\n"
              && read(laminarTarget / "system/customNativeDictionary") == "customNativeEntry 42;\n",
              "preserve user-authored dictionaries even when regenerating for a changed source mesh");
        check(!fs::exists(laminarTarget / "constant/polyMesh")
              && !fs::exists(laminarTarget / "0.10")
              && !fs::exists(laminarTarget / "postProcessing"),
              "invalidate old polyMesh, time directories and postProcessing when the source mesh changes");

        auto invalidReplacement = replacement;
        invalidReplacement.engineeringModel.meshSignature = "invalid-signature";
        bool replacementRejected = false;
        try { (void)generator.generate(meshData, invalidReplacement); }
        catch (const openfoam::ThreeDCaseGenerationError&) { replacementRejected = true; }
        check(replacementRejected && read(laminarTarget / "system/controlDict") == acceptedControl,
              "preserve the previous complete case when replacement validation fails");
        auto highOrderMesh = meshData;
        for (auto& element : highOrderMesh.elements) {
            if (element.dimension == 3) { element.gmsh_type = 11; break; }
        }
        check(!openfoam::ThreeDCaseGenerator::validateConfiguration(highOrderMesh, replacement).empty(),
              "reject unsupported high-order volume elements before Foundation 14 conversion");

        // The M5 conversion validator is exercised against a known one-cell
        // Foundation polyMesh fixture plus a synthetic physical cell-zone file.
        const auto convertedCase = temporary / "converted";
        fs::create_directories(convertedCase / "constant/polyMesh");
        const auto foamFixture = root / "tests/fixtures/openfoam_cube/constant/polyMesh";
        for (const auto& entry : fs::directory_iterator(foamFixture)) {
            if (entry.is_regular_file()) fs::copy_file(entry.path(), convertedCase / "constant/polyMesh" / entry.path().filename());
        }
        write(convertedCase / "constant/polyMesh/cellZones",
              "FoamFile { version 2.0; format ascii; class regIOobject; object cellZones; }\n"
              "1\n(\nfluid { type cellZone; cellLabels List<label> 1(0); }\n)\n");
        physics::EngineeringModelConfiguration convertedModel;
        convertedModel.cellZones.push_back({"fluid", 21, 1, physics::CellZoneRole::Fluid, "Water"});
        convertedModel.boundaryConditions.push_back({"walls", 11, 6, physics::BoundaryConditionType::NoSlipWall,
            {{0,0,0}}, 0, "wall", "noSlip", "zeroGradient"});

        auto wrongConvertedModel = convertedModel;
        wrongConvertedModel.boundaryConditions.front().meshPatchType = "symmetryPlane";
        check(!openfoam::ThreeDCaseGenerator::validateConvertedMesh(convertedCase, wrongConvertedModel).empty(),
              "reject a converted mesh whose patch type does not match the engineering model");
        wrongConvertedModel = convertedModel;
        wrongConvertedModel.cellZones.front().name = "missingFluid";
        check(!openfoam::ThreeDCaseGenerator::validateConvertedMesh(convertedCase, wrongConvertedModel).empty(),
              "reject a converted mesh missing the configured physical volume cellZone");

        const auto nativeConvertedCase = temporary / "native-converted-without-zones";
        fs::create_directories(nativeConvertedCase / "constant/polyMesh");
        for (const auto& entry : fs::directory_iterator(foamFixture)) {
            if (entry.is_regular_file()) fs::copy_file(entry.path(), nativeConvertedCase / "constant/polyMesh" / entry.path().filename());
        }
        physics::EngineeringModelConfiguration nativeConvertedModel;
        nativeConvertedModel.boundaryConditions.push_back({"walls", 0, 6, physics::BoundaryConditionType::NoSlipWall,
            {{0,0,0}}, 0, "wall", "noSlip", "fixedFluxPressure"});
        check(openfoam::ThreeDCaseGenerator::validateConvertedMesh(
                  nativeConvertedCase, nativeConvertedModel, false, false).empty(),
              "accept native ShipMesher polyMesh without synthetic Gmsh cellZones");
        check(!openfoam::ThreeDCaseGenerator::validateConvertedMesh(
                  nativeConvertedCase, nativeConvertedModel, false, true).empty(),
              "retain mandatory cellZones validation for Gmsh-converted meshes");

    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "UNCAUGHT: " << error.what() << '\n';
    }

    std::error_code cleanupError;
    fs::remove_all(temporary, cleanupError);
    if (failures != 0) {
        std::cerr << failures << " Milestone 5 contract check(s) failed.\n";
        return 1;
    }
    std::cout << checks << " Milestone 5 contract checks passed.\n";
    return 0;
}
