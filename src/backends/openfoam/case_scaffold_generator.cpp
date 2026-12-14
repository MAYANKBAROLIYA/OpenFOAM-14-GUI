#include "backends/openfoam/case_scaffold_generator.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace cfdworkbench::openfoam {
namespace {

constexpr const char* scaffoldMarkerName = ".cfdworkbench-scaffold";

std::string foamHeader(const std::string& location, const std::string& object)
{
    std::ostringstream out;
    out << "/*--------------------------------*- C++ -*----------------------------------*\\\n"
        << "  =========                 |\n"
        << "  \\      /  F ield         | OpenFOAM: The Open Source CFD Toolbox\n"
        << "   \\    /   O peration     | Version:  14\n"
        << "    \\  /    A nd           | Website:  https://openfoam.org\n"
        << "     \\/     M anipulation  |\n"
        << "\\*---------------------------------------------------------------------------*/\n"
        << "FoamFile\n{\n"
        << "    version     2.0;\n"
        << "    format      ascii;\n"
        << "    class       dictionary;\n"
        << "    location    \"" << location << "\";\n"
        << "    object      " << object << ";\n"
        << "}\n"
        << "// ************************************************************************* //\n\n";
    return out.str();
}

void writeNewFile(const std::filesystem::path& destination, const std::string& contents)
{
    std::error_code error;
    if (std::filesystem::is_symlink(destination, error))
        throw std::runtime_error("Refusing to write through symbolic link: " + destination.string());
    if (std::filesystem::exists(destination, error))
        throw std::runtime_error("Refusing to overwrite existing scaffold file: " + destination.string());

    auto temporary = destination;
    temporary += ".cfdw-tmp";
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        if (!stream) throw std::runtime_error("Cannot create scaffold file: " + temporary.string());
        stream.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        stream.flush();
        if (!stream) throw std::runtime_error("Failed while writing scaffold file: " + temporary.string());
    }
    std::filesystem::rename(temporary, destination, error);
    if (error) {
        std::filesystem::remove(temporary);
        throw std::runtime_error("Cannot install scaffold file " + destination.string() + ": " + error.message());
    }
}

std::string controlDictTemplate()
{
    std::ostringstream out;
    out << foamHeader("system", "controlDict")
        << "// Starter control dictionary for mesh preparation only.\n"
        << "// Before running a CFD solver, change application to foamRun and set\n"
        << "// the appropriate Foundation 14 solver module (for example, incompressibleVoF).\n"
        << "application     blockMesh;\n\n"
        << "startFrom       startTime;\n"
        << "startTime       0;\n"
        << "stopAt          endTime;\n"
        << "endTime         1;\n"
        << "deltaT          1;\n\n"
        << "writeControl    timeStep;\n"
        << "writeInterval   1;\n"
        << "purgeWrite      0;\n\n"
        << "writeFormat     ascii;\n"
        << "writePrecision  8;\n"
        << "writeCompression off;\n\n"
        << "timeFormat      general;\n"
        << "timePrecision   6;\n"
        << "runTimeModifiable true;\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string fvSchemesTemplate()
{
    return foamHeader("system", "fvSchemes")
        + "// Baseline Foundation 14 schemes. Review after selecting the solver and physics.\n"
          "ddtSchemes { default steadyState; }\n"
          "d2dt2Schemes { default Euler; }\n"
          "gradSchemes { default Gauss linear; }\n"
          "divSchemes\n{\n"
          "    default none;\n"
          "    div(phi,U) bounded Gauss upwind;\n"
          "}\n"
          "laplacianSchemes { default Gauss linear corrected; }\n"
          "interpolationSchemes { default linear; }\n"
          "snGradSchemes { default corrected; }\n"
          "wallDist { method meshWave; }\n"
          "// ************************************************************************* //\n";
}

std::string fvSolutionTemplate()
{
    return foamHeader("system", "fvSolution")
        + "// Baseline Foundation 14 solver controls. Review after selecting the solver.\n"
          "solvers\n{\n"
          "    p { solver GAMG; smoother GaussSeidel; tolerance 1e-8; relTol 0.05; maxIter 1000; }\n"
          "    U { solver smoothSolver; smoother symGaussSeidel; tolerance 1e-8; relTol 0.1; maxIter 1000; }\n"
          "}\n"
          "SIMPLE { nNonOrthogonalCorrectors 0; }\n"
          "relaxationFactors { fields { p 0.3; } equations { U 0.7; } }\n"
          "// ************************************************************************* //\n";
}

std::string decomposeParDictTemplate()
{
    return foamHeader("system", "decomposeParDict")
        + "// Serial default. Increase numberOfSubdomains before parallel decomposition.\n"
          "numberOfSubdomains 1;\n"
          "method scotch;\n"
          "distributed no;\n"
          "roots ();\n"
          "// ************************************************************************* //\n";
}

std::string blockMeshDictTemplate()
{
    std::ostringstream out;
    out << foamHeader("system", "blockMeshDict")
        << "// Incomplete template: replace the TODO sections with your domain.\n"
        << "// The file is intentionally not runnable until vertices, blocks and\n"
        << "// boundary patches have been defined. No test geometry is assumed.\n\n"
        << "convertToMeters 1;\n\n"
        << "vertices\n(\n"
        << "    // TODO: enter the 3-D bounding-box vertices (x y z).\n"
        << ");\n\n"
        << "blocks\n(\n"
        << "    // TODO: define hex blocks, cell counts and grading.\n"
        << ");\n\n"
        << "edges ();\n\n"
        << "boundary\n(\n"
        << "    // TODO: define named patches such as inlet, outlet, sides,\n"
        << "    // top, bottom and hull/wall as appropriate for your ship case.\n"
        << ");\n\n"
        << "mergePatchPairs ();\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string scaffoldReadme(const std::string& name)
{
    std::ostringstream out;
    out << "# CFD Workbench — manual OpenFOAM case scaffold\n\n"
        << "Case: " << name << "\n\n"
        << "This is a solver-neutral workspace. It is NOT a runnable CFD case yet.\n"
        << "No Poiseuille/channel geometry, mesh, material, solver, or boundary values\n"
        << "have been assumed. Generic Foundation 14 fvSchemes/fvSolution baselines\n"
        << "are provided so the Physics editor can update them in place.\n\n"
        << "## Directories\n\n"
        << "- `0/` — create initial fields and boundary conditions after choosing the solver.\n"
        << "- `constant/` — physical models, gravity and generated mesh.\n"
        << "- `constant/triSurface/` — place ship hull STL/OBJ surfaces here when using snappyHexMesh.\n"
        << "- `system/` — mesh, time, discretisation and solver dictionaries.\n"
        << "- `system/functions/` and `system/include/` — optional native include fragments.\n\n"
        << "## First manual steps\n\n"
        << "1. Edit `system/blockMeshDict` in Native OpenFOAM Case Files and replace all TODO sections.\n"
        << "2. Use Mesh → Run blockMesh. The current `controlDict` is only a mesh-preparation starter.\n"
        << "3. Run Check Mesh and review the complete OpenFOAM output.\n"
        << "4. Configure the selected solver, material, turbulence model and boundary conditions in Physics.\n"
        << "   CFD Workbench updates the same native dictionaries; solver-specific fields and model\n"
        << "   dictionaries are created only when their corresponding settings are applied.\n"
        << "5. Review `system/controlDict`, `system/fvSchemes`, `system/fvSolution` and the generated\n"
        << "   initial fields. For VOF/Eulerian, use the matching generated model and fields; do not\n"
        << "   substitute `p` for `p_rgh`.\n"
        << "6. Run only after the mesh, initial fields, physical properties, numerical schemes,\n"
        << "   solution controls and boundary conditions are complete.\n\n"
        << "The scaffold marker is metadata for CFD Workbench only. It does not alter OpenFOAM.\n";
    return out.str();
}

std::string markerText()
{
    return "generator=CFDWorkbench\nopenfoamFamily=Foundation\nopenfoamVersion=14\n"
           "caseType=manual-scaffold\ngenerationState=complete\n";
}

bool isSimpleName(const std::string& name)
{
    if (name.empty() || name == "." || name == "..") return false;
    return std::all_of(name.begin(), name.end(), [](unsigned char character) {
        return std::isalnum(character) != 0 || character == '_' || character == '-';
    });
}

} // namespace

std::vector<std::string> OpenFoamCaseScaffoldGenerator::validateConfiguration(
    const CaseScaffoldConfiguration& configuration)
{
    std::vector<std::string> errors;
    if (!isSimpleName(configuration.caseName))
        errors.emplace_back("Case name must contain only letters, numbers, underscores or hyphens.");
    if (configuration.targetDirectory.empty())
        errors.emplace_back("A target case directory is required.");
    else {
        std::error_code error;
        const auto target = std::filesystem::absolute(configuration.targetDirectory, error).lexically_normal();
        if (error || target.empty() || target == target.root_path())
            errors.emplace_back("The target directory is not a safe case directory.");
    }
    return errors;
}

CaseScaffoldResult OpenFoamCaseScaffoldGenerator::generate(
    const CaseScaffoldConfiguration& configuration) const
{
    const auto validation = validateConfiguration(configuration);
    if (!validation.empty()) {
        std::ostringstream message;
        message << "Blank case scaffold configuration is invalid:";
        for (const auto& issue : validation) message << "\n - " << issue;
        throw std::runtime_error(message.str());
    }

    std::error_code error;
    const auto target = std::filesystem::absolute(configuration.targetDirectory, error).lexically_normal();
    if (error || target.empty() || target == target.root_path())
        throw std::runtime_error("The target directory is not a safe case directory.");
    if (std::filesystem::is_symlink(target, error))
        throw std::runtime_error("Refusing to generate a case through a symbolic-link target directory.");
    if (std::filesystem::exists(target, error)) {
        if (!std::filesystem::is_directory(target, error))
            throw std::runtime_error("The target path exists and is not a directory.");
        if (!std::filesystem::is_empty(target, error))
            throw std::runtime_error("The target directory is not empty. Choose a new case name; existing case data will not be overwritten.");
    }

    std::filesystem::create_directories(target, error);
    if (error) throw std::runtime_error("Cannot create case directory: " + error.message());

    CaseScaffoldResult result = ensureStandardCaseWorkspace(target);
    const std::vector<std::pair<std::filesystem::path, std::string>> files = {
        {"system/blockMeshDict", blockMeshDictTemplate()},
        {"README_CFDWORKBENCH_SCAFFOLD.md", scaffoldReadme(configuration.caseName)},
        {scaffoldMarkerName, markerText()}
    };
    for (const auto& entry : files) {
        const auto destination = target / entry.first;
        writeNewFile(destination, entry.second);
        result.filesWritten.push_back(destination);
    }

    const auto generatedValidation = validateGeneratedScaffold(target);
    if (!generatedValidation.empty()) {
        std::ostringstream message;
        message << "Generated blank case scaffold failed structural validation:";
        for (const auto& issue : generatedValidation) message << "\n - " << issue;
        throw std::runtime_error(message.str());
    }
    return result;
}

CaseScaffoldResult OpenFoamCaseScaffoldGenerator::ensureStandardCaseWorkspace(
    const std::filesystem::path& caseDirectory)
{
    std::error_code error;
    const auto target = std::filesystem::absolute(caseDirectory, error).lexically_normal();
    if (error || target.empty() || target == target.root_path())
        throw std::runtime_error("A safe OpenFOAM case directory is required.");
    if (std::filesystem::is_symlink(target))
        throw std::runtime_error("Refusing to initialize a case through a symbolic link.");
    if (std::filesystem::exists(target, error) && !std::filesystem::is_directory(target, error))
        throw std::runtime_error("The OpenFOAM case path exists but is not a directory.");
    std::filesystem::create_directories(target, error);
    if (error) throw std::runtime_error("Cannot create OpenFOAM case directory: " + error.message());

    CaseScaffoldResult result;
    result.caseDirectory = target;
    const std::vector<std::filesystem::path> directories = {
        "0", "constant", "constant/triSurface", "constant/polyMesh",
        "system", "system/functions", "system/include"
    };
    for (const auto& relative : directories) {
        const auto destination = target / relative;
        if (std::filesystem::is_symlink(destination))
            throw std::runtime_error("Refusing to initialize a directory through a symbolic link: " + destination.string());
        std::filesystem::create_directories(destination, error);
        if (error)
            throw std::runtime_error("Cannot initialize case subdirectory " + destination.string() + ": " + error.message());
        if (!std::filesystem::is_directory(destination))
            throw std::runtime_error("OpenFOAM case subdirectory is not a directory: " + destination.string());
    }

    const std::vector<std::pair<std::filesystem::path, std::string>> defaults = {
        {"system/controlDict", controlDictTemplate()},
        {"system/fvSchemes", fvSchemesTemplate()},
        {"system/fvSolution", fvSolutionTemplate()},
        {"system/decomposeParDict", decomposeParDictTemplate()}
    };
    for (const auto& entry : defaults) {
        const auto destination = target / entry.first;
        if (std::filesystem::is_symlink(destination))
            throw std::runtime_error("Refusing to initialize a dictionary through a symbolic link: " + destination.string());
        if (std::filesystem::exists(destination, error)) {
            if (!std::filesystem::is_regular_file(destination))
                throw std::runtime_error("OpenFOAM dictionary path is not a regular file: " + destination.string());
            continue; // Preserve all existing solver-, mesher- and user-owned settings.
        }
        writeNewFile(destination, entry.second);
        result.filesWritten.push_back(destination);
    }
    return result;
}

CaseScaffoldResult OpenFoamCaseScaffoldGenerator::initializeMeshPreparationWorkspace(
    const std::filesystem::path& workspaceDirectory)
{
    std::error_code error;
    const auto target = std::filesystem::absolute(workspaceDirectory, error).lexically_normal();
    if (error || target.empty() || target == target.root_path()
        || std::filesystem::is_symlink(target) || !std::filesystem::is_directory(target)) {
        throw std::runtime_error("An existing, safe mesh-preparation workspace directory is required.");
    }

    // A meshing workspace is intentionally not a CFD solver case. Keep only
    // directories used by blockMesh/snappyHexMesh and the minimal controlDict
    // required by OpenFOAM's case-time utilities. Physics dictionaries are
    // generated later by CaseGenerationWorkflow after the mesh is imported.
    if (!std::filesystem::is_regular_file(target / "system/blockMeshDict")
        || !std::filesystem::is_regular_file(target / "system/snappyHexMeshDict")
        || !std::filesystem::is_regular_file(target / "constant/triSurface/hull.stl")) {
        throw std::runtime_error("ShipMesher output is incomplete: expected blockMeshDict, snappyHexMeshDict and constant/triSurface/hull.stl.");
    }

    CaseScaffoldResult result;
    result.caseDirectory = target;
    for (const auto& relative : {std::filesystem::path("system"),
                                 std::filesystem::path("constant"),
                                 std::filesystem::path("constant/triSurface"),
                                 std::filesystem::path("constant/polyMesh")}) {
        const auto directory = target / relative;
        if (std::filesystem::is_symlink(directory))
            throw std::runtime_error("Refusing to initialize a mesh workspace through a symbolic link: " + directory.string());
        std::filesystem::create_directories(directory, error);
        if (error || !std::filesystem::is_directory(directory))
            throw std::runtime_error("Cannot initialize mesh workspace directory " + directory.string());
    }

    const auto controlDict = target / "system/controlDict";
    if (std::filesystem::is_symlink(controlDict))
        throw std::runtime_error("Refusing to initialize mesh workspace controlDict through a symbolic link.");
    if (!std::filesystem::exists(controlDict, error)) {
        writeNewFile(controlDict, controlDictTemplate());
        result.filesWritten.push_back(controlDict);
    } else if (!std::filesystem::is_regular_file(controlDict)) {
        throw std::runtime_error("Mesh workspace system/controlDict is not a regular file.");
    }

    const auto marker = target / ".cfdworkbench-mesh-workspace";
    if (std::filesystem::is_symlink(marker))
        throw std::runtime_error("Refusing to write the mesh-workspace marker through a symbolic link.");
    if (!std::filesystem::exists(marker, error)) {
        writeNewFile(marker,
            "generator=CFDWorkbench\nworkspaceType=meshPreparationOnly\n"
            "openfoamFamily=Foundation\nopenfoamVersion=14\n"
            "simulationConfigurationStored=false\n");
        result.filesWritten.push_back(marker);
    } else if (!std::filesystem::is_regular_file(marker)) {
        throw std::runtime_error("Mesh-workspace marker exists but is not a regular file.");
    }
    return result;
}

CaseScaffoldResult OpenFoamCaseScaffoldGenerator::initializeExistingMeshCase(
    const std::filesystem::path& caseDirectory)
{
    std::error_code validationError;
    const auto requested = std::filesystem::absolute(caseDirectory, validationError).lexically_normal();
    if (validationError || requested.empty() || requested == requested.root_path()
        || std::filesystem::is_symlink(requested) || !std::filesystem::is_directory(requested)) {
        throw std::runtime_error("An existing generated mesh case directory is required.");
    }
    auto result = ensureStandardCaseWorkspace(requested);
    const auto marker = result.caseDirectory / ".cfdworkbench-external-mesh-case";
    if (std::filesystem::is_symlink(marker))
        throw std::runtime_error("Refusing to write the external mesh case marker through a symbolic link.");
    std::error_code error;
    if (!std::filesystem::exists(marker, error)) {
        writeNewFile(marker,
            "generator=CFDWorkbench\ncaseType=external-mesh\nopenfoamFamily=Foundation\nopenfoamVersion=14\n");
        result.filesWritten.push_back(marker);
    } else if (!std::filesystem::is_regular_file(marker)) {
        throw std::runtime_error("External mesh case marker exists but is not a regular file.");
    }
    return result;
}

std::vector<std::string> OpenFoamCaseScaffoldGenerator::validateGeneratedScaffold(
    const std::filesystem::path& caseDirectory)
{
    std::vector<std::string> errors;
    for (const auto& relative : {std::filesystem::path("0"), std::filesystem::path("constant"),
                                 std::filesystem::path("system"), std::filesystem::path("constant/triSurface"),
                                 std::filesystem::path("system/functions"), std::filesystem::path("system/include")}) {
        if (std::filesystem::is_symlink(caseDirectory / relative)
            || !std::filesystem::is_directory(caseDirectory / relative))
            errors.emplace_back("Required scaffold directory is missing or unsafe: " + relative.string());
    }
    for (const auto& relative : {std::filesystem::path("system/controlDict"),
                                 std::filesystem::path("system/fvSchemes"),
                                 std::filesystem::path("system/fvSolution"),
                                 std::filesystem::path("system/decomposeParDict"),
                                 std::filesystem::path("system/blockMeshDict"),
                                 std::filesystem::path("README_CFDWORKBENCH_SCAFFOLD.md"),
                                 std::filesystem::path(scaffoldMarkerName)}) {
        if (std::filesystem::is_symlink(caseDirectory / relative)
            || !std::filesystem::is_regular_file(caseDirectory / relative))
            errors.emplace_back("Required scaffold file is missing or unsafe: " + relative.string());
    }
    if (errors.empty()) {
        std::ifstream control(caseDirectory / "system/controlDict");
        const std::string controlText((std::istreambuf_iterator<char>(control)), std::istreambuf_iterator<char>());
        if (controlText.find("application     blockMesh;") == std::string::npos)
            errors.emplace_back("Scaffold controlDict is not marked for mesh preparation.");
        std::ifstream block(caseDirectory / "system/blockMeshDict");
        const std::string blockText((std::istreambuf_iterator<char>(block)), std::istreambuf_iterator<char>());
        if (blockText.find("TODO") == std::string::npos)
            errors.emplace_back("Scaffold blockMeshDict template must explicitly indicate incomplete geometry.");
        const std::string schemesText = [&]() {
            std::ifstream stream(caseDirectory / "system/fvSchemes");
            return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
        }();
        const std::string solutionText = [&]() {
            std::ifstream stream(caseDirectory / "system/fvSolution");
            return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
        }();
        const std::string decompositionText = [&]() {
            std::ifstream stream(caseDirectory / "system/decomposeParDict");
            return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
        }();
        if (schemesText.find("ddtSchemes") == std::string::npos
            || solutionText.find("solvers") == std::string::npos
            || decompositionText.find("numberOfSubdomains") == std::string::npos)
            errors.emplace_back("One or more baseline Foundation 14 system dictionaries are incomplete.");
        std::ifstream marker(caseDirectory / scaffoldMarkerName);
        const std::string markerContents((std::istreambuf_iterator<char>(marker)), std::istreambuf_iterator<char>());
        if (markerContents.find("caseType=manual-scaffold\n") == std::string::npos
            || markerContents.find("generationState=complete\n") == std::string::npos)
            errors.emplace_back("Scaffold marker is missing or incomplete.");
    }
    return errors;
}

} // namespace cfdworkbench::openfoam
