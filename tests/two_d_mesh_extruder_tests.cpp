#include "backends/openfoam/post_processing.h"
#include "backends/openfoam/three_d_case_generator.h"
#include "backends/openfoam/two_d_mesh_extruder.h"
#include "mesh/mesh_io.h"
#include "physics/engineering_model_setup.h"

#include <chrono>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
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
    std::ifstream input(path, std::ios::binary);
    if (!input) return {};
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
} // namespace

int main()
{
    namespace fs = std::filesystem;
    using namespace cfdworkbench;
    const fs::path root(CFDWORKBENCH_SOURCE_DIR);
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path work = fs::temp_directory_path() / ("cfdworkbench-2d-extrusion-test-" + std::to_string(stamp));

    try {
        const auto loaded = mesh::readGmsh(root / "tests/fixtures/gmsh22_square_2d_valid.msh");
        check(loaded.mesh.topological_dimension == 2 && loaded.mesh.cell_count == 2,
              "load the existing two-dimensional Gmsh fixture");
        check(loaded.mesh.boundary_patches.size() == 3,
              "read all physical curve boundary groups from the 2D fixture");

        auto model = physics::makeDefaultEngineeringModelConfiguration(loaded.mesh);
        check(model.cellZones.size() == 1 && model.cellZones.front().name == "fluid",
              "map the physical surface region to a fluid cell-zone assignment");
        check(physics::validateEngineeringModelConfiguration(loaded.mesh, model).empty(),
              "accept the planar 2D engineering model before case creation");

        auto nonPlanarVelocity = model;
        nonPlanarVelocity.initialVelocity[2] = 0.1;
        check(!physics::validateEngineeringModelConfiguration(loaded.mesh, nonPlanarVelocity).empty(),
              "reject an out-of-plane initial velocity for an XY-plane 2D model");

        fs::create_directories(work);
        const auto extrudedPath = work / "extruded.msh";
        const auto extrusion = openfoam::TwoDMeshExtruder::extrude(loaded.mesh, model, 0.001, extrudedPath);
        check(fs::is_regular_file(extrudedPath), "write the generated one-cell-thick MSH file");
        check(extrusion.extrudedMesh.topological_dimension == 3
              && extrusion.extrudedMesh.cell_count == loaded.mesh.cell_count,
              "convert the planar cells into one layer of 3D OpenFOAM cells");
        check(extrusion.extrudedEngineeringModel.boundaryConditions.size() == 4,
              "retain the three physical boundary curves and add frontAndBack");
        const auto frontBack = std::find_if(
            extrusion.extrudedEngineeringModel.boundaryConditions.begin(),
            extrusion.extrudedEngineeringModel.boundaryConditions.end(),
            [](const auto& patch) { return patch.name == "frontAndBack"; });
        check(frontBack != extrusion.extrudedEngineeringModel.boundaryConditions.end()
              && frontBack->meshPatchType == "empty"
              && frontBack->velocityCondition == "empty"
              && frontBack->pressureCondition == "empty",
              "configure frontAndBack as empty for the mesh, U and p fields");
        check(!extrusion.extrudedEngineeringModel.cellZones.empty()
              && extrusion.extrudedEngineeringModel.cellZones.front().materialName == model.materialName,
              "preserve the configured fluid material on the extruded volume cell zone");
        check(physics::validateEngineeringModelConfiguration(
                  extrusion.extrudedMesh, extrusion.extrudedEngineeringModel, true).empty(),
              "validate the extruded engineering model with its explicit empty-patch exception");

        openfoam::ThreeDCaseConfiguration configuration;
        configuration.caseName = "Imported2DTest";
        configuration.targetDirectory = work / "case";
        configuration.sourceMeshPath = extrudedPath;
        configuration.engineeringModel = extrusion.extrudedEngineeringModel;
        configuration.extrudedTwoDimensional = true;
        configuration.timeMode = openfoam::CaseTimeMode::Steady;
        configuration.endTime = 100;
        configuration.deltaT = 1;
        configuration.writeInterval = 10;
        const auto caseIssues = openfoam::ThreeDCaseGenerator::validateConfiguration(
            extrusion.extrudedMesh, configuration);
        check(caseIssues.empty(), "accept the imported 2D extrusion in the Foundation 14 case generator");
        const auto generated = openfoam::ThreeDCaseGenerator{}.generate(extrusion.extrudedMesh, configuration);
        check(openfoam::ThreeDCaseGenerator::validateGeneratedCase(generated.caseDirectory).empty(),
              "pass generated-case structural validation for the imported 2D case");
        const auto velocity = read(generated.caseDirectory / "0/U");
        const auto pressure = read(generated.caseDirectory / "0/p");
        check(velocity.find("frontAndBack\n    {\n        type            empty;") != std::string::npos,
              "write the OpenFOAM U field with frontAndBack empty");
        check(pressure.find("frontAndBack\n    {\n        type            empty;") != std::string::npos,
              "write the OpenFOAM p field with frontAndBack empty");
        const auto marker = read(generated.caseDirectory / ".cfdworkbench-generated");
        check(marker.find("template=importedMesh2DExtruded") != std::string::npos,
              "mark the generated project case as an imported 2D extrusion");

        openfoam::OpenFoamPostProcessingSetup monitors;
        monitors.fields = {"p", "U"};
        monitors.volume_statistics_enabled = false;
        monitors.force_patches = {"walls"};
        monitors.reference_density = 1000.0;
        monitors.reference_velocity = 0.01;
        monitors.reference_length = 0.2;
        monitors.reference_area = 0.0002; // D x span for this 2D extrusion.
        monitors.drag_direction = {{1.0, 0.0, 0.0}};
        monitors.lift_direction = {{0.0, 1.0, 0.0}};
        monitors.pitch_axis = {{0.0, 0.0, 1.0}};
        const auto monitorResult = openfoam::writeOpenFoamPostProcessingSetup(generated.caseDirectory, monitors);
        check(monitorResult.valid, "install the built-in forces and forceCoeffs function objects in the 2D case");
        const auto postDict = read(monitorResult.dictionary_file);
        check(postDict.find("type forces;") != std::string::npos,
              "write integrated force and moment reporting");
        check(postDict.find("type forceCoeffs;") != std::string::npos
              && postDict.find("dragDir (1 0 0);") != std::string::npos
              && postDict.find("liftDir (0 1 0);") != std::string::npos
              && postDict.find("pitchAxis (0 0 1);") != std::string::npos
              && postDict.find("Aref ") != std::string::npos,
              "write Cd/Cl/Cm coefficient references with the 2D plane's pitch axis and area");

        fs::remove_all(work);
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "UNEXPECTED EXCEPTION: " << error.what() << '\n';
        std::error_code ignored;
        fs::remove_all(work, ignored);
    }

    std::cout << "2D mesh extrusion and force-coefficient integration: "
              << (checks - failures) << '/' << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
