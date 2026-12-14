#include "backends/openfoam/post_processing.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <limits>
#include <map>
#include <regex>
#include <sstream>
#include <system_error>
#include <unordered_set>
#include <utility>

namespace cfdworkbench::openfoam {
namespace {

std::string lower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

std::string trim(std::string value)
{
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1U);
}

bool validFunctionObjectEntries(const std::string& source)
{
    if (source.size() > 64U * 1024U) return false;
    enum class State { Normal, Quoted, LineComment, BlockComment };
    State state = State::Normal;
    bool escaped = false;
    std::vector<char> stack;
    for (std::size_t i = 0; i < source.size(); ++i) {
        const char ch = source[i];
        const char next = i + 1U < source.size() ? source[i + 1U] : '\0';
        if (state == State::LineComment) {
            if (ch == '\n') state = State::Normal;
            continue;
        }
        if (state == State::BlockComment) {
            if (ch == '*' && next == '/') { state = State::Normal; ++i; }
            continue;
        }
        if (state == State::Quoted) {
            if (escaped) { escaped = false; continue; }
            if (ch == '\\') { escaped = true; continue; }
            if (ch == '\"') state = State::Normal;
            continue;
        }
        if (ch == '/' && next == '/') { state = State::LineComment; ++i; continue; }
        if (ch == '/' && next == '*') { state = State::BlockComment; ++i; continue; }
        if (ch == '\"') { state = State::Quoted; continue; }
        if (ch == '{' || ch == '(' || ch == '[') stack.push_back(ch);
        else if (ch == '}' || ch == ')' || ch == ']') {
            if (stack.empty()) return false;
            const char open = stack.back();
            stack.pop_back();
            if ((ch == '}' && open != '{') || (ch == ')' && open != '(')
                || (ch == ']' && open != '[')) return false;
        }
    }
    if (state == State::Quoted || state == State::BlockComment || !stack.empty()) return false;
    static const std::regex wrapper(R"((^|\n)\s*functions\s*\{)", std::regex::icase);
    return !std::regex_search(source, wrapper);
}

bool parseNumber(const std::string& token, double& value)
{
    try {
        std::size_t consumed = 0;
        value = std::stod(token, &consumed);
        return consumed == token.size() && std::isfinite(value);
    } catch (...) {
        return false;
    }
}

std::vector<double> parseNumericTokens(std::string line)
{
    // OpenFOAM represents vector/tensor values using parentheses. For export and
    // statistics we retain their scalar components as separate numeric columns.
    for (char& ch : line) {
        if (ch == '(' || ch == ')' || ch == ',' || ch == ';') ch = ' ';
    }
    std::istringstream input(line);
    std::vector<double> values;
    std::string token;
    while (input >> token) {
        double value = 0.0;
        if (!parseNumber(token, value)) return {};
        values.push_back(value);
    }
    return values;
}

std::vector<std::string> splitWords(const std::string& line)
{
    std::istringstream input(line);
    std::vector<std::string> result;
    std::string value;
    while (input >> value) result.push_back(value);
    return result;
}

std::string csvEscape(const std::string& text)
{
    if (text.find_first_of(",\"\r\n") == std::string::npos) return text;
    std::string escaped = "\"";
    for (char ch : text) {
        if (ch == '"') escaped += "\"\"";
        else escaped.push_back(ch);
    }
    escaped.push_back('"');
    return escaped;
}

std::string htmlEscape(const std::string& text)
{
    std::string result;
    result.reserve(text.size());
    for (char ch : text) {
        switch (ch) {
        case '&': result += "&amp;"; break;
        case '<': result += "&lt;"; break;
        case '>': result += "&gt;"; break;
        case '"': result += "&quot;"; break;
        case '\'': result += "&#39;"; break;
        default: result.push_back(ch); break;
        }
    }
    return result;
}

PostProcessingDataKind classify(const std::filesystem::path& relative)
{
    const std::string path = lower(relative.generic_string());
    const std::string filename = lower(relative.filename().string());
    if (path.find("boundaryflux") != std::string::npos || filename.find("massflow") != std::string::npos
        || filename.find("volumeflow") != std::string::npos || filename.find("patchflux") != std::string::npos
        || path.find("cfdwflowinlet") != std::string::npos || path.find("cfdwflowoutlet") != std::string::npos)
        return PostProcessingDataKind::BoundaryFlow;
    if (path.find("probes/") != std::string::npos || path.find("probe/") != std::string::npos
        || path.find("pointprobes/") != std::string::npos)
        return PostProcessingDataKind::PointProbe;
    if (path.find("sets/") != std::string::npos || filename.find(".xy") != std::string::npos
        || path.find("linesamples/") != std::string::npos)
        return PostProcessingDataKind::LineProbe;
    if (path.find("surfaces/") != std::string::npos
        || path.find("surfacefieldvalue") != std::string::npos
        || path.find("surfaceaverage") != std::string::npos
        || path.find("surfaceintegral") != std::string::npos
        || path.find("pressuredrop") != std::string::npos
        || filename.find("areaintegrate") != std::string::npos
        || filename.find("areaaverage") != std::string::npos)
        return PostProcessingDataKind::SurfaceIntegral;
    if (path.find("volumes/") != std::string::npos
        || path.find("volfieldvalue") != std::string::npos
        || path.find("volumeaverage") != std::string::npos
        || path.find("volumeintegral") != std::string::npos
        || path.find("volintegrate") != std::string::npos
        || path.find("volaverage") != std::string::npos)
        return PostProcessingDataKind::VolumeIntegral;
    if (path.find("forcecoeff") != std::string::npos || path.find("cfdwforces") != std::string::npos
        || filename.find("coefficient") != std::string::npos || filename.find("forces") != std::string::npos
        || filename.find("force.dat") != std::string::npos)
        return PostProcessingDataKind::Force;
    return PostProcessingDataKind::TimeHistory;
}

std::string tableName(const std::filesystem::path& relative)
{
    std::string name;
    for (const auto& part : relative) {
        if (!name.empty()) name += " / ";
        name += part.string();
    }
    return name;
}

PostProcessingTable parseTable(const std::filesystem::path& file,
                               const std::filesystem::path& root,
                               const std::string& contents,
                               std::size_t maxRows)
{
    PostProcessingTable table;
    std::error_code error;
    auto relative = std::filesystem::relative(file, root, error);
    if (error) relative = file.filename();
    table.relative_path = relative.generic_string();
    table.name = tableName(relative);
    table.kind = classify(relative);
    table.x_axis_label = table.kind == PostProcessingDataKind::LineProbe ? "Coordinate / sample" : "Time";

    std::istringstream stream(contents);
    std::string line;
    std::vector<std::string> header;
    bool firstContentLine = true;
    while (std::getline(stream, line) && table.rows.size() < maxRows) {
        const std::string cleaned = trim(line);
        if (cleaned.empty()) continue;
        if (cleaned.front() == '#') {
            const auto words = splitWords(trim(cleaned.substr(1U)));
            if (!words.empty() && lower(words.front()) == "time") header = words;
            else if (words.size() > 1U
                     && (lower(words.front()) == "x" || lower(words.front()) == "distance")) {
                // lineSampler/sets headers are often x y z U; the numeric U vector
                // is flattened into three scalar components below.
                header = words;
            } else if (words.size() > 1U && lower(words.front()).find("probe") == 0U) {
                // Probe coordinate comments are metadata, not column labels.
            }
            continue;
        }
        const auto values = parseNumericTokens(cleaned);
        if (values.size() < 2U) {
            // CSV with a textual header is supported for user-exported tables.
            if (firstContentLine) {
                auto words = splitWords(cleaned);
                if (words.size() > 1U) header = std::move(words);
            }
            firstContentLine = false;
            continue;
        }
        firstContentLine = false;
        table.rows.push_back(values);
    }

    // A solver may append to forces.dat while this background reader is
    // scanning it. In that case the final physical line can be only partially
    // written. Keep the dominant complete row width and discard only rows that
    // do not match it; never throw away the already completed force history
    // just because the newest line was observed mid-write.
    std::map<std::size_t, std::size_t> widthCounts;
    std::size_t width = 0U;
    std::size_t mostFrequentWidth = 0U;
    for (const auto& row : table.rows) {
        if (row.size() <= 1U) continue;
        const std::size_t count = ++widthCounts[row.size()];
        if (count > mostFrequentWidth) {
            mostFrequentWidth = count;
            width = row.size();
        }
    }
    if (width <= 1U) {
        table.rows.clear();
        return table;
    }
    table.rows.erase(std::remove_if(table.rows.begin(), table.rows.end(),
        [width](const std::vector<double>& row) { return row.size() != width; }), table.rows.end());
    if (table.rows.empty()) return table;

    // OpenFOAM writes vector columns as parenthesised triples, while its
    // commented headers generally name the vector only once (for example U).
    // Expand known vector labels to match the flattened numeric components.
    if (!header.empty()) {
        std::vector<std::string> expanded;
        for (const auto& name : header) {
            const auto key = lower(name);
            if (key == "u" || key == "umf" || key == "umean") {
                expanded.push_back(name + "x");
                expanded.push_back(name + "y");
                expanded.push_back(name + "z");
            } else {
                expanded.push_back(name);
            }
        }
        if (expanded.size() == width) header = std::move(expanded);
    }
    if (!header.empty() && header.size() == width) {
        table.columns = std::move(header);
    } else {
        table.columns.reserve(width);
        table.columns.emplace_back(table.x_axis_label);
        for (std::size_t index = 1; index < width; ++index) {
            table.columns.push_back("Value " + std::to_string(index));
        }
    }

    // `forceCoeffs` writes Time, Cd, Cs, Cl and three moment coefficients.
    // Keep this distinct from the vector tuples emitted by the `forces` object.
    const auto sourcePath = lower(table.relative_path);
    if (table.kind == PostProcessingDataKind::Force && width == 7U
        && (sourcePath.find("forcecoeff") != std::string::npos
            || sourcePath.find("coefficient") != std::string::npos)) {
        table.columns = {"Time", "Cd", "Cs", "Cl", "CmRoll", "CmPitch", "CmYaw"};
    }
    // OpenFOAM Foundation 14 stores CofR in commented file metadata, NOT as a
    // numeric row column. With porosity disabled, a forces.dat row is Time plus
    // pressure/viscous force and moment vectors (13 numeric columns). With
    // porosity enabled it adds porous force and moment vectors (19 columns).
    // Keep legacy exports that include CofR as a row vector (16/22 columns)
    // for backward compatibility.
    const bool isForceCoeffs = sourcePath.find("forcecoeff") != std::string::npos
        || sourcePath.find("coefficient") != std::string::npos;
    if (table.kind == PostProcessingDataKind::Force && !isForceCoeffs && width == 19U) {
        table.columns = {
            "Time",
            "Pressure Fx", "Pressure Fy", "Pressure Fz",
            "Viscous Fx", "Viscous Fy", "Viscous Fz",
            "Porous Fx", "Porous Fy", "Porous Fz",
            "Pressure Mx", "Pressure My", "Pressure Mz",
            "Viscous Mx", "Viscous My", "Viscous Mz",
            "Porous Mx", "Porous My", "Porous Mz"};
    } else if (table.kind == PostProcessingDataKind::Force && !isForceCoeffs && width == 13U) {
        table.columns = {
            "Time",
            "Pressure Fx", "Pressure Fy", "Pressure Fz",
            "Viscous Fx", "Viscous Fy", "Viscous Fz",
            "Pressure Mx", "Pressure My", "Pressure Mz",
            "Viscous Mx", "Viscous My", "Viscous Mz"};
    } else if (table.kind == PostProcessingDataKind::Force && !isForceCoeffs && width == 16U) {
        table.columns = {
            "Time", "CofR x", "CofR y", "CofR z",
            "Pressure Fx", "Pressure Fy", "Pressure Fz",
            "Viscous Fx", "Viscous Fy", "Viscous Fz",
            "Pressure Mx", "Pressure My", "Pressure Mz",
            "Viscous Mx", "Viscous My", "Viscous Mz"};
    } else if (table.kind == PostProcessingDataKind::Force && !isForceCoeffs && width == 22U) {
        table.columns = {
            "Time", "CofR x", "CofR y", "CofR z",
            "Pressure Fx", "Pressure Fy", "Pressure Fz",
            "Viscous Fx", "Viscous Fy", "Viscous Fz",
            "Porous Fx", "Porous Fy", "Porous Fz",
            "Pressure Mx", "Pressure My", "Pressure Mz",
            "Viscous Mx", "Viscous My", "Viscous Mz",
            "Porous Mx", "Porous My", "Porous Mz"};
    } else if (table.kind == PostProcessingDataKind::Force && !isForceCoeffs && width == 10U) {
        // Compatibility with previously exported third-party force tables.
        table.columns = {"Time", "Pressure Fx", "Pressure Fy", "Pressure Fz",
                         "Viscous Fx", "Viscous Fy", "Viscous Fz",
                         "Porous Fx", "Porous Fy", "Porous Fz"};
    } else if (table.kind == PostProcessingDataKind::Force && !isForceCoeffs && width == 7U) {
        // Compatibility with older compact pressure/viscous force tables.
        table.columns = {"Time", "Pressure Fx", "Pressure Fy", "Pressure Fz",
                         "Viscous Fx", "Viscous Fy", "Viscous Fz"};
    }
    return table;
}

bool validFoamWord(const std::string& word)
{
    if (word.empty() || !(std::isalpha(static_cast<unsigned char>(word.front())) || word.front() == '_')) return false;
    return std::all_of(word.begin() + 1, word.end(), [](unsigned char ch) {
        return std::isalnum(ch) != 0 || ch == '_';
    });
}

// OpenFOAM field objects can be phase-qualified (for example U.water,
// alpha.air or rho.solid). Patch names remain unqualified words and continue
// to use validFoamWord(). Each dotted field-name component must itself be a
// valid word; this deliberately rejects empty components and path separators.
bool validFoamFieldName(const std::string& field)
{
    if (field.empty()) return false;
    std::size_t componentStart = 0;
    while (componentStart < field.size()) {
        const auto componentEnd = field.find('.', componentStart);
        const auto end = componentEnd == std::string::npos ? field.size() : componentEnd;
        if (end == componentStart) return false;
        const auto first = static_cast<unsigned char>(field[componentStart]);
        if (!(std::isalpha(first) != 0 || first == '_')) return false;
        for (std::size_t i = componentStart + 1; i < end; ++i) {
            const auto ch = static_cast<unsigned char>(field[i]);
            if (!(std::isalnum(ch) != 0 || ch == '_')) return false;
        }
        if (componentEnd == std::string::npos) return true;
        componentStart = componentEnd + 1;
    }
    return false;
}

std::string foamVector(const std::array<double, 3>& value)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(17) << '(' << value[0] << ' ' << value[1] << ' ' << value[2] << ')';
    return out.str();
}

bool finiteVector(const std::array<double, 3>& value)
{
    return std::all_of(value.begin(), value.end(), [](double v) { return std::isfinite(v); });
}

bool nonzeroVector(const std::array<double, 3>& value)
{
    return finiteVector(value) && (std::abs(value[0]) + std::abs(value[1]) + std::abs(value[2]) > 1e-14);
}

std::string foamWords(const std::vector<std::string>& words)
{
    std::string result = "(";
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (i) result += ' ';
        result += words[i];
    }
    result += ')';
    return result;
}

std::string renderPostProcessingDictionary(const OpenFoamPostProcessingSetup& setup)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "FoamFile\n{\n    version 2.0;\n    format ascii;\n    class dictionary;\n    object cfdworkbenchPostProcessingDict;\n}\n\n";
    const std::string fluxOperation = setup.flow_field == "U" ? "areaNormalIntegrate" : "orientedSum";
    // Foundation 14 foamPostProcess loads the fields declared by each selected
    // function object's fields() contract. The readFields function object is not
    // a supported foamPostProcess function type and triggers an "Unknown function
    // type readFields" fatal error, so keep field lists on the sampling objects
    // themselves and do not inject a standalone readFields entry here.
    if (!setup.probe_locations.empty()) {
        out << "    cfdwPointProbes\n    {\n"
            << "        type probes;\n        libs (\"libsampling.so\");\n        writeControl writeTime;\n"
            << "        interpolationScheme cellPoint;\n        fields " << foamWords(setup.fields) << ";\n"
            << "        probeLocations\n        (\n";
        for (const auto& point : setup.probe_locations) out << "            " << foamVector(point) << "\n";
        out << "        );\n    }\n\n";
    }
    if (setup.line_sampling_enabled) {
        out << "    cfdwLineSamples\n    {\n"
            << "        type sets;\n        libs (\"libsampling.so\");\n        writeControl writeTime;\n"
            << "        setFormat raw;\n        interpolationScheme cellPoint;\n"
            << "        fields " << foamWords(setup.fields) << ";\n"
            << "        sets\n        {\n            centreline\n            {\n"
            << "                type uniform;\n                axis distance;\n"
            << "                start " << foamVector(setup.line_start) << ";\n"
            << "                end " << foamVector(setup.line_end) << ";\n"
            << "                nPoints " << setup.line_points << ";\n"
            << "            }\n        }\n    }\n\n";
    }
    if (setup.volume_statistics_enabled) {
        out << "    cfdwVolumeAverage\n    {\n"
            << "        type volFieldValue;\n        libs (\"libfieldFunctionObjects.so\");\n"
            << "        writeControl writeTime;\n        log true;\n        writeFields false;\n"
            << "        cellZone all;\n        operation volAverage;\n"
            << "        fields " << foamWords(setup.fields) << ";\n    }\n\n"
            << "    cfdwVolumeIntegral\n    {\n"
            << "        type volFieldValue;\n        libs (\"libfieldFunctionObjects.so\");\n"
            << "        writeControl writeTime;\n        log true;\n        writeFields false;\n"
            << "        cellZone all;\n        operation volIntegrate;\n"
            << "        fields " << foamWords(setup.fields) << ";\n    }\n\n";
    }
    if (!setup.surface_patch.empty()) {
        out << "    cfdwSurfaceAverage\n    {\n"
            << "        type surfaceFieldValue;\n        libs (\"libfieldFunctionObjects.so\");\n"
            << "        writeControl writeTime;\n        log true;\n        writeFields false;\n"
            << "        patch " << setup.surface_patch << ";\n        operation areaAverage;\n"
            << "        fields " << foamWords(setup.fields) << ";\n    }\n\n"
            << "    cfdwSurfaceIntegral\n    {\n"
            << "        type surfaceFieldValue;\n        libs (\"libfieldFunctionObjects.so\");\n"
            << "        writeControl writeTime;\n        log true;\n        writeFields false;\n"
            << "        patch " << setup.surface_patch << ";\n        operation areaIntegrate;\n"
            << "        fields " << foamWords(setup.fields) << ";\n    }\n\n";
    }
    if (!setup.flow_patch.empty()) {
        out << "    cfdwBoundaryFlux\n    {\n"
            << "        type surfaceFieldValue;\n        libs (\"libfieldFunctionObjects.so\");\n"
            << "        writeControl writeTime;\n        log true;\n        writeFields false;\n"
            << "        patch " << setup.flow_patch << ";\n        operation " << fluxOperation << ";\n"
            << "        fields (" << setup.flow_field << ");\n    }\n\n";
    }
    if (!setup.flow_inlet_patch.empty() && !setup.flow_outlet_patch.empty()) {
        for (const auto& entry : {std::pair<const char*, const std::string*>("Inlet", &setup.flow_inlet_patch),
                                  std::pair<const char*, const std::string*>("Outlet", &setup.flow_outlet_patch)}) {
            out << "    cfdwFlow" << entry.first << "\n    {\n"
                << "        type surfaceFieldValue;\n        libs (\"libfieldFunctionObjects.so\");\n"
                << "        writeControl writeTime;\n        log true;\n        writeFields false;\n"
                << "        patch " << *entry.second << ";\n        operation " << fluxOperation << ";\n"
                << "        fields (" << setup.flow_field << ");\n    }\n\n";
        }
    }
    if (!setup.pressure_inlet_patch.empty() && !setup.pressure_outlet_patch.empty()) {
        for (const auto& entry : {std::pair<const char*, const std::string*>("Inlet", &setup.pressure_inlet_patch),
                                  std::pair<const char*, const std::string*>("Outlet", &setup.pressure_outlet_patch)}) {
            out << "    cfdwPressureDrop" << entry.first << "\n    {\n"
                << "        type surfaceFieldValue;\n        libs (\"libfieldFunctionObjects.so\");\n"
                << "        writeControl writeTime;\n        log true;\n        writeFields false;\n"
                << "        patch " << *entry.second << ";\n        operation areaAverage;\n"
                << "        fields (" << setup.pressure_field << ");\n    }\n\n";
        }
    }
    if (!setup.force_patches.empty()) {
        const auto writeForceFields = [&out, &setup]() {
            out << "        p " << setup.force_pressure_field << ";\n"
                << "        U " << setup.force_velocity_field << ";\n"
                << "        rho " << setup.force_density_field << ";\n";
            if (!setup.force_phase.empty()) out << "        phase " << setup.force_phase << ";\n";
        };
        out << "    cfdwForces\n    {\n"
            << "        type forces;\n        libs (\"libforces.so\");\n"
            << "        writeControl writeTime;\n        log true;\n"
            << "        patches " << foamWords(setup.force_patches) << ";\n";
        writeForceFields();
        if (setup.force_density_field == "rhoInf")
            out << "        rhoInf " << std::setprecision(17) << setup.reference_density << ";\n";
        out << "        CofR " << foamVector(setup.centre_of_rotation) << ";\n"
            << "    }\n\n"
            << "    cfdwForceCoeffs\n    {\n"
            << "        type forceCoeffs;\n        libs (\"libforces.so\");\n"
            << "        writeControl writeTime;\n        log true;\n"
            << "        patches " << foamWords(setup.force_patches) << ";\n";
        writeForceFields();
        out << "        rhoInf " << std::setprecision(17) << setup.reference_density << ";\n"
            << "        dragDir " << foamVector(setup.drag_direction) << ";\n"
            << "        liftDir " << foamVector(setup.lift_direction) << ";\n"
            << "        pitchAxis " << foamVector(setup.pitch_axis) << ";\n"
            << "        magUInf " << setup.reference_velocity << ";\n"
            << "        lRef " << setup.reference_length << ";\n"
            << "        Aref " << setup.reference_area << ";\n"
            << "        CofR " << foamVector(setup.centre_of_rotation) << ";\n"
            << "    }\n\n";
    }
    if (!trim(setup.user_function_objects).empty()) {
        out << "    // User-defined Foundation 14 function objects\n"
            << setup.user_function_objects << "\n\n";
    }
    return out.str();
}

std::string renderPostProcessingRunner()
{
    return R"script(#!/usr/bin/env bash
set -euo pipefail
case_root="$(pwd -P)"
dict_rel="system/cfdworkbenchPostProcessingDict"
if [[ ! -s "$case_root/$dict_rel" ]]; then
  echo "CFD Workbench: generated post-processing dictionary is missing or empty: $dict_rel" >&2
  exit 2
fi
if ! command -v foamPostProcess >/dev/null 2>&1; then
  echo "CFD Workbench: foamPostProcess was not found in the active OpenFOAM environment." >&2
  exit 3
fi
stage_root="$(mktemp -d /tmp/cfdw-m9-post.XXXXXX)"
stage_case="$stage_root/case"
cleanup() { local status=$?; trap - EXIT; rm -rf -- "$stage_root"; exit "$status"; }
trap cleanup EXIT
mkdir -p -- "$stage_case/system" "$stage_case/constant"
cp -a -- "$case_root/system/." "$stage_case/system/"
cp -a -- "$case_root/constant/." "$stage_case/constant/"
for entry in "$case_root"/*; do
  [[ -d "$entry" ]] || continue
  name=${entry##*/}
  if [[ "$name" =~ ^([0-9]+([.][0-9]*)?|[.][0-9]+)([eE][+-]?[0-9]+)?$ ]]; then
    cp -a -- "$entry" "$stage_case/$name"
  fi
done
if [[ "$stage_case" == *[[:space:]]* ]]; then
  echo "CFD Workbench: temporary post-processing path unexpectedly contains whitespace." >&2
  exit 4
fi
cd -- "$stage_case"
echo "CFD Workbench: running Foundation 14 foamPostProcess from Linux-native /tmp staging."
set +e
foamPostProcess -dict "$dict_rel" "$@"
status=$?
set -e
if [[ -d "$stage_case/postProcessing" ]]; then
  mkdir -p -- "$case_root/postProcessing"
  for result in "$stage_case"/postProcessing/cfdw*; do
    [[ -e "$result" ]] || continue
    cp -a -- "$result" "$case_root/postProcessing/"
  done
fi
if [[ $status -ne 0 ]]; then
  echo "CFD Workbench: foamPostProcess failed with exit code $status; generated partial cfdw* outputs were copied back for diagnosis." >&2
  exit "$status"
fi
echo "CFD Workbench: generated cfdw* post-processing outputs were copied back to the original case."
)script";
}

std::string readTextFile(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Unable to read " + path.string());
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

std::filesystem::path createBackupPath(const std::filesystem::path& source)
{
    auto backup = source;
    backup += ".cfdworkbench.bak";
    for (unsigned index = 1; std::filesystem::exists(backup); ++index) {
        backup = source;
        backup += ".cfdworkbench." + std::to_string(index) + ".bak";
    }
    return backup;
}

void writeTextAtomically(const std::filesystem::path& path, const std::string& contents)
{
    auto temporary = path;
    temporary += ".cfdworkbench.tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("Unable to create temporary file " + temporary.string());
        output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        output.flush();
        if (!output) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw std::runtime_error("Unable to write temporary file " + temporary.string());
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error) {
        // Windows does not replace an existing destination on rename. Preserve it
        // with a backup before retrying the atomic rename.
        if (std::filesystem::exists(path)) {
            const auto backup = createBackupPath(path);
            std::filesystem::copy_file(path, backup, std::filesystem::copy_options::none, error);
            if (error) throw std::runtime_error("Unable to back up " + path.string() + ": " + error.message());
            std::filesystem::remove(path, error);
            if (error) throw std::runtime_error("Unable to replace " + path.string() + ": " + error.message());
        }
        std::filesystem::rename(temporary, path, error);
        if (error) throw std::runtime_error("Unable to commit " + path.string() + ": " + error.message());
    }
}

std::optional<std::pair<std::size_t, std::size_t>> findDictionaryBlock(
    const std::string& text, const std::string& keyword)
{
    bool quoted = false;
    bool escaped = false;
    bool lineComment = false;
    bool blockComment = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        const char next = i + 1U < text.size() ? text[i + 1U] : '\0';
        if (lineComment) { if (ch == '\n') lineComment = false; continue; }
        if (blockComment) { if (ch == '*' && next == '/') { blockComment = false; ++i; } continue; }
        if (quoted) {
            if (escaped) { escaped = false; continue; }
            if (ch == '\\') { escaped = true; continue; }
            if (ch == '"') quoted = false;
            continue;
        }
        if (ch == '/' && next == '/') { lineComment = true; ++i; continue; }
        if (ch == '/' && next == '*') { blockComment = true; ++i; continue; }
        if (ch == '"') { quoted = true; continue; }
        if (std::isalpha(static_cast<unsigned char>(ch)) || ch == '_') {
            const std::size_t start = i;
            while (i + 1U < text.size()) {
                const char tokenCh = text[i + 1U];
                if (!std::isalnum(static_cast<unsigned char>(tokenCh)) && tokenCh != '_') break;
                ++i;
            }
            if (text.compare(start, i - start + 1U, keyword) != 0) continue;
            std::size_t open = i + 1U;
            while (open < text.size() && std::isspace(static_cast<unsigned char>(text[open]))) ++open;
            if (open >= text.size() || text[open] != '{') continue;
            int depth = 0;
            bool innerQuoted = false, innerEscaped = false, innerLineComment = false, innerBlockComment = false;
            for (std::size_t j = open; j < text.size(); ++j) {
                const char current = text[j];
                const char following = j + 1U < text.size() ? text[j + 1U] : '\0';
                if (innerLineComment) { if (current == '\n') innerLineComment = false; continue; }
                if (innerBlockComment) { if (current == '*' && following == '/') { innerBlockComment = false; ++j; } continue; }
                if (innerQuoted) {
                    if (innerEscaped) { innerEscaped = false; continue; }
                    if (current == '\\') { innerEscaped = true; continue; }
                    if (current == '"') innerQuoted = false;
                    continue;
                }
                if (current == '/' && following == '/') { innerLineComment = true; ++j; continue; }
                if (current == '/' && following == '*') { innerBlockComment = true; ++j; continue; }
                if (current == '"') { innerQuoted = true; continue; }
                if (current == '{') ++depth;
                else if (current == '}' && --depth == 0) return std::make_pair(open, j);
            }
            throw std::runtime_error("The controlDict functions dictionary has unbalanced braces.");
        }
    }
    return std::nullopt;
}

void installLiveFunctionObjects(const std::filesystem::path& systemDirectory,
                                const std::string& renderedDictionary)
{
    const auto controlDict = systemDirectory / "controlDict";
    if (!std::filesystem::is_regular_file(controlDict))
        throw std::runtime_error("Live monitors require system/controlDict in the generated OpenFOAM case.");

    const auto separator = renderedDictionary.find("\n\n");
    if (separator == std::string::npos)
        throw std::runtime_error("Generated function-object dictionary header is malformed.");
    std::string entries = trim(renderedDictionary.substr(separator + 2U));
    // Older M17 projects may contain the legacy cfdwReadFields entry. Do not
    // install it into a live controlDict: the solver already owns its fields, and
    // Foundation 14 foamPostProcess resolves required fields from the selected
    // function objects without this unsupported standalone function-object type.
    if (const auto readFieldsBlock = findDictionaryBlock(entries, "cfdwReadFields")) {
        const auto entryStart = entries.rfind("cfdwReadFields", readFieldsBlock->first);
        if (entryStart != std::string::npos) {
            std::size_t entryEnd = readFieldsBlock->second + 1U;
            while (entryEnd < entries.size() && (entries[entryEnd] == '\r' || entries[entryEnd] == '\n')) ++entryEnd;
            entries.erase(entryStart, entryEnd - entryStart);
        }
    }
    entries = trim(entries);
    // An intentionally empty live dictionary disables Workbench-owned monitors while
    // retaining the include line; unrelated user function objects remain untouched.

    const auto liveDictionary = systemDirectory / "cfdworkbenchFunctionObjects";
    std::string controlContents = readTextFile(controlDict);
    const std::string includeLine = "#include \"cfdworkbenchFunctionObjects\"";
    const auto functionsBlock = findDictionaryBlock(controlContents, "functions");
    if (controlContents.find(includeLine) == std::string::npos) {
        if (functionsBlock) {
            controlContents.insert(functionsBlock->second, "\n    " + includeLine + "\n");
        } else {
            if (!controlContents.empty() && controlContents.back() != '\n') controlContents.push_back('\n');
            controlContents += "\nfunctions\n{\n    " + includeLine + "\n}\n";
        }
    }

    // Preserve pre-existing controlDict and live function-object files before replacing them.
    const bool liveDictionaryPreviouslyExisted = std::filesystem::is_regular_file(liveDictionary);
    const auto liveBackup = createBackupPath(liveDictionary);
    if (liveDictionaryPreviouslyExisted) {
        std::error_code copyError;
        std::filesystem::copy_file(liveDictionary, liveBackup, std::filesystem::copy_options::none, copyError);
        if (copyError) throw std::runtime_error("Unable to back up existing CFD Workbench function objects: " + copyError.message());
    }
    const auto controlBackup = createBackupPath(controlDict);
    {
        std::error_code copyError;
        std::filesystem::copy_file(controlDict, controlBackup, std::filesystem::copy_options::none, copyError);
        if (copyError) throw std::runtime_error("Unable to back up system/controlDict: " + copyError.message());
    }
    try {
        writeTextAtomically(liveDictionary, entries + "\n");
        writeTextAtomically(controlDict, controlContents);
    } catch (...) {
        std::error_code ignored;
        std::filesystem::copy_file(controlBackup, controlDict, std::filesystem::copy_options::overwrite_existing, ignored);
        if (liveDictionaryPreviouslyExisted && std::filesystem::is_regular_file(liveBackup)) {
            ignored.clear();
            std::filesystem::copy_file(liveBackup, liveDictionary, std::filesystem::copy_options::overwrite_existing, ignored);
        } else {
            ignored.clear();
            std::filesystem::remove(liveDictionary, ignored);
        }
        throw;
    }
}

} // namespace

std::string postProcessingDataKindName(PostProcessingDataKind kind)
{
    switch (kind) {
    case PostProcessingDataKind::PointProbe: return "Point probe";
    case PostProcessingDataKind::LineProbe: return "Line probe";
    case PostProcessingDataKind::SurfaceIntegral: return "Surface integration";
    case PostProcessingDataKind::VolumeIntegral: return "Volume integration";
    case PostProcessingDataKind::Force: return "Force / moment";
    case PostProcessingDataKind::BoundaryFlow: return "Boundary flow";
    case PostProcessingDataKind::FlowBalance: return "Flow balance";
    case PostProcessingDataKind::ResidualHistory: return "Residual history";
    case PostProcessingDataKind::ContinuityHistory: return "Continuity history";
    case PostProcessingDataKind::PressureDrop: return "Pressure drop";
    case PostProcessingDataKind::TimeHistory: return "Time history";
    default: return "Other";
    }
}

OpenFoamPostProcessingSetupResult writeOpenFoamPostProcessingSetup(
    const std::filesystem::path& caseDirectory, const OpenFoamPostProcessingSetup& setup)
{
    OpenFoamPostProcessingSetupResult result;
    try {
        std::error_code error;
        const auto canonical = std::filesystem::weakly_canonical(caseDirectory, error);
        if (error || !std::filesystem::is_directory(canonical, error) || error) {
            throw std::runtime_error("The selected OpenFOAM case directory is not accessible.");
        }
        const auto systemDirectory = canonical / "system";
        if (!std::filesystem::is_directory(systemDirectory, error) || error) {
            throw std::runtime_error("The selected directory does not contain system/. Open or generate an OpenFOAM case first.");
        }
        const bool fieldSamplingRequested = !setup.probe_locations.empty()
            || setup.line_sampling_enabled || setup.volume_statistics_enabled || !setup.surface_patch.empty();
        if (fieldSamplingRequested && setup.fields.empty())
            throw std::runtime_error("At least one field is required for probe, line, surface or volume data.");
        if (setup.fields.size() > 32U) throw std::runtime_error("At most 32 fields can be configured in one post-processing setup.");
        for (const auto& field : setup.fields)
            if (!validFoamFieldName(field)) throw std::runtime_error("Invalid OpenFOAM field name: " + field);
        if (setup.probe_locations.size() > 256U) throw std::runtime_error("At most 256 point probes can be configured.");
        for (const auto& point : setup.probe_locations)
            if (!finiteVector(point)) throw std::runtime_error("Probe coordinates must all be finite.");
        if (setup.line_sampling_enabled) {
            if (!finiteVector(setup.line_start) || !finiteVector(setup.line_end))
                throw std::runtime_error("Line sample start/end coordinates must be finite.");
            if (setup.line_points < 2U || setup.line_points > 100000U)
                throw std::runtime_error("Line sample count must be between 2 and 100000.");
            const double length = std::abs(setup.line_end[0] - setup.line_start[0])
                + std::abs(setup.line_end[1] - setup.line_start[1])
                + std::abs(setup.line_end[2] - setup.line_start[2]);
            if (length < 1e-14) throw std::runtime_error("Line sample start and end must be different points.");
        }
        if (!setup.surface_patch.empty() && !validFoamWord(setup.surface_patch))
            throw std::runtime_error("Invalid surface patch name.");
        if (!setup.flow_patch.empty() && !validFoamWord(setup.flow_patch))
            throw std::runtime_error("Invalid boundary-flow patch name.");
        static const std::regex phaseMassFlux(R"(^alphaRhoPhi\.[A-Za-z_][A-Za-z0-9_.-]*$)");
        if (setup.flow_field != "U" && setup.flow_field != "phi" && setup.flow_field != "rhoPhi"
            && !std::regex_match(setup.flow_field, phaseMassFlux))
            throw std::runtime_error("Flow field must be U, phi, rhoPhi or alphaRhoPhi.<phase> (phase mass flux).");
        if (setup.pressure_field != "p" && setup.pressure_field != "p_rgh")
            throw std::runtime_error("Pressure field must be p or p_rgh.");
        if (!setup.flow_inlet_patch.empty() && !validFoamWord(setup.flow_inlet_patch))
            throw std::runtime_error("Invalid inlet flow patch name.");
        if (!setup.flow_outlet_patch.empty() && !validFoamWord(setup.flow_outlet_patch))
            throw std::runtime_error("Invalid outlet flow patch name.");
        if (setup.flow_inlet_patch.empty() != setup.flow_outlet_patch.empty())
            throw std::runtime_error("Configure both inlet and outlet flow patches, or leave both empty.");
        if (!setup.pressure_inlet_patch.empty() && !validFoamWord(setup.pressure_inlet_patch))
            throw std::runtime_error("Invalid inlet pressure patch name.");
        if (!setup.pressure_outlet_patch.empty() && !validFoamWord(setup.pressure_outlet_patch))
            throw std::runtime_error("Invalid outlet pressure patch name.");
        if (setup.pressure_inlet_patch.empty() != setup.pressure_outlet_patch.empty())
            throw std::runtime_error("Pressure-drop analysis requires both inlet and outlet patches.");
        if (setup.user_function_objects.size() > 64U * 1024U)
            throw std::runtime_error("User-defined function-object entries exceed the 64 KiB size limit.");
        if (!trim(setup.user_function_objects).empty()
            && !validFunctionObjectEntries(setup.user_function_objects))
            throw std::runtime_error("User-defined function objects have unbalanced dictionary delimiters, an unterminated comment/string, or an outer functions{} wrapper. Enter valid Foundation 14 function-object entries only.");
        if (!validFoamFieldName(setup.force_pressure_field)) throw std::runtime_error("Invalid force pressure field name.");
        if (!validFoamFieldName(setup.force_velocity_field)) throw std::runtime_error("Invalid force velocity field name.");
        if (setup.force_density_field != "rhoInf" && !validFoamFieldName(setup.force_density_field))
            throw std::runtime_error("Invalid force density field name.");
        if (!setup.force_phase.empty() && !validFoamWord(setup.force_phase))
            throw std::runtime_error("Invalid force phase name.");
        if (setup.force_patches.size() > 64U) throw std::runtime_error("At most 64 force patches can be selected.");
        for (const auto& patch : setup.force_patches)
            if (!validFoamWord(patch)) throw std::runtime_error("Invalid force patch name: " + patch);
        if (!setup.force_patches.empty()) {
            if (!std::isfinite(setup.reference_density) || setup.reference_density <= 0.0
                || !std::isfinite(setup.reference_velocity) || setup.reference_velocity <= 0.0
                || !std::isfinite(setup.reference_length) || setup.reference_length <= 0.0
                || !std::isfinite(setup.reference_area) || setup.reference_area <= 0.0)
                throw std::runtime_error("Force coefficient reference density, velocity, length and area must be finite and greater than zero.");
            if (!nonzeroVector(setup.drag_direction) || !nonzeroVector(setup.lift_direction)
                || !nonzeroVector(setup.pitch_axis) || !finiteVector(setup.centre_of_rotation))
                throw std::runtime_error("Force directions/axes must be finite and non-zero; centre of rotation must be finite.");
        }
        if (setup.probe_locations.empty() && !setup.line_sampling_enabled && !setup.volume_statistics_enabled
            && setup.surface_patch.empty() && setup.flow_patch.empty()
            && setup.flow_inlet_patch.empty() && setup.flow_outlet_patch.empty()
            && setup.force_patches.empty() && setup.pressure_inlet_patch.empty()
            && trim(setup.user_function_objects).empty() && !setup.install_live_function_objects)
            throw std::runtime_error("Enable at least one post-processing operation before generating the setup.");

        result.dictionary_file = systemDirectory / "cfdworkbenchPostProcessingDict";
        result.runner_script = systemDirectory / "cfdw-postprocess.sh";
        const bool dictionaryPreviouslyExisted = std::filesystem::is_regular_file(result.dictionary_file);
        const bool runnerPreviouslyExisted = std::filesystem::is_regular_file(result.runner_script);
        if ((dictionaryPreviouslyExisted || runnerPreviouslyExisted) && !setup.replace_existing_setup)
            throw std::runtime_error("A CFD Workbench M9 setup already exists in this case. Use the explicit backed-up replacement option to update it.");

        std::optional<std::filesystem::path> dictionaryBackup;
        std::optional<std::filesystem::path> runnerBackup;
        const auto preserveExisting = [&](const std::filesystem::path& source,
                                          bool exists,
                                          std::optional<std::filesystem::path>& backup) {
            if (!exists) return;
            backup = createBackupPath(source);
            std::error_code copyError;
            std::filesystem::copy_file(source, *backup, std::filesystem::copy_options::none, copyError);
            if (copyError) throw std::runtime_error("Unable to preserve existing " + source.filename().string() + ": " + copyError.message());
        };
        preserveExisting(result.dictionary_file, dictionaryPreviouslyExisted, dictionaryBackup);
        preserveExisting(result.runner_script, runnerPreviouslyExisted, runnerBackup);

        const std::string dictionary = renderPostProcessingDictionary(setup);
        const std::string runner = renderPostProcessingRunner();
        try {
            writeTextAtomically(result.dictionary_file, dictionary);
            writeTextAtomically(result.runner_script, runner);
            if (setup.install_live_function_objects)
                installLiveFunctionObjects(systemDirectory, dictionary);
        } catch (...) {
            const auto restore = [&](const std::filesystem::path& destination,
                                     bool previouslyExisted,
                                     const std::optional<std::filesystem::path>& backup) {
                std::error_code restoreError;
                if (previouslyExisted && backup)
                    std::filesystem::copy_file(*backup, destination, std::filesystem::copy_options::overwrite_existing, restoreError);
                else
                    std::filesystem::remove(destination, restoreError);
            };
            restore(result.dictionary_file, dictionaryPreviouslyExisted, dictionaryBackup);
            restore(result.runner_script, runnerPreviouslyExisted, runnerBackup);
            throw;
        }
        result.valid = true;
    } catch (const std::exception& exception) {
        result.error = exception.what();
    }
    return result;
}

bool appendOpenFoamSolverLogTables(PostProcessingDataset& dataset,
                                   const std::filesystem::path& solverLog,
                                   std::string* warning)
{
    try {
        std::error_code error;
        if (!std::filesystem::is_regular_file(solverLog, error) || error) {
            if (warning) *warning = "No case-local foamRun.log was found; residual and continuity plots require a solver run made through CFD Workbench.";
            return false;
        }
        const auto size = std::filesystem::file_size(solverLog, error);
        if (error || size == 0U || size > 64U * 1024U * 1024U) {
            if (warning) *warning = "Solver log was empty, unreadable, or larger than the 64 MiB analysis limit.";
            return false;
        }
        std::ifstream input(solverLog, std::ios::binary);
        if (!input) {
            if (warning) *warning = "Solver log could not be opened for reading.";
            return false;
        }
        const std::string number = R"([-+]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][-+]?[0-9]+)?)";
        const std::regex timePattern("Time\\s*=\\s*(" + number + ")", std::regex_constants::icase);
        const std::regex residualPattern("Solving\\s+for\\s+([^,]+),\\s*Initial\\s+residual\\s*=\\s*(" + number
            + "),\\s*Final\\s+residual\\s*=\\s*(" + number + "),\\s*No\\s+Iterations\\s+([0-9]+)",
            std::regex_constants::icase);
        const std::regex continuityPattern("time\\s+step\\s+continuity\\s+errors\\s*:\\s*sum\\s+local\\s*=\\s*(" + number
            + ")\\s*,\\s*global\\s*=\\s*(" + number + ")\\s*,\\s*cumulative\\s*=\\s*(" + number + ")",
            std::regex_constants::icase);
        struct Residual { double time; std::string field; double initial; double final; double iterations; };
        struct Continuity { double time; double local; double global; double cumulative; };
        std::vector<Residual> residuals;
        std::vector<Continuity> continuity;
        std::optional<double> currentTime;
        std::string line;
        while (std::getline(input, line)) {
            std::smatch match;
            if (std::regex_search(line, match, timePattern)) {
                const double time = std::stod(match[1].str());
                if (std::isfinite(time)) currentTime = time;
                continue;
            }
            if (!currentTime) continue;
            if (std::regex_search(line, match, residualPattern)) {
                const double initial = std::stod(match[2].str());
                const double final = std::stod(match[3].str());
                const double iterations = std::stod(match[4].str());
                const std::string field = trim(match[1].str());
                if (std::isfinite(initial) && std::isfinite(final) && !field.empty())
                    residuals.push_back({*currentTime, field, initial, final, iterations});
                continue;
            }
            if (std::regex_search(line, match, continuityPattern)) {
                const double local = std::stod(match[1].str());
                const double global = std::stod(match[2].str());
                const double cumulative = std::stod(match[3].str());
                if (std::isfinite(local) && std::isfinite(global) && std::isfinite(cumulative))
                    continuity.push_back({*currentTime, local, global, cumulative});
            }
            if (residuals.size() > 500000U || continuity.size() > 500000U) {
                if (warning) *warning = "Solver-log samples reached the 500000-row analysis limit.";
                break;
            }
        }
        std::vector<std::string> fields;
        for (const auto& sample : residuals)
            if (std::find(fields.begin(), fields.end(), sample.field) == fields.end()) fields.push_back(sample.field);
        for (const auto& field : fields) {
            PostProcessingTable table;
            table.name = "Solver residual / " + field;
            table.relative_path = "../.cfdworkbench/foamRun.log#" + field;
            // M6 logs the linear iterations for each equation solve but not the
            // outer SIMPLE/PIMPLE iteration index. Expose a cumulative, clearly
            // labelled linear-solver iteration axis without inventing outer IDs.
            table.x_axis_label = "Cumulative linear-solver iterations";
            table.kind = PostProcessingDataKind::ResidualHistory;
            table.columns = {"Residual sample", "Time", "Initial residual", "Final residual",
                             "Linear solver iterations", "Cumulative linear-solver iterations"};
            std::size_t index = 0;
            double cumulativeIterations = 0.0;
            for (const auto& sample : residuals) {
                if (sample.field != field) continue;
                cumulativeIterations += sample.iterations;
                table.rows.push_back({static_cast<double>(++index), sample.time,
                    sample.initial, sample.final, sample.iterations, cumulativeIterations});
            }
            if (!table.rows.empty()) dataset.tables.push_back(std::move(table));
        }
        if (!continuity.empty()) {
            PostProcessingTable table;
            table.name = "Solver continuity";
            table.relative_path = "../.cfdworkbench/foamRun.log#continuity";
            table.x_axis_label = "Time";
            table.kind = PostProcessingDataKind::ContinuityHistory;
            table.columns = {"Time", "Sum local", "Global", "Cumulative"};
            for (const auto& sample : continuity)
                table.rows.push_back({sample.time, sample.local, sample.global, sample.cumulative});
            dataset.tables.push_back(std::move(table));
        }
        if (fields.empty() && continuity.empty()) {
            if (warning) *warning = "The solver log was found, but no recognised residual/continuity samples were present.";
            return false;
        }
        return true;
    } catch (const std::exception& exception) {
        if (warning) *warning = std::string("Solver log analysis failed: ") + exception.what();
        return false;
    }
}

void appendPressureDropTable(PostProcessingDataset& dataset)
{
    const PostProcessingTable* inlet = nullptr;
    const PostProcessingTable* outlet = nullptr;
    for (const auto& table : dataset.tables) {
        const std::string path = lower(table.relative_path);
        if (path.find("pressuredropinlet") != std::string::npos) inlet = &table;
        if (path.find("pressuredropoutlet") != std::string::npos) outlet = &table;
    }
    if (inlet == nullptr || outlet == nullptr) return;
    PostProcessingTable derived;
    derived.name = "Pressure drop (inlet − outlet)";
    derived.relative_path = "derived/cfdw-pressure-drop";
    derived.x_axis_label = "Time";
    derived.kind = PostProcessingDataKind::PressureDrop;
    derived.columns = {"Time", "Inlet area-average p", "Outlet area-average p", "Pressure drop (inlet − outlet)"};
    for (const auto& inRow : inlet->rows) {
        if (inRow.size() < 2U) continue;
        const auto match = std::find_if(outlet->rows.begin(), outlet->rows.end(), [&](const auto& outRow) {
            if (outRow.size() < 2U) return false;
            const double scale = std::max({1.0, std::abs(inRow[0]), std::abs(outRow[0])});
            return std::abs(inRow[0] - outRow[0]) <= 1e-9 * scale;
        });
        if (match != outlet->rows.end())
            derived.rows.push_back({inRow[0], inRow[1], (*match)[1], inRow[1] - (*match)[1]});
    }
    if (!derived.rows.empty()) dataset.tables.push_back(std::move(derived));
}

void appendFlowBalanceTable(PostProcessingDataset& dataset)
{
    const PostProcessingTable* inlet = nullptr;
    const PostProcessingTable* outlet = nullptr;
    for (const auto& table : dataset.tables) {
        const std::string path = lower(table.relative_path);
        if (path.find("cfdwflowinlet") != std::string::npos) inlet = &table;
        if (path.find("cfdwflowoutlet") != std::string::npos) outlet = &table;
    }
    if (inlet == nullptr || outlet == nullptr) return;
    PostProcessingTable derived;
    derived.name = "Inlet / outlet flow balance";
    derived.relative_path = "derived/cfdw-flow-balance";
    derived.x_axis_label = "Time";
    derived.kind = PostProcessingDataKind::FlowBalance;
    derived.columns = {"Time", "Inlet oriented flux", "Outlet oriented flux",
                       "Net boundary flux", "Relative imbalance (%)"};
    for (const auto& inRow : inlet->rows) {
        if (inRow.size() < 2U) continue;
        const auto match = std::find_if(outlet->rows.begin(), outlet->rows.end(), [&](const auto& outRow) {
            if (outRow.size() < 2U) return false;
            const double scale = std::max({1.0, std::abs(inRow[0]), std::abs(outRow[0])});
            return std::abs(inRow[0] - outRow[0]) <= 1e-9 * scale;
        });
        if (match == outlet->rows.end()) continue;
        const double net = inRow[1] + (*match)[1];
        const double reference = 0.5 * (std::abs(inRow[1]) + std::abs((*match)[1]));
        // Relative imbalance is undefined when both inlet and outlet flow are zero.
        if (reference <= 1e-14) continue;
        const double percent = std::abs(net) / reference * 100.0;
        derived.rows.push_back({inRow[0], inRow[1], (*match)[1], net, percent});
    }
    if (!derived.rows.empty()) dataset.tables.push_back(std::move(derived));
}

PostProcessingReadResult readOpenFoamPostProcessingTables(
    const std::filesystem::path& caseDirectory, const PostProcessingTableReadLimits& limits)
{
    PostProcessingReadResult result;
    std::error_code error;
    const auto canonical = std::filesystem::weakly_canonical(caseDirectory, error);
    if (error || !std::filesystem::is_directory(canonical, error) || error) {
        result.error = "The selected path is not an accessible directory.";
        return result;
    }
    const auto root = canonical / "postProcessing";
    if (!std::filesystem::is_directory(root, error) || error) {
        result.error = "The selected case does not contain a postProcessing directory. Configure OpenFOAM function objects and run the case first.";
        return result;
    }

    result.data.case_directory = canonical;
    std::filesystem::recursive_directory_iterator iterator(
        root, std::filesystem::directory_options::skip_permission_denied, error);
    const std::filesystem::recursive_directory_iterator end;
    for (; !error && iterator != end; iterator.increment(error)) {
        const auto depth = static_cast<std::size_t>(iterator.depth());
        if (depth > limits.max_depth) {
            iterator.disable_recursion_pending();
            result.data.scan_limit_reached = true;
            continue;
        }
        const auto status = iterator->symlink_status(error);
        if (error) { error.clear(); continue; }
        if (std::filesystem::is_symlink(status)) {
            iterator.disable_recursion_pending();
            continue;
        }
        if (!std::filesystem::is_regular_file(status)) continue;
        const std::string extension = lower(iterator->path().extension().string());
        const std::string relativePath = lower(iterator->path().lexically_relative(root).generic_string());
        const bool knownExtensionlessOutput = extension.empty()
            && (relativePath.find("probes/") != std::string::npos
                || relativePath.find("surfaces/") != std::string::npos
                || relativePath.find("sets/") != std::string::npos
                || relativePath.find("volumes/") != std::string::npos);
        if (extension != ".dat" && extension != ".xy" && extension != ".csv"
            && extension != ".txt" && !knownExtensionlessOutput) continue;
        if (result.data.files_scanned >= limits.max_files) {
            result.data.scan_limit_reached = true;
            break;
        }
        const auto size = iterator->file_size(error);
        if (error) { error.clear(); continue; }
        if (size == 0U) continue;
        if (size > limits.max_bytes_per_file
            || result.data.bytes_read + size > limits.max_total_bytes) {
            result.data.warnings.push_back("Skipped oversized post-processing file: " + iterator->path().filename().string());
            result.data.scan_limit_reached = true;
            continue;
        }
        std::ifstream input(iterator->path(), std::ios::binary);
        if (!input) {
            result.data.warnings.push_back("Could not read: " + iterator->path().filename().string());
            continue;
        }
        const std::string contents((std::istreambuf_iterator<char>(input)),
                                    std::istreambuf_iterator<char>());
        result.data.bytes_read += contents.size();
        ++result.data.files_scanned;
        auto table = parseTable(iterator->path(), root, contents, limits.max_rows_per_file);
        if (!table.rows.empty()) result.data.tables.push_back(std::move(table));
    }
    if (error) result.data.warnings.push_back("Post-processing scan stopped: " + error.message());
    if (result.data.tables.empty()) {
        result.error = "No numeric OpenFOAM post-processing tables were found. Expected probes, sets, surfaces, forces, coefficient or flow-rate output below postProcessing.";
        return result;
    }
    std::sort(result.data.tables.begin(), result.data.tables.end(), [](const auto& left, const auto& right) {
        return left.relative_path < right.relative_path;
    });
    result.valid = true;
    return result;
}

std::vector<ResultantForceSample> calculateResultantForces(
    const PostProcessingDataset& dataset)
{
    const auto columnIndex = [](const PostProcessingTable& table, const std::string& wanted) {
        const std::string target = lower(wanted);
        for (std::size_t index = 0; index < table.columns.size(); ++index) {
            if (lower(table.columns[index]) == target) return index;
        }
        return std::numeric_limits<std::size_t>::max();
    };
    constexpr std::size_t missing = std::numeric_limits<std::size_t>::max();
    constexpr std::array<const char*, 3> axes = {"x", "y", "z"};
    std::vector<ResultantForceSample> result;

    for (const auto& table : dataset.tables) {
        if (table.kind != PostProcessingDataKind::Force) continue;
        const std::size_t timeColumn = columnIndex(table, "Time");
        std::array<std::size_t, 3> pressureColumns{};
        std::array<std::size_t, 3> viscousColumns{};
        std::array<std::size_t, 3> porousColumns{};
        bool hasRequiredComponents = timeColumn != missing;
        bool hasPorousComponents = true;
        for (std::size_t axis = 0; axis < axes.size(); ++axis) {
            pressureColumns[axis] = columnIndex(table, std::string("Pressure F") + axes[axis]);
            viscousColumns[axis] = columnIndex(table, std::string("Viscous F") + axes[axis]);
            porousColumns[axis] = columnIndex(table, std::string("Porous F") + axes[axis]);
            hasRequiredComponents = hasRequiredComponents
                && pressureColumns[axis] != missing && viscousColumns[axis] != missing;
            hasPorousComponents = hasPorousComponents && porousColumns[axis] != missing;
        }
        if (!hasRequiredComponents) continue;

        for (const auto& row : table.rows) {
            const auto hasFiniteColumn = [&row](std::size_t index) {
                return index < row.size() && std::isfinite(row[index]);
            };
            if (!hasFiniteColumn(timeColumn)) continue;
            bool rowValid = true;
            for (std::size_t axis = 0; axis < axes.size(); ++axis) {
                rowValid = rowValid && hasFiniteColumn(pressureColumns[axis])
                    && hasFiniteColumn(viscousColumns[axis]);
                if (hasPorousComponents) rowValid = rowValid && hasFiniteColumn(porousColumns[axis]);
            }
            if (!rowValid) continue;

            ResultantForceSample sample;
            sample.force_object = table.name;
            sample.time = row[timeColumn];
            for (std::size_t axis = 0; axis < axes.size(); ++axis) {
                sample.pressure[axis] = row[pressureColumns[axis]];
                sample.viscous[axis] = row[viscousColumns[axis]];
                if (hasPorousComponents) sample.porous[axis] = row[porousColumns[axis]];
                sample.total[axis] = sample.pressure[axis] + sample.viscous[axis] + sample.porous[axis];
            }
            sample.magnitude = std::hypot(sample.total[0], sample.total[1], sample.total[2]);
            if (std::isfinite(sample.magnitude)) result.push_back(std::move(sample));
        }
    }
    return result;
}

std::optional<ColumnStatistics> calculateColumnStatistics(
    const PostProcessingTable& table, std::size_t columnIndex,
    std::size_t independentColumnIndex) noexcept
{
    if (table.rows.empty() || columnIndex >= table.columns.size()
        || independentColumnIndex >= table.columns.size()) return std::nullopt;
    ColumnStatistics result;
    result.minimum = std::numeric_limits<double>::infinity();
    result.maximum = -std::numeric_limits<double>::infinity();
    long double sum = 0.0L;
    long double sumSquares = 0.0L;
    std::vector<std::pair<double, double>> points;
    points.reserve(table.rows.size());
    for (const auto& row : table.rows) {
        if (columnIndex >= row.size() || independentColumnIndex >= row.size()) continue;
        const double value = row[columnIndex];
        const double independent = row[independentColumnIndex];
        if (!std::isfinite(value) || !std::isfinite(independent)) continue;
        result.minimum = std::min(result.minimum, value);
        result.maximum = std::max(result.maximum, value);
        sum += value;
        sumSquares += static_cast<long double>(value) * value;
        ++result.count;
        if (columnIndex != independentColumnIndex) points.emplace_back(independent, value);
    }
    if (result.count == 0U) return std::nullopt;
    result.mean = static_cast<double>(sum / result.count);
    result.root_mean_square = std::sqrt(static_cast<double>(sumSquares / result.count));
    if (points.size() >= 2U) {
        std::sort(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        long double integral = 0.0L;
        bool valid = true;
        for (std::size_t i = 1; i < points.size(); ++i) {
            const double dx = points[i].first - points[i - 1U].first;
            if (!(dx >= 0.0) || !std::isfinite(dx)) { valid = false; break; }
            integral += 0.5L * dx * (points[i].second + points[i - 1U].second);
        }
        if (valid) result.integral = static_cast<double>(integral);
    }
    return result;
}

std::optional<PostProcessingTimeComparison> comparePostProcessingTimeSamples(
    const PostProcessingTable& table, std::size_t valueColumnIndex,
    double timeA, double timeB, double relativeTolerance) noexcept
{
    if (table.rows.empty() || valueColumnIndex >= table.columns.size()
        || !std::isfinite(timeA) || !std::isfinite(timeB)
        || !std::isfinite(relativeTolerance) || relativeTolerance < 0.0
        || std::abs(timeA - timeB) <= relativeTolerance * std::max({1.0, std::abs(timeA), std::abs(timeB)}))
        return std::nullopt;
    std::size_t timeColumn = table.columns.size();
    for (std::size_t i = 0; i < table.columns.size(); ++i) {
        if (lower(trim(table.columns[i])) == "time") { timeColumn = i; break; }
    }
    if (timeColumn == table.columns.size() || timeColumn == valueColumnIndex) return std::nullopt;
    const auto findSample = [&](double requested) -> std::optional<double> {
        const std::vector<double>* best = nullptr;
        double bestDistance = std::numeric_limits<double>::infinity();
        for (const auto& row : table.rows) {
            if (timeColumn >= row.size() || valueColumnIndex >= row.size()) continue;
            const double sampleTime = row[timeColumn];
            const double sampleValue = row[valueColumnIndex];
            if (!std::isfinite(sampleTime) || !std::isfinite(sampleValue)) continue;
            const double distance = std::abs(sampleTime - requested);
            if (distance < bestDistance) { bestDistance = distance; best = &row; }
        }
        const double scale = std::max(1.0, std::abs(requested));
        if (best == nullptr || bestDistance > relativeTolerance * scale) return std::nullopt;
        return (*best)[valueColumnIndex];
    };
    const auto valueA = findSample(timeA);
    const auto valueB = findSample(timeB);
    if (!valueA || !valueB) return std::nullopt;
    return PostProcessingTimeComparison{timeA, *valueA, timeB, *valueB, *valueB - *valueA};
}

bool writePostProcessingTableCsv(const PostProcessingTable& table,
                                 const std::filesystem::path& outputFile,
                                 std::string* error)
{
    try {
        std::ofstream output(outputFile, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("Unable to create the CSV output file.");
        for (std::size_t i = 0; i < table.columns.size(); ++i) {
            if (i) output << ',';
            output << csvEscape(table.columns[i]);
        }
        output << "\r\n" << std::setprecision(17);
        for (const auto& row : table.rows) {
            for (std::size_t i = 0; i < row.size(); ++i) {
                if (i) output << ',';
                output << row[i];
            }
            output << "\r\n";
        }
        if (!output) throw std::runtime_error("Writing the CSV output failed.");
        return true;
    } catch (const std::exception& exception) {
        if (error) *error = exception.what();
        return false;
    }
}

bool writePostProcessingDatasetCsv(const PostProcessingDataset& dataset,
                                   const std::filesystem::path& outputDirectory,
                                   std::string* error)
{
    try {
        std::filesystem::create_directories(outputDirectory);
        for (std::size_t index = 0; index < dataset.tables.size(); ++index) {
            std::string filename = std::to_string(index + 1U) + "_" + dataset.tables[index].relative_path;
            for (char& ch : filename) {
                if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '-' && ch != '_') ch = '_';
            }
            filename += ".csv";
            if (!writePostProcessingTableCsv(dataset.tables[index], outputDirectory / filename, error)) return false;
        }
        return true;
    } catch (const std::exception& exception) {
        if (error) *error = exception.what();
        return false;
    }
}

bool writePostProcessingHtmlReport(const PostProcessingDataset& dataset,
                                   const std::filesystem::path& outputFile,
                                   std::string* error)
{
    try {
        std::ofstream output(outputFile, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("Unable to create the HTML report.");
        output << "<!doctype html><html><head><meta charset=\"utf-8\"><title>CFD Workbench Post-processing Report</title>"
                  "<style>body{font:14px Segoe UI,Arial,sans-serif;margin:32px;color:#222}h1,h2{color:#24384b}"
                  "table{border-collapse:collapse;width:100%;margin:12px 0 28px}th,td{border:1px solid #ccd3da;padding:6px 8px;text-align:right}"
                  "th:first-child,td:first-child{text-align:left}th{background:#edf2f7}.muted{color:#657487}</style></head><body>";
        output << "<h1>CFD Workbench — Post-processing Report</h1><p class=\"muted\">Case: "
               << htmlEscape(dataset.case_directory.string()) << "</p>";
        output << "<p>Tables: " << dataset.tables.size() << " · Files scanned: " << dataset.files_scanned
               << " · Input bytes: " << dataset.bytes_read << "</p>";
        output << "<p>Values are reported from files present in the selected OpenFOAM case. Missing values are not inferred. "
                  "Units follow the field dimensions and mesh conventions stored in the OpenFOAM case.</p>";
        for (const auto& table : dataset.tables) {
            output << "<h2>" << htmlEscape(table.name) << "</h2><p class=\"muted\">"
                   << htmlEscape(postProcessingDataKindName(table.kind)) << " · "
                   << table.rows.size() << " rows · " << htmlEscape(table.relative_path) << "</p><table><thead><tr>";
            for (const auto& column : table.columns) output << "<th>" << htmlEscape(column) << "</th>";
            output << "</tr></thead><tbody>" << std::setprecision(9);
            const std::size_t maxRows = std::min<std::size_t>(table.rows.size(), 500U);
            for (std::size_t rowIndex = 0; rowIndex < maxRows; ++rowIndex) {
                output << "<tr>";
                for (double value : table.rows[rowIndex]) output << "<td>" << value << "</td>";
                output << "</tr>";
            }
            output << "</tbody></table>";
            if (maxRows < table.rows.size())
                output << "<p class=\"muted\">Showing first " << maxRows << " of " << table.rows.size()
                       << " samples in this report. Export the CSV for the complete series.</p>";
            if (table.columns.size() > 1U && !table.rows.empty()) {
                output << "<p class=\"muted\">Sample statistics (arithmetic mean; integral by trapezoidal rule against the first column where defined):</p><ul>";
                for (std::size_t column = 1; column < table.columns.size(); ++column) {
                    const auto stats = calculateColumnStatistics(table, column, 0);
                    if (!stats) continue;
                    output << "<li>" << htmlEscape(table.columns[column]) << ": min=" << stats->minimum
                           << ", max=" << stats->maximum << ", mean=" << stats->mean
                           << ", RMS=" << stats->root_mean_square;
                    if (stats->integral) output << ", integral=" << *stats->integral;
                    output << "</li>";
                }
                output << "</ul>";
            }
        }
        if (!dataset.warnings.empty()) {
            output << "<h2>Reader warnings</h2><ul>";
            for (const auto& warning : dataset.warnings) output << "<li>" << htmlEscape(warning) << "</li>";
            output << "</ul>";
        }
        if (dataset.scan_limit_reached) output << "<p><b>Warning:</b> scan limits were reached; the report may be incomplete.</p>";
        output << "</body></html>";
        if (!output) throw std::runtime_error("Writing the HTML report failed.");
        return true;
    } catch (const std::exception& exception) {
        if (error) *error = exception.what();
        return false;
    }
}

} // namespace cfdworkbench::openfoam
