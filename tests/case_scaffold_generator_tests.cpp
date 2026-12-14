#include "backends/openfoam/case_scaffold_generator.h"

#include <algorithm>
#include <chrono>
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

void write(const std::filesystem::path& path, const std::string& value)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << value;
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
    using namespace cfdworkbench::openfoam;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = fs::temp_directory_path() / ("cfdw-blank-scaffold-" + std::to_string(stamp));
    try {
        CaseScaffoldConfiguration config;
        config.caseName = "ShipManualCFD";
        config.targetDirectory = root / "case" / config.caseName;
        check(OpenFoamCaseScaffoldGenerator::validateConfiguration(config).empty(), "accept a safe manual scaffold configuration");

        const auto generated = OpenFoamCaseScaffoldGenerator{}.generate(config);
        check(generated.caseDirectory == fs::absolute(config.targetDirectory).lexically_normal(),
              "return the normalized case directory");
        for (const auto& directory : {"0", "constant", "constant/triSurface", "system",
                                      "system/functions", "system/include"}) {
            check(fs::is_directory(generated.caseDirectory / directory),
                  std::string("create case directory ") + directory);
        }
        check(fs::is_regular_file(generated.caseDirectory / "system/blockMeshDict"),
              "create a native editable blockMeshDict starter");
        check(fs::is_regular_file(generated.caseDirectory / "system/controlDict"),
              "create a mesh-preparation controlDict");
        check(fs::is_regular_file(generated.caseDirectory / "system/fvSchemes"),
              "create a generic Foundation 14 fvSchemes baseline");
        check(fs::is_regular_file(generated.caseDirectory / "system/fvSolution"),
              "create a generic Foundation 14 fvSolution baseline");
        check(fs::is_regular_file(generated.caseDirectory / "system/decomposeParDict"),
              "create a serial decomposeParDict baseline");
        check(fs::is_regular_file(generated.caseDirectory / "README_CFDWORKBENCH_SCAFFOLD.md"),
              "create instructions for completing the manual case");
        check(OpenFoamCaseScaffoldGenerator::validateGeneratedScaffold(generated.caseDirectory).empty(),
              "pass scaffold structural validation");

        const std::string block = read(generated.caseDirectory / "system/blockMeshDict");
        const std::string control = read(generated.caseDirectory / "system/controlDict");
        const std::string readme = read(generated.caseDirectory / "README_CFDWORKBENCH_SCAFFOLD.md");
        check(block.find("TODO") != std::string::npos && block.find("vertices") != std::string::npos,
              "leave geometry deliberately incomplete for user-defined ship domain");
        check(control.find("application     blockMesh;") != std::string::npos,
              "select mesh preparation only, not a CFD solver");
        check(control.find("solver          incompressibleFluid") == std::string::npos,
              "do not silently select a solver");
        check(readme.find("No Poiseuille/channel geometry") != std::string::npos,
              "document that no reference channel physics has been assumed");
        const std::string schemes = read(generated.caseDirectory / "system/fvSchemes");
        const std::string solution = read(generated.caseDirectory / "system/fvSolution");
        const std::string decomposition = read(generated.caseDirectory / "system/decomposeParDict");
        check(schemes.find("ddtSchemes") != std::string::npos
              && schemes.find("div(phi,U)") != std::string::npos,
              "write a valid baseline schemes dictionary for later in-place Physics edits");
        check(solution.find("solvers") != std::string::npos
              && solution.find("SIMPLE") != std::string::npos,
              "write a baseline solution dictionary for later in-place Physics edits");
        check(decomposition.find("numberOfSubdomains 1;") != std::string::npos,
              "default decomposition dictionary is safe for serial execution");
        check(!fs::exists(generated.caseDirectory / "0/U")
              && !fs::exists(generated.caseDirectory / "0/p")
              && !fs::exists(generated.caseDirectory / "constant/physicalProperties")
              && !fs::exists(generated.caseDirectory / "constant/momentumTransport"),
              "do not invent solver-specific initial fields or physical models before user configuration");
        const auto secondInitialization = OpenFoamCaseScaffoldGenerator::ensureStandardCaseWorkspace(
            generated.caseDirectory);
        check(secondInitialization.filesWritten.empty(),
              "standard workspace initialization is idempotent when every default already exists");

        bool protectedExistingCase = false;
        try { (void)OpenFoamCaseScaffoldGenerator{}.generate(config); }
        catch (const std::exception& error) {
            protectedExistingCase = std::string(error.what()).find("not empty") != std::string::npos;
        }
        check(protectedExistingCase, "refuse to overwrite an existing non-empty case");

        // ShipMesher already emits a geometry, blockMeshDict and
        // snappyHexMeshDict. The initializer must make this a Workbench case
        // without clobbering any mesher-owned output.
        const auto externalMeshCase = root / "case" / "ShipMesherOutput";
        fs::create_directories(externalMeshCase / "system");
        fs::create_directories(externalMeshCase / "constant/triSurface");
        write(externalMeshCase / "system/blockMeshDict", "// generated blockMesh dictionary\nvertices ();\n");
        write(externalMeshCase / "system/snappyHexMeshDict", "// generated snappyHexMesh dictionary\ncastellatedMesh true;\n");
        write(externalMeshCase / "constant/triSurface/hull.stl", "solid hull\nendsolid hull\n");
        const auto beforeBlock = read(externalMeshCase / "system/blockMeshDict");
        const auto beforeSnappy = read(externalMeshCase / "system/snappyHexMeshDict");
        const auto initialized = OpenFoamCaseScaffoldGenerator::initializeExistingMeshCase(externalMeshCase);
        check(initialized.caseDirectory == fs::absolute(externalMeshCase).lexically_normal(),
              "external mesh case initializer returns normalized case directory");
        check(fs::is_regular_file(externalMeshCase / "system/controlDict"),
              "external mesh case initializer creates controlDict when absent");
        check(fs::is_regular_file(externalMeshCase / "system/fvSchemes")
              && fs::is_regular_file(externalMeshCase / "system/fvSolution")
              && fs::is_regular_file(externalMeshCase / "system/decomposeParDict"),
              "external mesh case initializer creates missing common Foundation 14 dictionaries");
        check(read(externalMeshCase / "system/blockMeshDict") == beforeBlock
              && read(externalMeshCase / "system/snappyHexMeshDict") == beforeSnappy
              && read(externalMeshCase / "constant/triSurface/hull.stl").find("solid hull") != std::string::npos,
              "external mesh initializer preserves generated dictionaries and geometry");
        check(fs::is_directory(externalMeshCase / "0")
              && fs::is_directory(externalMeshCase / "constant/polyMesh")
              && fs::is_regular_file(externalMeshCase / ".cfdworkbench-external-mesh-case"),
              "external mesh case initializer creates standard folders and marker");
        const auto repeatExternalInitialization = OpenFoamCaseScaffoldGenerator::initializeExistingMeshCase(externalMeshCase);
        check(repeatExternalInitialization.filesWritten.empty(),
              "reinitializing an external mesh case makes no file changes");

        // The CAD/ShipMesher path is a mesh-preparation workspace, not a
        // partially generated CFD solver case. Only its mesh dictionaries and
        // the controlDict needed by OpenFOAM utilities may be initialized here.
        const auto meshWorkspace = root / "mesh" / "ShipMesherWorkspace";
        fs::create_directories(meshWorkspace / "system");
        fs::create_directories(meshWorkspace / "constant/triSurface");
        write(meshWorkspace / "system/blockMeshDict", "// ShipMesher blockMesh settings\n");
        write(meshWorkspace / "system/snappyHexMeshDict", "// ShipMesher snappy settings\n");
        write(meshWorkspace / "constant/triSurface/hull.stl", "solid hull\nendsolid hull\n");
        const auto meshWorkspaceInit = OpenFoamCaseScaffoldGenerator::initializeMeshPreparationWorkspace(meshWorkspace);
        check(meshWorkspaceInit.caseDirectory == fs::absolute(meshWorkspace).lexically_normal(),
              "mesh-preparation initializer returns normalized workspace path");
        check(fs::is_regular_file(meshWorkspace / ".cfdworkbench-mesh-workspace"),
              "mark the workspace as mesh preparation rather than a generated solver case");
        check(fs::is_regular_file(meshWorkspace / "system/controlDict"),
              "create the minimal controlDict required by blockMesh/snappyHexMesh utilities");
        check(!fs::exists(meshWorkspace / "system/fvSchemes")
              && !fs::exists(meshWorkspace / "system/fvSolution")
              && !fs::exists(meshWorkspace / "system/decomposeParDict"),
              "do not generate simulation numerical/solution/parallel dictionaries during CAD meshing");
        check(!fs::exists(meshWorkspace / "0/U") && !fs::exists(meshWorkspace / "0/p")
              && !fs::exists(meshWorkspace / "constant/physicalProperties")
              && !fs::exists(meshWorkspace / "constant/momentumTransport"),
              "do not generate solver fields/material/turbulence before final mesh and Physics setup");
        check(read(meshWorkspace / "system/blockMeshDict").find("ShipMesher") != std::string::npos
              && read(meshWorkspace / "system/snappyHexMeshDict").find("ShipMesher") != std::string::npos
              && read(meshWorkspace / "constant/triSurface/hull.stl").find("solid hull") != std::string::npos,
              "preserve ShipMesher-owned mesh dictionaries and geometry");
        const auto repeatMeshWorkspaceInit = OpenFoamCaseScaffoldGenerator::initializeMeshPreparationWorkspace(meshWorkspace);
        check(repeatMeshWorkspaceInit.filesWritten.empty(),
              "mesh-preparation initialization is idempotent");

        // Existing native settings win over generic defaults. This models
        // importing a mesh into a partially configured case.
        const auto partiallyConfigured = root / "case" / "PartiallyConfigured";
        fs::create_directories(partiallyConfigured / "system");
        const std::string customSchemes = "// user schemes must remain intact\nddtSchemes { default Euler; }\n";
        const std::string customControl = "// custom solver control\napplication foamRun;\n";
        write(partiallyConfigured / "system/fvSchemes", customSchemes);
        write(partiallyConfigured / "system/controlDict", customControl);
        const auto partialInit = OpenFoamCaseScaffoldGenerator::ensureStandardCaseWorkspace(partiallyConfigured);
        check(read(partiallyConfigured / "system/fvSchemes") == customSchemes
              && read(partiallyConfigured / "system/controlDict") == customControl,
              "initializer never overwrites existing user dictionaries");
        check(fs::is_regular_file(partiallyConfigured / "system/fvSolution")
              && fs::is_regular_file(partiallyConfigured / "system/decomposeParDict"),
              "initializer fills missing standard dictionaries in a partially configured case");
        check(std::find_if(partialInit.filesWritten.begin(), partialInit.filesWritten.end(),
              [&](const fs::path& path) { return path.filename() == "fvSchemes"; }) == partialInit.filesWritten.end(),
              "existing native dictionary is not reported as rewritten");

        CaseScaffoldConfiguration invalid = config;
        invalid.caseName = "../unsafe";
        check(!OpenFoamCaseScaffoldGenerator::validateConfiguration(invalid).empty(), "reject unsafe case names");
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "UNEXPECTED EXCEPTION: " << error.what() << '\n';
    }
    std::error_code ignored;
    fs::remove_all(root, ignored);
    std::cout << "Blank case scaffold checks: " << checks << ", failures: " << failures << '\n';
    return failures == 0 ? 0 : 1;
}
