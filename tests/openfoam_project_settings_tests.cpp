#include "backends/openfoam/physics_configuration.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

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

void write(const std::filesystem::path& path, const std::string& contents)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << contents;
}

std::string read(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return {};
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}
} // namespace

int main()
{
    namespace fs = std::filesystem;
    using namespace cfdworkbench::core;
    using namespace cfdworkbench::openfoam;

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = fs::temp_directory_path() / ("cfdw-project-settings-" + std::to_string(stamp));
    const auto caseDir = root / "ShipCase";
    try {
        write(caseDir / "system/controlDict",
            "FoamFile { version 2.0; format ascii; class dictionary; object controlDict; }\n"
            "application foamRun;\nsolver incompressibleFluid;\n"
            "startFrom startTime; startTime 0; stopAt endTime; endTime 1; deltaT 1e-3;\n"
            "writeControl timeStep; writeInterval 10; purgeWrite 0;\n"
            "writeFormat ascii; writePrecision 8; writeCompression off;\n"
            "timeFormat general; timePrecision 6; runTimeModifiable true;\n");
        write(caseDir / "system/fvSchemes",
            "FoamFile { version 2.0; format ascii; class dictionary; object fvSchemes; }\n"
            "ddtSchemes { default steadyState; }\n"
            "d2dt2Schemes { default Euler; }\n"
            "gradSchemes { default Gauss linear; }\n"
            "divSchemes { default none; div(phi,U) Gauss upwind; div(phi,k) Gauss upwind; }\n"
            "laplacianSchemes { default Gauss linear corrected; }\n"
            "interpolationSchemes { default linear; }\n"
            "snGradSchemes { default corrected; }\n"
            "wallDist { method meshWave; }\n");
        write(caseDir / "system/fvSolution",
            "FoamFile { version 2.0; format ascii; class dictionary; object fvSolution; }\n"
            "solvers { p { solver PCG; preconditioner DIC; tolerance 1e-6; relTol 0.1; maxIter 100; } "
            "U { solver smoothSolver; smoother symGaussSeidel; tolerance 1e-6; relTol 0.2; maxIter 100; } }\n"
            "SIMPLE { nNonOrthogonalCorrectors 0; residualControl { p 1e-3; U 1e-3; } }\n"
            "relaxationFactors { fields { p 0.3; } equations { U 0.7; } }\n");

        ProjectSimulationSetup setup;
        setup.start_from = "latestTime";
        setup.end_time = 12.5;
        setup.delta_t = 0.0025;
        setup.write_interval_value = 25.0;
        setup.write_interval = 25;
        setup.write_compression = true;
        setup.adjust_time_step = true;
        setup.ddt_scheme = "backward";
        setup.gradient_scheme = "leastSquares";
        setup.convection_scheme = "bounded Gauss linearUpwindV grad(U)";
        setup.turbulence_convection_scheme = "bounded Gauss upwind";
        setup.p_solver = "GAMG";
        setup.p_smoother = "GaussSeidel";
        setup.p_tolerance = 1e-9;
        setup.p_rel_tol = 0.02;
        setup.p_max_iter = 900;
        setup.p_final_tolerance = 1.0e-11;
        setup.p_final_rel_tol = 0.0;
        setup.u_solver = "smoothSolver";
        setup.u_smoother = "symGaussSeidel";
        setup.u_tolerance = 2e-9;
        setup.u_rel_tol = 0.03;
        setup.u_max_iter = 800;
        setup.u_final_tolerance = 2.0e-11;
        setup.u_final_rel_tol = 0.0;
        setup.pressure_velocity_coupling = "PIMPLE";
        setup.n_correctors = 3;
        setup.n_outer_correctors = 4;
        setup.n_non_orthogonal_correctors = 2;
        setup.p_residual_control = 2e-5;
        setup.u_residual_control = 3e-6;
        setup.p_relaxation = 0.25;
        setup.u_relaxation = 0.65;

        const auto result = OpenFoamProjectSettingsService{}.apply(caseDir, setup);
        check(result.caseDirectory == fs::absolute(caseDir).lexically_normal(),
              "writer returns the normalized case path");
        check(fs::is_directory(result.backupDirectory), "writer creates an immutable settings backup directory");
        check(read(result.backupDirectory / "system/controlDict").find("startTime 0") != std::string::npos,
              "writer backs up the previous controlDict before changing it");

        const auto control = read(caseDir / "system/controlDict");
        check(control.find("application foamRun;") != std::string::npos
              && control.find("solver incompressibleFluid;") != std::string::npos,
              "controlDict application and solver selection remain unchanged");
        check(control.find("startFrom latestTime;") != std::string::npos
              && control.find("endTime 12.5;") != std::string::npos
              && control.find("deltaT 0.0025;") != std::string::npos,
              "controlDict time controls are synchronized");
        check(control.find("writeCompression on;") != std::string::npos
              && control.find("adjustTimeStep yes;") != std::string::npos,
              "controlDict switches are synchronized");

        const auto schemes = read(caseDir / "system/fvSchemes");
        check(schemes.find("default backward;") != std::string::npos,
              "fvSchemes time derivative is synchronized");
        check(schemes.find("default leastSquares;") != std::string::npos,
              "fvSchemes gradient is synchronized");
        check(schemes.find("div(phi,U) bounded Gauss linearUpwindV grad(U);") != std::string::npos,
              "fvSchemes momentum convection is synchronized in compact dictionaries");
        check(schemes.find("div(phi,k) bounded Gauss upwind;") != std::string::npos,
              "existing turbulence convection entries are synchronized");

        const auto solution = read(caseDir / "system/fvSolution");
        const auto countOccurrences = [](const std::string& source, const std::string& needle) {
            std::size_t count = 0;
            std::size_t position = 0;
            while ((position = source.find(needle, position)) != std::string::npos) {
                ++count;
                position += needle.size();
            }
            return count;
        };
        check(countOccurrences(solution, "U {") == 1,
              "compact fvSolution does not receive a duplicate U solver dictionary");
        check(countOccurrences(solution, "equations {") == 1,
              "compact fvSolution does not receive a duplicate equations relaxation dictionary");
        check(solution.find("PIMPLE") != std::string::npos
              && solution.find("nOuterCorrectors 4;") != std::string::npos
              && solution.find("nCorrectors 3;") != std::string::npos,
              "fvSolution PIMPLE controls are synchronized");
        check(solution.find("tolerance 1e-09;") != std::string::npos,
              "fvSolution pressure solver tolerance is synchronized");
        check(solution.find("maxIter 800;") != std::string::npos,
              "fvSolution velocity solver iteration limit is synchronized");
        check(solution.find("pFinal") != std::string::npos
              && solution.find("tolerance 1e-11;") != std::string::npos
              && solution.find("UFinal") != std::string::npos
              && solution.find("tolerance 2e-11;") != std::string::npos,
              "fvSolution final solver tolerances are synchronized");
        check(solution.find("p 2e-05;") != std::string::npos
              && solution.find("U 3e-06;") != std::string::npos,
              "fvSolution residual controls are synchronized");

        const auto loaded = OpenFoamProjectSettingsService::readFromCase(caseDir);
        check(loaded.start_from == "latestTime" && std::abs(loaded.delta_t - 0.0025) < 1e-12,
              "readback imports controlDict values into project settings");
        check(loaded.ddt_scheme == "backward"
              && loaded.convection_scheme == "bounded Gauss linearUpwindV grad(U)",
              "readback imports fvSchemes values into project settings");
        check(loaded.pressure_velocity_coupling == "PIMPLE"
              && loaded.n_outer_correctors == 4,
              "readback imports active algorithm controls");
        check(loaded.p_solver == "GAMG" && loaded.p_smoother == "GaussSeidel"
              && loaded.u_solver == "smoothSolver" && loaded.u_smoother == "symGaussSeidel",
              "readback imports native pressure and velocity solver selections (p=" + loaded.p_solver
              + ", pSmoother=" + loaded.p_smoother + ", U=" + loaded.u_solver
              + ", USmoother=" + loaded.u_smoother + ")");
        check(std::abs(loaded.p_final_tolerance - 1.0e-11) < 1.0e-20
              && std::abs(loaded.u_final_tolerance - 2.0e-11) < 1.0e-20,
              "readback imports final solver tolerances");

        const std::string schemesBefore = read(caseDir / "system/fvSchemes");
        setup.delta_t = 0.004;
        setup.ddt_scheme = "Euler";
        (void)OpenFoamProjectSettingsService{}.apply(caseDir, setup, true, false, false, false);
        check(read(caseDir / "system/fvSchemes") == schemesBefore,
              "saving controlDict page does not rewrite fvSchemes");
        check(read(caseDir / "system/controlDict").find("deltaT 0.004;") != std::string::npos,
              "saving a single settings page updates the matching native dictionary");

        setup.parallel_processing_enabled = true;
        setup.decompose_par_dictionary = "numberOfSubdomains 6;\nmethod scotch;\n";
        (void)OpenFoamProjectSettingsService{}.apply(caseDir, setup, false, false, false, true);
        check(read(caseDir / "system/decomposeParDict").find("numberOfSubdomains 6;") != std::string::npos,
              "parallel settings generate decomposeParDict when enabled");

        // snappyHexMesh produces constant/polyMesh before the user configures
        // controlDict/fvSchemes/fvSolution. The settings service must be able
        // to create those directories/files on the first GUI Apply.
        const auto meshOnlyCase = root / "MeshOnlyCase";
        write(meshOnlyCase / "constant/polyMesh/boundary",
            "FoamFile { class polyBoundaryMesh; object boundary; }\n1\n( inlet { type patch; nFaces 4; startFace 8; } )\n");
        ProjectSimulationSetup firstApply;
        firstApply.ddt_scheme = "Euler";
        firstApply.gradient_scheme = "Gauss linear";
        firstApply.pressure_velocity_coupling = "PIMPLE";
        const auto firstApplyResult = OpenFoamProjectSettingsService{}.apply(
            meshOnlyCase, firstApply, true, true, true, false);
        check(fs::is_regular_file(meshOnlyCase / "system/controlDict")
              && fs::is_regular_file(meshOnlyCase / "system/fvSchemes")
              && fs::is_regular_file(meshOnlyCase / "system/fvSolution"),
              "first Solution Apply creates missing system dictionaries for a mesh-only snappy case");
        check(read(meshOnlyCase / "system/fvSchemes").find("default Euler;") != std::string::npos
              && read(meshOnlyCase / "system/fvSchemes").find("default Gauss linear;") != std::string::npos,
              "first Solution Apply writes selected schemes into newly created fvSchemes");
        check(!firstApplyResult.filesWritten.empty(),
              "mesh-only first Apply returns its created native dictionaries");
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "UNEXPECTED EXCEPTION: " << error.what() << '\n';
    }

    std::error_code ignored;
    fs::remove_all(root, ignored);
    std::cout << "OpenFOAM project settings checks: " << checks << ", failures: " << failures << '\n';
    return failures == 0 ? 0 : 1;
}
