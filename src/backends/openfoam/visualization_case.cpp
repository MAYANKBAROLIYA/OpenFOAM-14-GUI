#include "backends/openfoam/visualization_case.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <regex>
#include <system_error>

namespace cfdworkbench::openfoam {
namespace {

bool parseTimeName(const std::string& name, double& value)
{
    if (name.empty()) return false;
    char* end = nullptr;
    value = std::strtod(name.c_str(), &end);
    return end != name.c_str() && end != nullptr && *end == '\0' && std::isfinite(value);
}

bool isRegularFile(const std::filesystem::path& path)
{
    std::error_code error;
    return std::filesystem::is_regular_file(path, error) && !error;
}

bool isSupportedPhaseFieldName(const std::string& name)
{
    static const std::regex phasePattern(R"(^(alpha|U|e|T|rho|k|epsilon|omega|nut|nuTilda)\.[A-Za-z_][A-Za-z0-9_.-]*$)");
    return std::regex_match(name, phasePattern);
}

bool isVelocityField(const std::string& name)
{
    return name == "U" || (name.rfind("U.", 0) == 0 && isSupportedPhaseFieldName(name));
}

bool isCompleteFieldFile(const std::filesystem::path& path)
{
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error) || error) return false;
    const auto size = std::filesystem::file_size(path, error);
    return !error && size > 0;
}

std::vector<std::string> readEulerianPhaseNames(const std::filesystem::path& metadata)
{
    std::vector<std::string> names;
    std::ifstream input(metadata, std::ios::binary);
    if (!input) return names;
    std::string line;
    while (std::getline(input, line)) {
        constexpr std::string_view prefix = "phase.";
        if (line.rfind(prefix, 0) != 0) continue;
        const auto equal = line.find('=');
        if (equal == std::string::npos || equal + 1U >= line.size()) continue;
        const std::string name = line.substr(equal + 1U);
        if (std::regex_match(name, std::regex(R"(^[A-Za-z_][A-Za-z0-9_.-]*$)")))
            names.push_back(name);
    }
    return names;
}

std::string readVofAlphaField(const std::filesystem::path& metadata)
{
    std::ifstream input(metadata, std::ios::binary);
    if (!input) return {};
    std::string line;
    while (std::getline(input, line)) {
        constexpr std::string_view prefix = "alpha_field=";
        if (line.rfind(prefix, 0) == 0) {
            const std::string field = line.substr(prefix.size());
            if (std::regex_match(field, std::regex(R"(^alpha\.[A-Za-z_][A-Za-z0-9_.-]*$)")))
                return field;
        }
    }
    return {};
}

std::string withoutFoamComments(std::string source)
{
    std::string result;
    result.reserve(source.size());
    bool lineComment = false;
    bool blockComment = false;
    for (std::size_t index = 0; index < source.size(); ++index) {
        const char current = source[index];
        const char next = index + 1 < source.size() ? source[index + 1] : '\0';
        if (lineComment) {
            if (current == '\n') { lineComment = false; result.push_back(current); }
            continue;
        }
        if (blockComment) {
            if (current == '*' && next == '/') { blockComment = false; ++index; }
            continue;
        }
        if (current == '/' && next == '/') { lineComment = true; ++index; continue; }
        if (current == '/' && next == '*') { blockComment = true; ++index; continue; }
        result.push_back(current);
    }
    return result;
}

bool hasEmptyBoundaryPatch(const std::filesystem::path& boundaryFile)
{
    std::ifstream input(boundaryFile, std::ios::binary);
    if (!input) return false;
    const std::string contents((std::istreambuf_iterator<char>(input)),
                                std::istreambuf_iterator<char>());
    const std::string text = withoutFoamComments(contents);
    std::size_t position = 0;
    while ((position = text.find("type", position)) != std::string::npos) {
        const bool leftBoundary = position == 0
            || !(std::isalnum(static_cast<unsigned char>(text[position - 1])) || text[position - 1] == '_');
        std::size_t value = position + 4;
        if (!leftBoundary) { position = value; continue; }
        while (value < text.size() && std::isspace(static_cast<unsigned char>(text[value]))) ++value;
        if (value >= text.size() || text[value] != 'e') { position = value; continue; }
        constexpr std::string_view emptyToken = "empty";
        if (text.compare(value, emptyToken.size(), emptyToken) != 0) { position = value; continue; }
        value += emptyToken.size();
        while (value < text.size() && std::isspace(static_cast<unsigned char>(text[value]))) ++value;
        if (value < text.size() && text[value] == ';') return true;
        position = value;
    }
    return false;
}

} // namespace

VisualizationCaseInspection inspectVisualizationCase(const std::filesystem::path& caseDirectory)
{
    VisualizationCaseInspection result;
    std::error_code error;
    const auto canonical = std::filesystem::weakly_canonical(caseDirectory, error);
    if (error || !std::filesystem::is_directory(canonical, error) || error) {
        result.error = "The selected path is not an accessible OpenFOAM case directory.";
        return result;
    }

    const std::filesystem::path controlDict = canonical / "system" / "controlDict";
    const std::filesystem::path polyMesh = canonical / "constant" / "polyMesh";
    if (!isRegularFile(controlDict)) {
        result.error = "The selected directory is missing system/controlDict.";
        return result;
    }
    for (const char* file : {"points", "faces", "owner", "neighbour", "boundary"}) {
        if (!isRegularFile(polyMesh / file)) {
            result.error = std::string("The selected case is missing constant/polyMesh/") + file + ".";
            return result;
        }
    }

    struct TimeEntry {
        double value;
        std::string name;
        std::filesystem::path path;
    };
    std::vector<TimeEntry> times;
    std::filesystem::directory_iterator iterator(canonical, error);
    const std::filesystem::directory_iterator end;
    for (; !error && iterator != end; iterator.increment(error)) {
        std::error_code typeError;
        if (!iterator->is_directory(typeError) || typeError) continue;
        const std::string name = iterator->path().filename().string();
        double value = 0.0;
        if (parseTimeName(name, value)) {
            times.push_back({value, name, iterator->path()});
        }
    }
    if (error) {
        result.error = "Unable to enumerate OpenFOAM time directories: " + error.message();
        return result;
    }
    if (times.empty()) {
        result.error = "No numeric OpenFOAM time directories were found in the selected case.";
        return result;
    }

    std::sort(times.begin(), times.end(), [](const TimeEntry& left, const TimeEntry& right) {
        if (left.value != right.value) return left.value < right.value;
        return left.name < right.name;
    });
    // OpenFOAM can create a numeric time directory before it has completed
    // writing all fields. Single-phase cases require U plus p/p_rgh; VOF also
    // requires its declared alpha field; Eulerian requires every phase alpha/U/e
    // field plus common p_rgh before live-follow advances.
    // If the newest frame is partial, retain the newest older complete frame.
    const auto eulerianPhases = readEulerianPhaseNames(canonical / "system" / "cfdw-eulerian.properties");
    const bool isWorkbenchEulerian = !eulerianPhases.empty();
    const std::string vofAlphaField = readVofAlphaField(canonical / "system" / "cfdw-vof.properties");
    const bool isWorkbenchVof = !vofAlphaField.empty();
    const TimeEntry* latest = nullptr;
    std::vector<std::string> latestFields;
    bool completeVelocityPressure = false;
    for (auto time = times.rbegin(); time != times.rend(); ++time) {
        std::vector<std::string> fields;
        for (const char* field : {"p", "p_rgh", "U", "k", "epsilon", "omega", "nut", "nuTilda", "rho", "T"}) {
            if (isCompleteFieldFile(time->path / field)) fields.emplace_back(field);
        }
        std::error_code fieldError;
        for (std::filesystem::directory_iterator fieldIt(time->path, fieldError), fieldEnd;
             !fieldError && fieldIt != fieldEnd; fieldIt.increment(fieldError)) {
            const auto fieldName = fieldIt->path().filename().string();
            if (isSupportedPhaseFieldName(fieldName) && isCompleteFieldFile(fieldIt->path()))
                fields.push_back(fieldName);
        }
        const bool hasPressure = isWorkbenchEulerian
            ? std::find(fields.begin(), fields.end(), "p_rgh") != fields.end()
            : (std::find(fields.begin(), fields.end(), "p") != fields.end()
                || std::find(fields.begin(), fields.end(), "p_rgh") != fields.end());
        bool completeFlowFields = false;
        if (isWorkbenchEulerian) {
            completeFlowFields = hasPressure;
            for (const auto& phase : eulerianPhases) {
                for (const auto& field : {"alpha." + phase, "U." + phase, "e." + phase}) {
                    if (std::find(fields.begin(), fields.end(), field) == fields.end())
                        completeFlowFields = false;
                }
            }
        } else {
            const bool hasVelocity = std::any_of(fields.begin(), fields.end(), [](const auto& field) {
                return isVelocityField(field);
            });
            const bool hasVofAlpha = !isWorkbenchVof
                || std::find(fields.begin(), fields.end(), vofAlphaField) != fields.end();
            completeFlowFields = hasVelocity && hasPressure && hasVofAlpha;
        }
        if (!fields.empty() && latest == nullptr) {
            latest = &*time;
            latestFields = fields;
        }
        if (completeFlowFields) {
            latest = &*time;
            latestFields = std::move(fields);
            completeVelocityPressure = true;
            break;
        }
    }
    if (latest == nullptr) {
        result.error = "No numeric time directory contains any supported result field (p, p_rgh, U, k, omega, epsilon, nut, nuTilda, rho, T, alpha.<phase> or other phase-qualified fields). The case may still be writing its first result.";
        return result;
    }

    VisualizationCaseInfo info;
    info.case_directory = canonical;
    info.foam_marker = canonical / (canonical.filename().string() + ".foam");
    info.latest_time_directory = latest->path;
    info.latest_time_name = latest->name;
    info.latest_time = latest->value;
    info.time_directory_count = times.size();
    info.is_two_dimensional = hasEmptyBoundaryPatch(polyMesh / "boundary");
    info.complete_velocity_pressure_fields = completeVelocityPressure;
    info.available_fields = std::move(latestFields);

    result.valid = true;
    result.info = std::move(info);
    return result;
}

} // namespace cfdworkbench::openfoam
