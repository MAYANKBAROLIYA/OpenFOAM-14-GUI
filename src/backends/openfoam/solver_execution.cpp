#include "backends/openfoam/solver_execution.h"
#include "backends/openfoam/vof_case_generator.h"
#include "backends/openfoam/eulerian_case_generator.h"
#include "backends/openfoam/three_d_case_generator.h"
#include "physics/engineering_model_setup.h"

#include "backends/openfoam/lid_driven_cavity_case_generator.h"
#include "mesh/mesh_io.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>

namespace cfdworkbench::openfoam {
namespace {

std::string stripComments(const std::string& source)
{
    std::string result;
    result.reserve(source.size());
    bool lineComment = false;
    bool blockComment = false;
    for (std::size_t i = 0; i < source.size(); ++i) {
        const char ch = source[i];
        const char next = i + 1 < source.size() ? source[i + 1] : '\0';
        if (lineComment) {
            if (ch == '\n') {
                lineComment = false;
                result.push_back(ch);
            } else {
                result.push_back(' ');
            }
            continue;
        }
        if (blockComment) {
            if (ch == '*' && next == '/') {
                result.append("  ");
                ++i;
                blockComment = false;
            } else {
                result.push_back(ch == '\n' ? '\n' : ' ');
            }
            continue;
        }
        if (ch == '/' && next == '/') {
            result.append("  ");
            ++i;
            lineComment = true;
        } else if (ch == '/' && next == '*') {
            result.append("  ");
            ++i;
            blockComment = true;
        } else {
            result.push_back(ch);
        }
    }
    return result;
}

std::optional<std::string> entry(const std::string& dictionary, const std::string& key)
{
    const std::regex pattern("(?:^|[\\r\\n])\\s*" + key
        + R"(\s+([^;{}]+)\s*;)" );
    std::smatch match;
    if (!std::regex_search(dictionary, match, pattern)) return std::nullopt;
    std::string value = match[1].str();
    const auto first = value.find_first_not_of(" \t\r\n");
    const auto last = value.find_last_not_of(" \t\r\n");
    if (first == std::string::npos) return std::nullopt;
    return value.substr(first, last - first + 1);
}


std::string readFile(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Unable to read required case file: " + path.string());
    std::ostringstream contents;
    contents << input.rdbuf();
    if (!input.good() && !input.eof()) {
        throw std::runtime_error("Failed while reading required case file: " + path.string());
    }
    return contents.str();
}

std::vector<std::string> tabSeparatedFirstColumns(const std::string& content,
                                                  const std::string& description,
                                                  bool includeSecondColumn,
                                                  std::map<std::string, std::string>* secondColumns = nullptr)
{
    std::istringstream lines(content);
    std::string line;
    std::vector<std::string> names;
    while (std::getline(lines, line)) {
        if (line.empty() || line.front() == '#') continue;
        const auto firstTab = line.find('\t');
        if (firstTab == std::string::npos || firstTab == 0) {
            throw std::runtime_error(description + " contains a malformed row.");
        }
        const auto secondTab = line.find('\t', firstTab + 1);
        if (includeSecondColumn && (secondTab == std::string::npos || secondTab == firstTab + 1)) {
            throw std::runtime_error(description + " contains a malformed row.");
        }
        const std::string name = line.substr(0, firstTab);
        if (std::find(names.begin(), names.end(), name) != names.end()) {
            throw std::runtime_error(description + " contains a duplicate name: " + name);
        }
        names.push_back(name);
        if (includeSecondColumn && secondColumns != nullptr) {
            (*secondColumns)[name] = line.substr(firstTab + 1, secondTab - firstTab - 1);
        }
    }
    if (names.empty()) throw std::runtime_error(description + " contains no entries.");
    return names;
}

bool containsFoamToken(const std::string& text, const std::string& token)
{
    const auto isIdentifier = [](unsigned char ch) {
        return std::isalnum(ch) != 0 || ch == '_' || ch == '.' || ch == '-';
    };
    std::size_t position = 0;
    while ((position = text.find(token, position)) != std::string::npos) {
        const bool leftBoundary = position == 0
            || !isIdentifier(static_cast<unsigned char>(text[position - 1]));
        const auto after = position + token.size();
        const bool rightBoundary = after >= text.size()
            || !isIdentifier(static_cast<unsigned char>(text[after]));
        if (leftBoundary && rightBoundary) return true;
        position = after;
    }
    return false;
}

std::size_t validateWorkbench3DCase(const std::filesystem::path& root)
{
    const auto generationMarker = root / ".cfdworkbench-generated";
    std::error_code markerError;
    const auto markerStatus = std::filesystem::symlink_status(generationMarker, markerError);
    if (markerError == std::errc::no_such_file_or_directory
        || (!markerError && markerStatus.type() == std::filesystem::file_type::not_found)) {
        return 0;
    }
    if (markerError) {
        throw std::runtime_error("Unable to inspect the M5 case-generation marker: " + markerError.message());
    }
    if (std::filesystem::is_symlink(markerStatus)
        || !std::filesystem::is_regular_file(markerStatus)) {
        throw std::runtime_error("The M5 case-generation marker is not a regular file.");
    }

    const auto generatedIssues = ThreeDCaseGenerator::validateGeneratedCase(root);
    if (!generatedIssues.empty()) {
        std::ostringstream message;
        message << "The M5 generated 3D case failed structural preflight:";
        for (const auto& issue : generatedIssues) message << "\n - " << issue;
        throw std::runtime_error(message.str());
    }

    const auto polyMesh = root / "constant" / "polyMesh";
    if (std::filesystem::is_symlink(polyMesh) || !std::filesystem::is_directory(polyMesh)) {
        throw std::runtime_error("The M5 constant/polyMesh path must be a real directory, not a symbolic link.");
    }
    for (const auto* file : {"points", "faces", "owner", "neighbour", "boundary", "cellZones"}) {
        const auto path = polyMesh / file;
        std::error_code sizeError;
        const auto size = std::filesystem::file_size(path, sizeError);
        if (std::filesystem::is_symlink(path) || !std::filesystem::is_regular_file(path)
            || sizeError || size == 0) {
            throw std::runtime_error("The M5 mesh is not converted or is incomplete: constant/polyMesh/"
                                     + std::string(file) + " is missing, empty or not a regular file. Run the M5 mesh conversion and Check Mesh action first.");
        }
    }

    mesh::MeshData converted;
    try {
        converted = mesh::readOpenFoamPolyMesh(polyMesh).mesh;
    } catch (const std::exception& error) {
        throw std::runtime_error(std::string("The converted M5 polyMesh cannot be read: ") + error.what());
    }
    if (converted.points.empty() || converted.faces.empty() || converted.cell_count == 0) {
        throw std::runtime_error("The converted M5 polyMesh contains no readable points, faces or cells.");
    }

    std::map<std::string, std::string> expectedPatchTypes;
    const auto expectedPatches = tabSeparatedFirstColumns(
        readFile(root / "system" / "cfdw-patch-types.tsv"),
        "The M5 patch-type manifest", true, &expectedPatchTypes);
    if (converted.boundary_patches.size() != expectedPatches.size()) {
        throw std::runtime_error("The converted M5 polyMesh boundary-patch count does not match the M5 patch manifest. Re-run mesh conversion.");
    }
    std::map<std::string, std::string> actualPatchTypes;
    for (const auto& patch : converted.boundary_patches) {
        if (patch.name.empty() || patch.face_count == 0
            || !actualPatchTypes.emplace(patch.name, patch.type).second) {
            throw std::runtime_error("The converted M5 polyMesh contains an empty, zero-face or duplicate boundary patch.");
        }
    }
    for (const auto& expected : expectedPatchTypes) {
        const auto actual = actualPatchTypes.find(expected.first);
        if (actual == actualPatchTypes.end()) {
            throw std::runtime_error("The converted M5 polyMesh is missing physical patch '" + expected.first + "'. Re-run mesh conversion.");
        }
        if (actual->second != expected.second) {
            throw std::runtime_error("Physical patch '" + expected.first + "' has polyMesh type '"
                                     + actual->second + "'; expected '" + expected.second
                                     + "'. Re-run mesh conversion before solving.");
        }
    }

    const auto expectedZones = tabSeparatedFirstColumns(
        readFile(root / "system" / "cfdw-cell-zones.tsv"),
        "The M5 cell-zone manifest", false);
    const auto cellZones = readFile(polyMesh / "cellZones");
    for (const auto& zone : expectedZones) {
        if (!containsFoamToken(cellZones, zone)) {
            throw std::runtime_error("The converted M5 polyMesh is missing physical cell zone '" + zone
                                     + "'. Re-run mesh conversion before solving.");
        }
    }
    return converted.cell_count;
}

std::optional<double> numberEntry(const std::string& dictionary, const std::string& key)
{
    const auto value = entry(dictionary, key);
    if (!value) return std::nullopt;
    std::size_t consumed = 0;
    double parsed = 0.0;
    try {
        parsed = std::stod(*value, &consumed);
    } catch (...) {
        throw std::runtime_error("controlDict entry '" + key + "' is not a valid number.");
    }
    if (consumed != value->size() || !std::isfinite(parsed)) {
        throw std::runtime_error("controlDict entry '" + key + "' is not a finite number.");
    }
    return parsed;
}

} // namespace

SolverCaseInfo inspectSolverCase(const std::filesystem::path& caseDirectory)
{
    if (caseDirectory.empty() || !std::filesystem::is_directory(caseDirectory)) {
        throw std::runtime_error("The selected OpenFOAM case directory does not exist.");
    }
    const auto controlDict = caseDirectory / "system" / "controlDict";
    if (!std::filesystem::is_regular_file(controlDict)) {
        throw std::runtime_error("The selected directory is not an OpenFOAM case: system/controlDict is missing.");
    }

    std::error_code sizeError;
    const auto fileSize = std::filesystem::file_size(controlDict, sizeError);
    if (sizeError || fileSize == 0 || fileSize > 4U * 1024U * 1024U) {
        throw std::runtime_error("system/controlDict is empty, unreadable or exceeds the 4 MiB preflight limit.");
    }

    std::ifstream input(controlDict, std::ios::binary);
    if (!input) throw std::runtime_error("Unable to read system/controlDict.");
    std::ostringstream contents;
    contents << input.rdbuf();
    if (!input.good() && !input.eof()) throw std::runtime_error("Failed while reading system/controlDict.");

    const std::string dictionary = stripComments(contents.str());
    const auto solver = entry(dictionary, "solver");
    if (!solver || !std::regex_match(*solver, std::regex("[A-Za-z][A-Za-z0-9_]*"))) {
        throw std::runtime_error("controlDict must contain a valid 'solver' entry for OpenFOAM Foundation 14 foamRun.");
    }

    SolverCaseInfo result;
    result.case_directory = std::filesystem::weakly_canonical(caseDirectory);
    result.control_dict = std::filesystem::weakly_canonical(controlDict);
    result.solver = *solver;
    result.start_from = entry(dictionary, "startFrom").value_or("startTime");
    result.stop_at = entry(dictionary, "stopAt").value_or("endTime");
    if (result.start_from != "firstTime" && result.start_from != "startTime"
        && result.start_from != "latestTime") {
        throw std::runtime_error("controlDict startFrom must be firstTime, startTime or latestTime.");
    }
    result.start_time = numberEntry(dictionary, "startTime");
    result.end_time = numberEntry(dictionary, "endTime");
    if (result.end_time && result.start_time && result.stop_at == "endTime"
        && *result.end_time <= *result.start_time) {
        throw std::runtime_error("controlDict endTime must be greater than startTime.");
    }
    const auto eulerianMarkerPath = result.case_directory / ".cfdworkbench-eulerian-generated";
    std::error_code eulerianMarkerError;
    const auto eulerianMarkerStatus = std::filesystem::symlink_status(eulerianMarkerPath, eulerianMarkerError);
    if (!eulerianMarkerError && eulerianMarkerStatus.type() != std::filesystem::file_type::not_found) {
        if (std::filesystem::is_symlink(eulerianMarkerStatus)
            || !std::filesystem::is_regular_file(eulerianMarkerStatus)) {
            throw std::runtime_error("The CFD Workbench Eulerian generation marker must be a regular file.");
        }
        const auto generationIssues = EulerianCaseGenerator::validateGeneratedCase(result.case_directory);
        if (!generationIssues.empty()) {
            std::ostringstream message;
            message << "The generated Eulerian case failed structural preflight:";
            for (const auto& issue : generationIssues) message << "\n - " << issue;
            throw std::runtime_error(message.str());
        }
        const auto polyMesh = result.case_directory / "constant" / "polyMesh";
        if (std::filesystem::is_symlink(polyMesh) || !std::filesystem::is_directory(polyMesh)) {
            throw std::runtime_error("The Eulerian case has no constant/polyMesh. Complete its selected mesh-generation workflow and run checkMesh before starting foamRun.");
        }
        const auto engineeringModelFile = result.case_directory / "system/cfdw-engineering-model.cfg";
        const auto model = physics::deserializeEngineeringModelConfiguration(readFile(engineeringModelFile));
        const auto eulerianMarkerText = readFile(eulerianMarkerPath);
        const bool nativePolyMeshSource = eulerianMarkerText.find("meshSource=OpenFOAMPolyMesh\n") != std::string::npos;
        const auto meshIssues = ThreeDCaseGenerator::validateConvertedMesh(
            result.case_directory, model, false, !nativePolyMeshSource);
        if (!meshIssues.empty()) {
            std::ostringstream message;
            message << "The converted Eulerian mesh does not satisfy the saved physical patch/cell-zone contract:";
            for (const auto& issue : meshIssues) message << "\n - " << issue;
            throw std::runtime_error(message.str());
        }
        result.mesh_cell_count = mesh::readOpenFoamPolyMesh(polyMesh).mesh.cell_count;
        result.workbench_3d_case = true;
        result.workbench_eulerian_case = true;
        if (result.solver != "multiphaseEuler")
            throw std::runtime_error("A CFD Workbench Eulerian case must select Foundation 14 solver multiphaseEuler.");
    } else if (eulerianMarkerError && eulerianMarkerError != std::errc::no_such_file_or_directory) {
        throw std::runtime_error("Unable to inspect the CFD Workbench Eulerian generation marker.");
    }

    const auto vofMarkerPath = result.case_directory / ".cfdworkbench-vof-generated";
    std::error_code vofMarkerError;
    const auto vofMarkerStatus = std::filesystem::symlink_status(vofMarkerPath, vofMarkerError);
    if (!vofMarkerError && vofMarkerStatus.type() != std::filesystem::file_type::not_found) {
        if (std::filesystem::is_symlink(vofMarkerStatus)
            || !std::filesystem::is_regular_file(vofMarkerStatus)) {
            throw std::runtime_error("The CFD Workbench VOF generation marker must be a regular file.");
        }
        const auto generationIssues = VofCaseGenerator::validateGeneratedCase(result.case_directory);
        if (!generationIssues.empty()) {
            std::ostringstream message;
            message << "The generated VOF case failed structural preflight:";
            for (const auto& issue : generationIssues) message << "\n - " << issue;
            throw std::runtime_error(message.str());
        }
        const auto polyMesh = result.case_directory / "constant" / "polyMesh";
        if (std::filesystem::is_symlink(polyMesh) || !std::filesystem::is_directory(polyMesh)) {
            throw std::runtime_error("The VOF case has no constant/polyMesh. Complete its selected mesh-generation workflow and run checkMesh before starting foamRun.");
        }
        const auto engineeringModelFile = result.case_directory / "system/cfdw-engineering-model.cfg";
        const auto model = physics::deserializeEngineeringModelConfiguration(readFile(engineeringModelFile));
        const auto vofMarkerText = readFile(vofMarkerPath);
        const bool nativePolyMeshSource = vofMarkerText.find("meshSource=OpenFOAMPolyMesh\n") != std::string::npos;
        const auto meshIssues = ThreeDCaseGenerator::validateConvertedMesh(
            result.case_directory, model, false, !nativePolyMeshSource);
        if (!meshIssues.empty()) {
            std::ostringstream message;
            message << "The converted VOF mesh does not satisfy the saved physical patch/cell-zone contract:";
            for (const auto& issue : meshIssues) message << "\n - " << issue;
            throw std::runtime_error(message.str());
        }
        result.mesh_cell_count = mesh::readOpenFoamPolyMesh(polyMesh).mesh.cell_count;
        result.workbench_3d_case = true;
        result.workbench_vof_case = true;
        if (result.solver != "incompressibleVoF")
            throw std::runtime_error("A CFD Workbench VOF case must select Foundation 14 solver incompressibleVoF.");
    } else if (vofMarkerError && vofMarkerError != std::errc::no_such_file_or_directory) {
        throw std::runtime_error("Unable to inspect the CFD Workbench VOF generation marker.");
    }

    const auto markerPath = result.case_directory / ".cfdworkbench-generated";
    std::error_code markerError;
    const auto markerStatus = std::filesystem::symlink_status(markerPath, markerError);
    if (!markerError && markerStatus.type() != std::filesystem::file_type::not_found) {
        if (std::filesystem::is_symlink(markerStatus)
            || !std::filesystem::is_regular_file(markerStatus)) {
            throw std::runtime_error("The CFD Workbench case-generation marker must be a regular file.");
        }
        const std::string markerContents = readFile(markerPath);
        if (markerContents.find("template=importedMesh3D\n") != std::string::npos) {
            result.mesh_cell_count = validateWorkbench3DCase(result.case_directory);
            result.workbench_3d_case = true;
        } else if (markerContents.find("template=lidDrivenCavity2D\n") != std::string::npos) {
            const auto generationIssues = LidDrivenCavityCaseGenerator::validateGeneratedCase(result.case_directory);
            if (!generationIssues.empty()) {
                std::ostringstream message;
                message << "The generated 2D lid-driven cavity case failed structural preflight:";
                for (const auto& issue : generationIssues) message << "\n - " << issue;
                throw std::runtime_error(message.str());
            }
            const auto polyMesh = result.case_directory / "constant" / "polyMesh";
            if (std::filesystem::is_symlink(polyMesh) || !std::filesystem::is_directory(polyMesh)) {
                throw std::runtime_error("The cavity mesh is not built. Run blockMesh before starting foamRun.");
            }
            for (const auto* file : {"points", "faces", "owner", "neighbour", "boundary"}) {
                const auto path = polyMesh / file;
                std::error_code polyMeshSizeError;
                const auto size = std::filesystem::file_size(path, polyMeshSizeError);
                if (std::filesystem::is_symlink(path) || !std::filesystem::is_regular_file(path)
                    || polyMeshSizeError || size == 0) {
                    throw std::runtime_error("The cavity polyMesh is incomplete. Run blockMesh and checkMesh before starting foamRun; missing or empty file: constant/polyMesh/" + std::string(file));
                }
            }
            const std::string boundary = stripComments(readFile(polyMesh / "boundary"));
            static const std::regex emptyFrontBack(R"(frontAndBack\s*\{[^}]*type\s+empty\s*;)");
            if (!std::regex_search(boundary, emptyFrontBack)) {
                throw std::runtime_error("The cavity mesh does not contain the required frontAndBack empty patch. This is not a valid 2D OpenFOAM cavity mesh.");
            }
            result.workbench_lid_driven_cavity = true;
        }
        // Other Workbench templates (for example the legacy channel case)
        // retain their established lightweight preflight path. The marker is
        // not synonymous with the M5 imported-mesh 3D format.
    } else if (markerError && markerError != std::errc::no_such_file_or_directory) {
        throw std::runtime_error("Unable to inspect the CFD Workbench case-generation marker.");
    }
    return result;
}

std::vector<std::string> buildFoamRunArguments(SolverStartMode mode)
{
    switch (mode) {
    case SolverStartMode::RespectControlDict:
        return {};
    case SolverStartMode::LatestTime:
        return {"-latestTime"};
    }
    throw std::invalid_argument("Unsupported foamRun start mode.");
}


CheckMeshAssessment assessCheckMeshOutput(std::string_view output,
                                          int exitCode,
                                          bool normalExit)
{
    if (!normalExit) {
        return {CheckMeshOutcome::Failed,
                "checkMesh did not exit normally. Inspect the WSL/OpenFOAM process output."};
    }
    if (exitCode != 0) {
        return {CheckMeshOutcome::Failed,
                "checkMesh returned a non-zero exit code (" + std::to_string(exitCode)
                    + "). The converted mesh was not accepted by the check workflow."};
    }

    std::string text(output);
    const auto beginMarker = text.find("__CFDW_CHECKMESH_BEGIN__");
    if (beginMarker != std::string::npos) {
        const auto contentStart = beginMarker + std::string("__CFDW_CHECKMESH_BEGIN__").size();
        const auto endMarker = text.find("__CFDW_CHECKMESH_END__", contentStart);
        if (endMarker != std::string::npos) {
            text = text.substr(contentStart, endMarker - contentStart);
        } else {
            text = text.substr(contentStart);
        }
    }

    std::string lower = text;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });

    if (lower.find("foam fatal") != std::string::npos
        || lower.find("fatal error") != std::string::npos
        || lower.find("*** error") != std::string::npos) {
        return {CheckMeshOutcome::Failed,
                "checkMesh reported a fatal OpenFOAM error despite a zero process exit code. Inspect the full output."};
    }

    static const std::regex failedChecks(R"(failed\s+([1-9][0-9]*)\s+mesh checks?)");
    std::smatch match;
    if (std::regex_search(lower, match, failedChecks)) {
        return {CheckMeshOutcome::CompletedWithWarnings,
                "checkMesh completed but reported " + match[1].str()
                    + " failed mesh-quality check(s). Review the detailed diagnostics before solving."};
    }

    if (lower.find("cells with small determinant") != std::string::npos
        || lower.find("warning:") != std::string::npos
        || lower.find("foam warning") != std::string::npos) {
        return {CheckMeshOutcome::CompletedWithWarnings,
                "checkMesh completed with quality warnings. Review the full diagnostics before solving."};
    }

    if (lower.find("mesh ok.") != std::string::npos
        || lower.find("mesh ok") != std::string::npos) {
        return {CheckMeshOutcome::Passed,
                "checkMesh completed and reported Mesh OK."};
    }

    return {CheckMeshOutcome::Inconclusive,
            "checkMesh returned zero, but its output did not contain a recognized success or quality-warning marker. Do not treat this as validation."};
}

std::optional<double> parseOpenFoamTime(std::string_view line) noexcept
{
    try {
        // Foundation OpenFOAM output commonly prints a unit suffix, e.g.
        // "Time = 0.001s". Accept that suffix (and an optional separating
        // space) while continuing to reject unrelated trailing tokens.
        static const std::regex pattern(R"(^\s*Time\s*=\s*([-+]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][-+]?[0-9]+)?)\s*[sS]?\s*$)");
        const std::string text(line);
        std::smatch match;
        if (!std::regex_match(text, match, pattern)) return std::nullopt;
        const double value = std::stod(match[1].str());
        if (!std::isfinite(value)) return std::nullopt;
        return value;
    } catch (...) {
        return std::nullopt;
    }
}

} // namespace cfdworkbench::openfoam
