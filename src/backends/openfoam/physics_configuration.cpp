#include "backends/openfoam/physics_configuration.h"
#include "backends/openfoam/case_scaffold_generator.h"
#include "core/project_simulation_setup.h"
#include "physics/engineering_model_setup.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <locale>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>
#include <utility>

namespace cfdworkbench::openfoam {
namespace {

constexpr double cMu = 0.09;

bool finite(double value)
{
    return std::isfinite(value);
}

bool finitePositive(double value)
{
    return finite(value) && value > 0.0;
}

std::string number(double value)
{
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(12) << std::defaultfloat << value;
    return stream.str();
}

std::string readText(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw PhysicsConfigurationError("Cannot read required OpenFOAM file: " + path.string());
    }
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

std::string foamHeader(const std::string& location, const std::string& object,
                       const std::string& fieldClass = "dictionary")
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
        << "    format      ascii;\n"
        << "    class       " << fieldClass << ";\n"
        << "    location    \"" << location << "\";\n"
        << "    object      " << object << ";\n"
        << "}\n"
        << "// ************************************************************************* //\n\n";
    return out.str();
}

bool validWord(const std::string& value)
{
    static const std::regex pattern(R"(^[A-Za-z_][A-Za-z0-9_.-]*$)");
    return std::regex_match(value, pattern);
}

std::string lower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

bool isVofCaseDirectory(const std::filesystem::path& caseDirectory)
{
    return std::filesystem::is_regular_file(caseDirectory / ".cfdworkbench-vof-generated")
        || std::filesystem::is_regular_file(caseDirectory / "system" / "cfdw-vof.properties");
}

BoundaryRole suggestRole(const std::string& name, const std::string& type)
{
    const auto lowName = lower(name);
    const auto lowType = lower(type);
    if (lowType == "empty") return BoundaryRole::Empty;
    if (lowType == "symmetryplane" || lowType == "symmetry") return BoundaryRole::Symmetry;
    const bool lidName = lowName == "lid"
        || (lowName.size() >= 3 && lowName.compare(lowName.size() - 3, 3, "lid") == 0)
        || lowName.find("_lid") != std::string::npos;
    if (lowName.find("moving") != std::string::npos || lidName)
        return BoundaryRole::MovingWall;
    if (lowType == "wall") return BoundaryRole::Wall;
    if (lowName.find("inlet") != std::string::npos) return BoundaryRole::Inlet;
    if (lowName.find("outlet") != std::string::npos) return BoundaryRole::Outlet;
    return BoundaryRole::Unassigned;
}

std::string stripComments(const std::string& source)
{
    std::string output;
    output.reserve(source.size());
    bool lineComment = false;
    bool blockComment = false;
    bool quoted = false;
    char quote = '\0';
    for (std::size_t i = 0; i < source.size(); ++i) {
        const char ch = source[i];
        const char next = i + 1 < source.size() ? source[i + 1] : '\0';
        if (lineComment) {
            if (ch == '\n') { lineComment = false; output.push_back('\n'); }
            continue;
        }
        if (blockComment) {
            if (ch == '*' && next == '/') { blockComment = false; ++i; }
            else if (ch == '\n') output.push_back('\n');
            continue;
        }
        if (quoted) {
            output.push_back(ch);
            if (ch == '\\' && i + 1 < source.size()) output.push_back(source[++i]);
            else if (ch == quote) quoted = false;
            continue;
        }
        if (ch == '/' && next == '/') { lineComment = true; ++i; continue; }
        if (ch == '/' && next == '*') { blockComment = true; ++i; continue; }
        if (ch == '\'' || ch == '"') { quoted = true; quote = ch; }
        output.push_back(ch);
    }
    return output;
}

std::vector<CasePatchDefinition> parsePatchBlocks(const std::string& raw)
{
    const std::string source = stripComments(raw);
    static const std::regex blockPattern(
        R"((^|\n)[ \t]*([A-Za-z_][A-Za-z0-9_.-]*)[ \t\r\n]*\{([^{}]*)\})");
    static const std::regex typePattern(R"(\btype\s+([A-Za-z_][A-Za-z0-9_.-]*)\s*;)");
    static const std::regex facesPattern(R"(\bnFaces\s+(\d+)\s*;)");

    std::vector<CasePatchDefinition> patches;
    for (std::sregex_iterator it(source.begin(), source.end(), blockPattern), end; it != end; ++it) {
        const auto& match = *it;
        const std::string name = match[2].str();
        const std::string body = match[3].str();
        std::smatch typeMatch;
        if (!std::regex_search(body, typeMatch, typePattern)) continue;
        CasePatchDefinition patch;
        patch.name = name;
        patch.meshType = typeMatch[1].str();
        patch.suggestedRole = suggestRole(patch.name, patch.meshType);
        std::smatch facesMatch;
        if (std::regex_search(body, facesMatch, facesPattern)) {
            try { patch.faceCount = static_cast<std::size_t>(std::stoull(facesMatch[1].str())); }
            catch (...) { patch.faceCount = 0; }
        }
        patches.push_back(std::move(patch));
    }
    return patches;
}

std::string vectorText(const std::array<double, 3>& value)
{
    return "(" + number(value[0]) + " " + number(value[1]) + " " + number(value[2]) + ")";
}

std::string explicitPatchFieldBlock(const PatchBoundaryConfiguration& patch,
                                    const std::string& field,
                                    const PhysicsConfiguration& c)
{
    const bool velocity = field == "U";
    std::string condition = velocity ? patch.velocityCondition : patch.pressureCondition;
    const bool reducedPressure = field == "p_rgh";
    if (reducedPressure && condition == "totalPressure") condition = "prghTotalPressure";
    if (patch.meshType == "symmetryPlane" && condition == "symmetry")
        condition = "symmetryPlane"; // backwards-compatible normalization for saved projects
    const auto& vectorValue = patch.velocityValue;
    const double scalarValue = patch.pressureValue;
    const std::string value = velocity ? vectorText(vectorValue) : number(scalarValue);
    std::ostringstream out;
    out << "    " << patch.name << "\n    {\n"
        << "        type            " << condition << ";\n";

    const std::string& extra = velocity ? patch.velocityAdditionalEntries : patch.pressureAdditionalEntries;
    if (extra.empty() && (condition == "fixedValue" || condition == "calculated" || condition == "fixedGradient"
        || condition == "fixedFluxPressure" || condition == "movingWallVelocity"
        || condition == "uniformFixedGradient")) {
        const char* entry = (condition == "fixedGradient" || condition == "uniformFixedGradient") ? "gradient" : "value";
        out << "        " << entry << "           uniform " << value << ";\n";
    } else if (condition == "uniformFixedValue" && extra.empty()) {
        out << "        uniformValue    constant " << value << ";\n"
            << "        value           uniform " << value << ";\n";
    } else if (condition == "inletOutlet" || condition == "outletInlet") {
        out << "        inletValue      uniform " << value << ";\n"
            << "        value           uniform " << value << ";\n";
    } else if (condition == "pressureInletOutletVelocity") {
        out << "        value           uniform " << value << ";\n";
    } else if (condition == "freestreamVelocity" || condition == "freestream") {
        out << "        freestreamValue uniform " << value << ";\n"
            << "        value           uniform " << value << ";\n";
    } else if (condition == "mixed") {
        out << "        refValue        uniform " << value << ";\n"
            << "        refGradient     uniform " << (velocity ? "(0 0 0)" : "0") << ";\n"
            << "        valueFraction   uniform 1;\n"
            << "        value           uniform " << value << ";\n";
    } else if (condition == "directionMixed") {
        out << "        refValue        uniform " << value << ";\n"
            << "        refGradient     uniform " << (velocity ? "(0 0 0)" : "0") << ";\n"
            << "        valueFraction   uniform " << (velocity ? "((1 0 0) (0 1 0) (0 0 1))" : "1") << ";\n"
            << "        value           uniform " << value << ";\n";
    }
    if (!velocity && (condition == "totalPressure" || condition == "freestreamPressure"
        || condition == "prghTotalPressure")) {
        out << "        p0              uniform " << number(c.pressureReferenceValue) << ";\n"
            << "        U               U;\n        phi             phi;\n"
            << "        rho             rho;\n        psi             none;\n"
            << "        gamma           1;\n"
            << "        value           uniform " << value << ";\n";
    } else if (!velocity && condition == "prghPressure" && extra.empty()) {
        out << "        p               uniform " << value << ";\n";
    }
    if (!extra.empty()) {
        std::istringstream lines(extra);
        std::string line;
        while (std::getline(lines, line)) {
            if (line.find("#include") != std::string::npos) {
                throw PhysicsConfigurationError("Additional boundary dictionary entries for patch '" + patch.name
                    + "' may not contain preprocessor include directives.");
            }
            if (!line.empty()) out << "        " << line << "\n";
        }
    }
    out << "    }\n\n";
    return out.str();
}

std::string patchFieldBlock(const PatchBoundaryConfiguration& patch,
                            const std::string& field,
                            const PhysicsConfiguration& c,
                            const TurbulenceInitialValues& turbulence)
{
    if ((field == "U" && !patch.velocityCondition.empty())
        || ((field == "p" || field == "p_rgh") && !patch.pressureCondition.empty())) {
        return explicitPatchFieldBlock(patch, field, c);
    }
    std::ostringstream out;
    const auto role = patch.role;
    const double turbulenceValue = field == "k" ? turbulence.k
        : field == "epsilon" ? turbulence.epsilon
        : field == "omega" ? turbulence.omega
        : field == "nuTilda" ? turbulence.nuTilda : 0.0;
    out << "    " << patch.name << "\n    {\n";

    if (field == "U") {
        switch (role) {
        case BoundaryRole::Inlet:
            out << "        type            fixedValue;\n"
                << "        value           uniform " << vectorText(c.inletVelocity) << ";\n";
            break;
        case BoundaryRole::Outlet:
            out << "        type            pressureInletOutletVelocity;\n"
                << "        value           uniform " << vectorText(c.initialVelocity) << ";\n";
            break;
        case BoundaryRole::Wall:
            out << "        type            noSlip;\n";
            break;
        case BoundaryRole::MovingWall:
            out << "        type            fixedValue;\n"
                << "        value           uniform " << vectorText(c.movingWallVelocity) << ";\n";
            break;
        case BoundaryRole::Symmetry:
            out << "        type            symmetryPlane;\n";
            break;
        case BoundaryRole::Empty:
            out << "        type            empty;\n";
            break;
        case BoundaryRole::Open:
            out << "        type            zeroGradient;\n";
            break;
        case BoundaryRole::Unassigned:
            break;
        }
    } else if (field == "p") {
        switch (role) {
        case BoundaryRole::Inlet:
        case BoundaryRole::Wall:
        case BoundaryRole::MovingWall:
        case BoundaryRole::Open:
            out << "        type            zeroGradient;\n";
            break;
        case BoundaryRole::Outlet:
            out << "        type            fixedValue;\n"
                << "        value           uniform " << number(c.outletKinematicPressure) << ";\n";
            break;
        case BoundaryRole::Symmetry:
            out << "        type            symmetryPlane;\n";
            break;
        case BoundaryRole::Empty:
            out << "        type            empty;\n";
            break;
        case BoundaryRole::Unassigned:
            break;
        }
    } else if (field == "nut") {
        if (role == BoundaryRole::Wall || role == BoundaryRole::MovingWall) {
            const bool useSpalding = isTwoEquationRasModel(c.turbulenceModel)
                && c.turbulenceWallTreatment == TurbulenceWallTreatment::ContinuousSpalding;
            const char* nutWallType = c.turbulenceModel == TurbulenceModel::SpalartAllmaras
                ? "calculated" : (useSpalding ? "nutUSpaldingWallFunction" : "nutkWallFunction");
            out << "        type            " << nutWallType << ";\n"
                << "        value           uniform 0;\n";
        } else if (role == BoundaryRole::Symmetry) {
            out << "        type            symmetryPlane;\n";
        } else if (role == BoundaryRole::Empty) {
            out << "        type            empty;\n";
        } else {
            out << "        type            calculated;\n"
                << "        value           uniform 0;\n";
        }
    } else if (field == "nuTilda") {
        if (role == BoundaryRole::Inlet) {
            out << "        type            fixedValue;\n"
                << "        value           uniform " << number(turbulenceValue) << ";\n";
        } else if (role == BoundaryRole::Wall || role == BoundaryRole::MovingWall) {
            out << "        type            fixedValue;\n"
                << "        value           uniform 0;\n";
        } else if (role == BoundaryRole::Symmetry) {
            out << "        type            symmetryPlane;\n";
        } else if (role == BoundaryRole::Empty) {
            out << "        type            empty;\n";
        } else {
            out << "        type            zeroGradient;\n";
        }
    } else {
        if (role == BoundaryRole::Inlet) {
            out << "        type            fixedValue;\n"
                << "        value           uniform " << number(turbulenceValue) << ";\n";
        } else if (role == BoundaryRole::Outlet) {
            out << "        type            inletOutlet;\n"
                << "        inletValue      uniform " << number(turbulenceValue) << ";\n"
                << "        value           uniform " << number(turbulenceValue) << ";\n";
        } else if (role == BoundaryRole::Wall || role == BoundaryRole::MovingWall) {
            const char* wallFunction = field == "k" ? "kqRWallFunction"
                : field == "epsilon" ? "epsilonWallFunction" : "omegaWallFunction";
            out << "        type            " << wallFunction << ";\n"
                << "        value           uniform " << number(turbulenceValue) << ";\n";
        } else if (role == BoundaryRole::Symmetry) {
            out << "        type            symmetryPlane;\n";
        } else if (role == BoundaryRole::Empty) {
            out << "        type            empty;\n";
        } else {
            out << "        type            zeroGradient;\n";
        }
    }
    out << "    }\n\n";
    return out.str();
}

std::string renderField(const std::string& field,
                        const std::string& dimensions,
                        const std::string& internalValue,
                        const PhysicsConfiguration& c,
                        const TurbulenceInitialValues& turbulence)
{
    std::ostringstream out;
    out << foamHeader("0", field, "vol" + std::string(field == "U" ? "VectorField" : "ScalarField"))
        << "dimensions      " << dimensions << ";\n"
        << "internalField   uniform " << internalValue << ";\n\n"
        << "boundaryField\n{\n";
    for (const auto& patch : c.patches) out << patchFieldBlock(patch, field, c, turbulence);
    out << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

struct DictionaryBlock {
    std::size_t open = std::string::npos;
    std::size_t close = std::string::npos;
};

bool isWordCharacter(char ch)
{
    const auto c = static_cast<unsigned char>(ch);
    return std::isalnum(c) != 0 || ch == '_';
}

std::size_t findTokenOutsideComments(const std::string& source, const std::string& token)
{
    bool lineComment = false;
    bool blockComment = false;
    bool quoted = false;
    char quote = '\0';
    for (std::size_t i = 0; i < source.size(); ++i) {
        const char ch = source[i];
        const char next = i + 1 < source.size() ? source[i + 1] : '\0';
        if (lineComment) { if (ch == '\n') lineComment = false; continue; }
        if (blockComment) { if (ch == '*' && next == '/') { blockComment = false; ++i; } continue; }
        if (quoted) {
            if (ch == '\\') ++i;
            else if (ch == quote) quoted = false;
            continue;
        }
        if (ch == '/' && next == '/') { lineComment = true; ++i; continue; }
        if (ch == '/' && next == '*') { blockComment = true; ++i; continue; }
        if (ch == '\'' || ch == '"') { quoted = true; quote = ch; continue; }
        if (source.compare(i, token.size(), token) == 0
            && (i == 0 || !isWordCharacter(source[i - 1]))
            && (i + token.size() == source.size() || !isWordCharacter(source[i + token.size()]))) {
            return i;
        }
    }
    return std::string::npos;
}

DictionaryBlock findDictionaryBlock(const std::string& source, const std::string& name)
{
    const auto tokenPosition = findTokenOutsideComments(source, name);
    if (tokenPosition == std::string::npos) return {};
    std::size_t open = tokenPosition + name.size();
    while (open < source.size() && std::isspace(static_cast<unsigned char>(source[open]))) ++open;
    if (open >= source.size() || source[open] != '{') return {};

    int depth = 0;
    bool lineComment = false;
    bool blockComment = false;
    bool quoted = false;
    char quote = '\0';
    for (std::size_t i = open; i < source.size(); ++i) {
        const char ch = source[i];
        const char next = i + 1 < source.size() ? source[i + 1] : '\0';
        if (lineComment) { if (ch == '\n') lineComment = false; continue; }
        if (blockComment) { if (ch == '*' && next == '/') { blockComment = false; ++i; } continue; }
        if (quoted) {
            if (ch == '\\') ++i;
            else if (ch == quote) quoted = false;
            continue;
        }
        if (ch == '/' && next == '/') { lineComment = true; ++i; continue; }
        if (ch == '/' && next == '*') { blockComment = true; ++i; continue; }
        if (ch == '\'' || ch == '"') { quoted = true; quote = ch; continue; }
        if (ch == '{') ++depth;
        else if (ch == '}' && --depth == 0) return {open, i};
    }
    throw PhysicsConfigurationError("Unbalanced dictionary block: " + name);
}

std::string blockContents(const std::string& source, const DictionaryBlock& block)
{
    if (block.open == std::string::npos || block.close == std::string::npos || block.close <= block.open)
        throw PhysicsConfigurationError("Required OpenFOAM dictionary block was not found.");
    return source.substr(block.open + 1, block.close - block.open - 1);
}

void insertIntoBlock(std::string& source, const std::string& blockName, const std::string& text)
{
    const auto block = findDictionaryBlock(source, blockName);
    if (block.open == std::string::npos) {
        throw PhysicsConfigurationError("Required dictionary block is missing: " + blockName);
    }
    source.insert(block.close, "\n" + text + "\n");
}

std::string escapeRegexWord(const std::string& word);

void replaceDictionaryBlock(std::string& destination, const std::string& source,
                            const std::string& blockName)
{
    const auto targetBlock = findDictionaryBlock(destination, blockName);
    const auto sourceBlock = findDictionaryBlock(source, blockName);
    if (sourceBlock.open == std::string::npos || sourceBlock.close == std::string::npos) {
        throw PhysicsConfigurationError("Generated field is missing dictionary block: " + blockName);
    }
    const auto sourceStart = findTokenOutsideComments(source, blockName);
    const std::string replacement = source.substr(sourceStart, sourceBlock.close - sourceStart + 1);
    if (targetBlock.open == std::string::npos || targetBlock.close == std::string::npos) {
        destination += "\n" + replacement + "\n";
        return;
    }
    const auto targetStart = findTokenOutsideComments(destination, blockName);
    destination.replace(targetStart, targetBlock.close - targetStart + 1, replacement);
}

void replaceTopLevelEntry(std::string& destination, const std::string& source,
                          const std::string& entryName)
{
    const std::regex entryPattern("(^|\\n)([ \\t]*)" + escapeRegexWord(entryName) + R"([ \t]+[^;]*;)");
    std::smatch sourceMatch;
    if (!std::regex_search(source, sourceMatch, entryPattern)) {
        throw PhysicsConfigurationError("Generated field is missing top-level entry: " + entryName);
    }
    const std::string replacement = sourceMatch.str();
    if (std::regex_search(destination, entryPattern)) {
        destination = std::regex_replace(destination, entryPattern, replacement,
                                         std::regex_constants::format_first_only);
    } else {
        destination += "\n" + replacement + "\n";
    }
}

std::string mergeExistingField(const std::filesystem::path& existingPath,
                               const std::string& generated,
                               const std::string& section)
{
    if (!std::filesystem::is_regular_file(existingPath)) return generated;
    std::string existing = readText(existingPath);
    if (section == "boundaryField") replaceDictionaryBlock(existing, generated, section);
    else if (section == "internalField") replaceTopLevelEntry(existing, generated, section);
    else throw PhysicsConfigurationError("Unsupported field merge section: " + section);
    return existing;
}

void setScalarEntry(std::string& source, const std::string& blockName,
                    const std::string& key, const std::string& value)
{
    const auto block = findDictionaryBlock(source, blockName);
    if (block.open == std::string::npos) {
        throw PhysicsConfigurationError("Required dictionary block is missing: " + blockName);
    }
    std::string body = blockContents(source, block);
    std::string escapedKey;
    escapedKey.reserve(key.size() * 2);
    for (const char ch : key) {
        if (std::string_view("\\.^$|()[]{}*+?").find(ch) != std::string_view::npos) escapedKey.push_back('\\');
        escapedKey.push_back(ch);
    }
    // Match entries after a line break, an opening brace, or a previous
    // semicolon. OpenFOAM permits compact one-line dictionaries as well as
    // conventional multi-line formatting.
    const std::regex entryPattern("(^|[\\n{;])([ \\t]*)" + escapedKey + R"(\s+[^;]*;)");
    if (std::regex_search(body, entryPattern)) {
        body = std::regex_replace(body, entryPattern,
            "$1$2" + key + " " + value + ";", std::regex_constants::format_first_only);
    } else {
        body += "\n    " + key + " " + value + ";\n";
    }
    source.replace(block.open + 1, block.close - block.open - 1, body);
}

void ensureDivScheme(std::string& text, const std::string& key)
{
    const auto block = findDictionaryBlock(text, "divSchemes");
    if (block.open == std::string::npos) throw PhysicsConfigurationError("fvSchemes is missing divSchemes.");
    const auto body = blockContents(text, block);
    if (body.find(key) != std::string::npos) return;
    insertIntoBlock(text, "divSchemes", "    " + key + " bounded Gauss upwind;");
}

void ensureLinearSolver(std::string& text, const std::string& field)
{
    const auto block = findDictionaryBlock(text, "solvers");
    if (block.open == std::string::npos) throw PhysicsConfigurationError("fvSolution is missing solvers.");
    const auto body = blockContents(text, block);
    const std::regex exists("(^|\\n)[ \\t]*" + field + "[ \\t\\r\\n]*\\{");
    if (std::regex_search(body, exists)) return;
    const std::string entry =
        "    " + field + "\n    {\n"
        "        solver          smoothSolver;\n"
        "        smoother        symGaussSeidel;\n"
        "        tolerance       1e-8;\n"
        "        relTol          0.1;\n"
        "    }\n\n"
        "    " + field + "Final\n    {\n"
        "        $" + field + ";\n"
        "        relTol          0;\n"
        "    }";
    insertIntoBlock(text, "solvers", entry);
}

std::string roleMeshType(BoundaryRole role)
{
    switch (role) {
    case BoundaryRole::Inlet:
    case BoundaryRole::Outlet:
    case BoundaryRole::Open: return "patch";
    case BoundaryRole::Wall:
    case BoundaryRole::MovingWall: return "wall";
    case BoundaryRole::Symmetry: return "symmetryPlane";
    case BoundaryRole::Empty: return "empty";
    case BoundaryRole::Unassigned: return {};
    }
    return {};
}

std::string escapeRegexWord(const std::string& word)
{
    std::string escaped;
    escaped.reserve(word.size() * 2);
    for (const char ch : word) {
        if (ch == '.' || ch == '^' || ch == '$' || ch == '|' || ch == '(' || ch == ')'
            || ch == '[' || ch == ']' || ch == '{' || ch == '}' || ch == '*' || ch == '+'
            || ch == '?' || ch == '\\') {
            escaped.push_back('\\');
        }
        escaped.push_back(ch);
    }
    return escaped;
}

void replacePatchMeshType(std::string& source, const std::string& patchName,
                          const std::string& requestedType)
{
    const std::regex blockPattern("(^|\\n)([ \t]*)" + escapeRegexWord(patchName)
                                  + R"([ \t\r\n]*\{([^{}]*)\})");
    std::smatch match;
    if (!std::regex_search(source, match, blockPattern)) {
        throw PhysicsConfigurationError("Cannot find patch '" + patchName + "' while updating mesh boundary types.");
    }
    std::string body = match[3].str();
    static const std::regex typePattern(R"((\btype\s+)[A-Za-z_][A-Za-z0-9_.-]*(\s*;))");
    if (!std::regex_search(body, typePattern)) {
        throw PhysicsConfigurationError("Patch '" + patchName + "' has no type entry.");
    }
    body = std::regex_replace(body, typePattern, "$1" + requestedType + "$2",
                              std::regex_constants::format_first_only);
    source.replace(static_cast<std::size_t>(match.position(3)),
                   static_cast<std::size_t>(match.length(3)), body);
}

std::string turbulenceMetadataToken(TurbulenceModel model)
{
    switch (model) {
    case TurbulenceModel::Laminar: return "laminar";
    case TurbulenceModel::KEpsilon: return "kEpsilon";
    case TurbulenceModel::RNGkEpsilon: return "RNGkEpsilon";
    case TurbulenceModel::RealizableKE: return "realizableKE";
    case TurbulenceModel::KOmega: return "kOmega";
    case TurbulenceModel::KOmega2006: return "kOmega2006";
    case TurbulenceModel::KOmegaSST: return "kOmegaSST";
    case TurbulenceModel::KOmegaSSTSAS: return "kOmegaSSTSAS";
    case TurbulenceModel::SpalartAllmaras: return "SpalartAllmaras";
    case TurbulenceModel::LESSmagorinsky: return "Smagorinsky";
    case TurbulenceModel::LESWALE: return "WALE";
    case TurbulenceModel::LESkEqn: return "kEqn";
    case TurbulenceModel::LESdynamicKEqn: return "dynamicKEqn";
    default: throw PhysicsConfigurationError("The selected turbulence model has no single-phase/VOF metadata token.");
    }
}

void setMetadataEntry(std::string& contents, const std::string& key, const std::string& value)
{
    const std::regex pattern("(^|\\n)" + key + "=[^\\r\\n]*");
    std::smatch match;
    if (std::regex_search(contents, match, pattern)) {
        contents.replace(static_cast<std::size_t>(match.position(0)), static_cast<std::size_t>(match.length(0)),
            match[1].str() + key + "=" + value);
    } else {
        if (!contents.empty() && contents.back() != '\n') contents.push_back('\n');
        contents += key + "=" + value + "\n";
    }
}

std::string renderMomentumTransport(TurbulenceModel model)
{
    if (isEulerianOnlyTurbulenceModel(model))
        throw PhysicsConfigurationError("The selected turbulence model is specific to multiphaseEuler phase-compressible transport and cannot be written as a single-phase momentumTransport model.");
    std::ostringstream out;
    out << foamHeader("constant", "momentumTransport");
    if (model == TurbulenceModel::Laminar) {
        out << "simulationType  laminar;\n\n";
    } else if (isLesTurbulenceModel(model)) {
        out << "simulationType  LES;\n\n"
            << "LES\n{\n"
            << "    model           " << (model == TurbulenceModel::LESSmagorinsky ? "Smagorinsky"
                : model == TurbulenceModel::LESWALE ? "WALE"
                : model == TurbulenceModel::LESkEqn ? "kEqn" : "dynamicKEqn") << ";\n"
            << "    turbulence      on;\n"
            << "    delta           cubeRootVol;\n"
            << "}\n\n";
    } else {
        out << "simulationType  RAS;\n\n"
            << "RAS\n{\n"
            << "    model           " << (isSpalartAllmaras(model) ? "SpalartAllmaras"
                : isKEpsilonFamily(model)
                    ? (model == TurbulenceModel::KEpsilon ? "kEpsilon"
                        : model == TurbulenceModel::RNGkEpsilon ? "RNGkEpsilon" : "realizableKE")
                    : (model == TurbulenceModel::KOmega ? "kOmega"
                        : model == TurbulenceModel::KOmega2006 ? "kOmega2006"
                        : model == TurbulenceModel::KOmegaSSTSAS ? "kOmegaSSTSAS" : "kOmegaSST")) << ";\n"
            << "    turbulence      on;\n"
            << "    viscosityModel  Newtonian;\n"
            << "}\n\n";
    }
    out << "// ************************************************************************* //\n";
    return out.str();
}

std::map<std::filesystem::path, std::string> renderConfigurationFiles(
    const PhysicsConfiguration& c, const TurbulenceInitialValues& turbulence,
    bool editSchemes, bool editSolution, bool updatePressureReference)
{
    const double nu = c.dynamicViscosity / c.density;
    std::map<std::filesystem::path, std::string> files;

    const bool vofCase = isVofCaseDirectory(c.caseDirectory);
    if (!vofCase) {
        std::ostringstream properties;
        properties << foamHeader("constant", "physicalProperties")
            << "viscosityModel  constant;\n\n"
            << "// Kinematic viscosity nu = dynamic viscosity mu / density rho.\n"
            << "nu              " << number(nu) << ";\n"
            << "rho             " << number(c.density) << ";\n\n"
            << "// Dynamic viscosity mu [Pa s] = " << number(c.dynamicViscosity) << "\n"
            << "// ************************************************************************* //\n";
        files["constant/physicalProperties"] = properties.str();
    }
    files["constant/momentumTransport"] = renderMomentumTransport(c.turbulenceModel);
    files["0/U"] = renderField("U", "[velocity]", vectorText(c.initialVelocity), c, turbulence);
    const std::string pressureField = vofCase ? "p_rgh" : "p";
    const std::string pressureDimensions = vofCase ? "[1 -1 -2 0 0 0 0]" : "[kinematicPressure]";
    files[std::filesystem::path("0") / pressureField] = renderField(
        pressureField, pressureDimensions, number(c.initialKinematicPressure), c, turbulence);

    if (isSpalartAllmaras(c.turbulenceModel)) {
        files["0/nuTilda"] = renderField("nuTilda", "[0 2 -1 0 0 0 0]", number(turbulence.nuTilda), c, turbulence);
        files["0/nut"] = renderField("nut", "[0 2 -1 0 0 0 0]", "0", c, turbulence);
    } else if (isTwoEquationRasModel(c.turbulenceModel)) {
        files["0/k"] = renderField("k", "[0 2 -2 0 0 0 0]", number(turbulence.k), c, turbulence);
        files["0/nut"] = renderField("nut", "[0 2 -1 0 0 0 0]", "0", c, turbulence);
        if (isKEpsilonFamily(c.turbulenceModel)) {
            files["0/epsilon"] = renderField("epsilon", "[0 2 -3 0 0 0 0]", number(turbulence.epsilon), c, turbulence);
        } else {
            files["0/omega"] = renderField("omega", "[0 0 -1 0 0 0 0]", number(turbulence.omega), c, turbulence);
        }
    } else if (isLesTurbulenceModel(c.turbulenceModel)) {
        files["0/nut"] = renderField("nut", "[0 2 -1 0 0 0 0]", "0", c, turbulence);
        if (isLESKEqnModel(c.turbulenceModel)) {
            files["0/k"] = renderField("k", "[0 2 -2 0 0 0 0]", number(turbulence.k), c, turbulence);
        }
    }

    std::string schemes;
    std::string solution;
    if (editSchemes) schemes = readText(c.caseDirectory / "system" / "fvSchemes");
    if (editSolution) solution = readText(c.caseDirectory / "system" / "fvSolution");
    if (editSchemes && !c.ddtScheme.empty()) setScalarEntry(schemes, "ddtSchemes", "default", c.ddtScheme);
    if (editSchemes && !c.d2dt2Scheme.empty()) {
        if (findDictionaryBlock(schemes, "d2dt2Schemes").open == std::string::npos) {
            schemes += "\nd2dt2Schemes\n{\n    default         " + c.d2dt2Scheme + ";\n}\n";
        } else {
            setScalarEntry(schemes, "d2dt2Schemes", "default", c.d2dt2Scheme);
        }
    }
    if (editSchemes && !c.gradientScheme.empty()) setScalarEntry(schemes, "gradSchemes", "default", c.gradientScheme);
    if (editSchemes && !c.convectionScheme.empty()) setScalarEntry(schemes, "divSchemes", "div(phi,U)", c.convectionScheme);
    if (editSchemes && !c.laplacianScheme.empty()) setScalarEntry(schemes, "laplacianSchemes", "default", c.laplacianScheme);
    if (editSchemes && !c.interpolationScheme.empty()) setScalarEntry(schemes, "interpolationSchemes", "default", c.interpolationScheme);
    if (editSchemes && !c.surfaceNormalGradientScheme.empty()) setScalarEntry(schemes, "snGradSchemes", "default", c.surfaceNormalGradientScheme);
    if (editSchemes && !c.wallDistanceMethod.empty()) {
        if (c.wallDistanceMethod != "meshWave" && c.wallDistanceMethod != "Poisson"
            && c.wallDistanceMethod != "advectionDiffusion")
            throw PhysicsConfigurationError("Unsupported Foundation 14 wallDist method: " + c.wallDistanceMethod);
        if (findDictionaryBlock(schemes, "wallDist").open == std::string::npos) {
            schemes += "\nwallDist\n{\n    method          " + c.wallDistanceMethod + ";\n}\n";
        } else {
            setScalarEntry(schemes, "wallDist", "method", c.wallDistanceMethod);
        }
    }
    if ((isTwoEquationRasModel(c.turbulenceModel) || isLESKEqnModel(c.turbulenceModel)) && editSchemes) {
        ensureDivScheme(schemes, "div(phi,k)");
        if (!c.turbulenceConvectionScheme.empty())
            setScalarEntry(schemes, "divSchemes", "div(phi,k)", c.turbulenceConvectionScheme);
        if (editSolution) ensureLinearSolver(solution, "k");
        if (isKEpsilonFamily(c.turbulenceModel)) {
            ensureDivScheme(schemes, "div(phi,epsilon)");
            if (!c.turbulenceConvectionScheme.empty())
                setScalarEntry(schemes, "divSchemes", "div(phi,epsilon)", c.turbulenceConvectionScheme);
            if (editSolution) ensureLinearSolver(solution, "epsilon");
        } else if (isKOmegaFamily(c.turbulenceModel)) {
            ensureDivScheme(schemes, "div(phi,omega)");
            if (!c.turbulenceConvectionScheme.empty())
                setScalarEntry(schemes, "divSchemes", "div(phi,omega)", c.turbulenceConvectionScheme);
            if (editSolution) ensureLinearSolver(solution, "omega");
        }
    } else if (isSpalartAllmaras(c.turbulenceModel)) {
        if (editSchemes) {
            ensureDivScheme(schemes, "div(phi,nuTilda)");
            if (!c.turbulenceConvectionScheme.empty())
                setScalarEntry(schemes, "divSchemes", "div(phi,nuTilda)", c.turbulenceConvectionScheme);
        }
        if (editSolution) ensureLinearSolver(solution, "nuTilda");
    }
    if (editSolution && updatePressureReference) {
        const auto pressureBlock = findDictionaryBlock(solution, "PIMPLE").open != std::string::npos
            ? std::string("PIMPLE")
            : findDictionaryBlock(solution, "PISO").open != std::string::npos
                ? std::string("PISO") : std::string("SIMPLE");
        setScalarEntry(solution, pressureBlock, "pRefCell", std::to_string(c.pressureReferenceCell));
        setScalarEntry(solution, pressureBlock, "pRefValue", number(c.pressureReferenceValue));
    }
    if (editSchemes) files["system/fvSchemes"] = schemes;
    if (editSolution) files["system/fvSolution"] = solution;
    return files;
}

std::uint64_t uniqueStamp()
{
    return static_cast<std::uint64_t>(std::chrono::high_resolution_clock::now()
        .time_since_epoch().count());
}

void writeAtomically(const std::filesystem::path& destination, const std::string& contents,
                     std::uint64_t stamp)
{
    if (std::filesystem::is_symlink(destination)) {
        throw PhysicsConfigurationError("Refusing to replace symbolic link: " + destination.string());
    }
    const auto temporary = destination.string() + ".cfdw-tmp-" + std::to_string(stamp);
    const auto displaced = destination.string() + ".cfdw-old-" + std::to_string(stamp);
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        if (!stream) throw PhysicsConfigurationError("Cannot create temporary file: " + temporary);
        stream.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        stream.flush();
        if (!stream) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw PhysicsConfigurationError("Failed while writing temporary file: " + temporary);
        }
    }

    std::error_code error;
    const bool hadDestination = std::filesystem::exists(destination);
    if (hadDestination) {
        std::filesystem::rename(destination, displaced, error);
        if (error) {
            std::filesystem::remove(temporary);
            throw PhysicsConfigurationError("Cannot stage existing file: " + destination.string());
        }
    }
    std::filesystem::rename(temporary, destination, error);
    if (error) {
        if (hadDestination) {
            std::error_code restoreError;
            std::filesystem::rename(displaced, destination, restoreError);
        }
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw PhysicsConfigurationError("Cannot install configured file: " + destination.string());
    }
    if (hadDestination) std::filesystem::remove(displaced, error);
}

} // namespace

const char* turbulenceModelName(TurbulenceModel model) noexcept
{
    switch (model) {
    case TurbulenceModel::Laminar: return "Laminar";
    case TurbulenceModel::KEpsilon: return "k-epsilon";
    case TurbulenceModel::RNGkEpsilon: return "RNG k-epsilon";
    case TurbulenceModel::RealizableKE: return "realizable k-epsilon";
    case TurbulenceModel::KOmegaSST: return "k-omega SST";
    case TurbulenceModel::KOmega: return "k-omega";
    case TurbulenceModel::KOmega2006: return "k-omega 2006";
    case TurbulenceModel::KOmegaSSTSAS: return "k-omega SST-SAS";
    case TurbulenceModel::SpalartAllmaras: return "Spalart-Allmaras";
    case TurbulenceModel::LESSmagorinsky: return "LES Smagorinsky";
    case TurbulenceModel::LESWALE: return "LES WALE";
    case TurbulenceModel::LESkEqn: return "LES kEqn";
    case TurbulenceModel::LESdynamicKEqn: return "LES dynamicKEqn";
    case TurbulenceModel::LaheyKEpsilon: return "Lahey k-epsilon (multiphaseEuler)";
    case TurbulenceModel::KOmegaSSTSato: return "k-omega SST Sato (multiphaseEuler)";
    case TurbulenceModel::ContinuousGasKEpsilon: return "continuous-gas k-epsilon (multiphaseEuler)";
    case TurbulenceModel::MixtureKEpsilon: return "mixture k-epsilon (multiphaseEuler)";
    case TurbulenceModel::LESSmagorinskyZhang: return "LES Smagorinsky-Zhang (multiphaseEuler)";
    case TurbulenceModel::LESNicenoKEqn: return "LES Niceno kEqn (multiphaseEuler)";
    case TurbulenceModel::LESContinuousGasKEqn: return "LES continuous-gas kEqn (multiphaseEuler)";
    }
    return "Unknown";
}

const char* boundaryRoleName(BoundaryRole role) noexcept
{
    switch (role) {
    case BoundaryRole::Unassigned: return "Unassigned";
    case BoundaryRole::Inlet: return "Inlet";
    case BoundaryRole::Outlet: return "Outlet";
    case BoundaryRole::Wall: return "Wall";
    case BoundaryRole::MovingWall: return "Moving wall";
    case BoundaryRole::Symmetry: return "Symmetry";
    case BoundaryRole::Empty: return "Empty";
    case BoundaryRole::Open: return "Open";
    }
    return "Unknown";
}

std::vector<CasePatchDefinition> PhysicsConfigurationService::discoverPatches(
    const std::filesystem::path& caseDirectory)
{
    const auto polyBoundary = caseDirectory / "constant" / "polyMesh" / "boundary";
    const auto blockMesh = caseDirectory / "system" / "blockMeshDict";
    if (std::filesystem::is_regular_file(polyBoundary)) {
        auto patches = parsePatchBlocks(readText(polyBoundary));
        if (patches.empty()) throw PhysicsConfigurationError("No boundary patches were found in constant/polyMesh/boundary.");
        return patches;
    }
    if (std::filesystem::is_regular_file(blockMesh)) {
        auto patches = parsePatchBlocks(readText(blockMesh));
        if (patches.empty()) throw PhysicsConfigurationError("No boundary patches were found in system/blockMeshDict.");
        return patches;
    }
    throw PhysicsConfigurationError("No OpenFOAM mesh boundary was found. Generate a blockMeshDict or convert/import a mesh first.");
}

namespace {

bool supportedScheme(const std::string& scheme, const std::string& category)
{
    static const std::set<std::string> ddt{
        "steadyState", "Euler", "backward", "CrankNicolson 0.5", "CrankNicolson 0.9",
        "CrankNicolson 1", "localEuler"};
    static const std::set<std::string> grad{
        "Gauss linear", "cellLimited Gauss linear 1", "cellLimited Gauss linear 0.5",
        "leastSquares", "Gauss cubic"};
    static const std::set<std::string> div{
        "Gauss upwind", "bounded Gauss upwind", "Gauss linear", "Gauss linearUpwind grad(U)",
        "Gauss linearUpwindV grad(U)", "bounded Gauss linearUpwindV grad(U)",
        "bounded Gauss linearUpwind grad(U)", "Gauss LUST grad(U)", "bounded Gauss LUST grad(U)",
        "Gauss limitedLinear 1", "Gauss limitedLinearV 1", "bounded Gauss limitedLinear 1",
        "bounded Gauss limitedLinearV 1", "Gauss vanLeer", "Gauss vanAlbada", "Gauss MUSCL"};
    static const std::set<std::string> laplacian{
        "Gauss linear corrected", "Gauss linear limited corrected 0.33",
        "Gauss linear limited corrected 0.5", "Gauss linear uncorrected", "Gauss linear orthogonal"};
    static const std::set<std::string> snGrad{
        "corrected", "limited corrected 0.33", "limited corrected 0.5", "orthogonal", "uncorrected"};
    static const std::set<std::string> interpolation{
        "linear", "cubic", "harmonic", "midPoint", "skewCorrected", "upwind", "downwind"};
    if (category == "ddt" && ddt.count(scheme) != 0) return true;
    if (category == "grad" && grad.count(scheme) != 0) return true;
    if (category == "div" && div.count(scheme) != 0) return true;
    if (category == "laplacian" && laplacian.count(scheme) != 0) return true;
    if (category == "snGrad" && snGrad.count(scheme) != 0) return true;
    if (category == "interpolation" && interpolation.count(scheme) != 0) return true;
    // Allow advanced users to enter any scheme keyword/coefficients from the
    // local Foundation 14 installation, but keep entries on one safe line.
    static const std::regex safeScheme(R"(^[A-Za-z0-9_().<>/ +*=-]+$)");
    return !scheme.empty() && std::regex_match(scheme, safeScheme);
}

bool hasExplicitConditions(const PhysicsConfiguration& c)
{
    return !c.patches.empty() && std::all_of(c.patches.begin(), c.patches.end(), [](const auto& patch) {
        return !patch.velocityCondition.empty() && !patch.pressureCondition.empty();
    });
}

bool isValidConditionName(const std::string& name)
{
    return validWord(name);
}

} // namespace

std::vector<std::string> PhysicsConfigurationService::validateConfiguration(
    const PhysicsConfiguration& c)
{
    std::vector<std::string> errors;
    if (c.caseDirectory.empty() || !std::filesystem::is_directory(c.caseDirectory)) {
        errors.emplace_back("An existing OpenFOAM case directory is required.");
    } else {
        const auto controlPath = c.caseDirectory / "system" / "controlDict";
        const auto schemesPath = c.caseDirectory / "system" / "fvSchemes";
        const auto solutionPath = c.caseDirectory / "system" / "fvSolution";
        if (!std::filesystem::is_regular_file(controlPath)) errors.emplace_back("The case is missing system/controlDict.");
        if (!std::filesystem::is_regular_file(schemesPath)) errors.emplace_back("The case is missing system/fvSchemes.");
        if (!std::filesystem::is_regular_file(solutionPath)) errors.emplace_back("The case is missing system/fvSolution.");
        if (std::filesystem::is_regular_file(controlPath)) {
            try {
                const std::string control = stripComments(readText(controlPath));
                static const std::regex singlePhaseSolver(R"((^|\n)[ \t]*solver[ \t]+incompressibleFluid[ \t]*;)" );
                static const std::regex vofSolver(R"((^|\n)[ \t]*solver[ \t]+incompressibleVoF[ \t]*;)" );
                if (!std::regex_search(control, singlePhaseSolver)
                    && !(isVofCaseDirectory(c.caseDirectory) && std::regex_search(control, vofSolver))) {
                    errors.emplace_back("Phase 6 supports OpenFOAM Foundation 14 incompressibleFluid cases and marked incompressibleVoF cases.");
                }
            } catch (const std::exception& error) {
                errors.emplace_back(error.what());
            }
        }
    }

    if (!finitePositive(c.density)) errors.emplace_back("Fluid density must be finite and greater than zero [kg/m3].");
    if (!finitePositive(c.dynamicViscosity)) errors.emplace_back("Dynamic viscosity must be finite and greater than zero [Pa s].");
    if (isEulerianOnlyTurbulenceModel(c.turbulenceModel)) {
        errors.emplace_back("The selected model is registered for Foundation 14 multiphaseEuler phase-compressible transport, not incompressibleFluid. Use the Eulerian case workflow.");
    } else if (c.turbulenceModel != TurbulenceModel::Laminar
        && !isRasTurbulenceModel(c.turbulenceModel)
        && !isLesTurbulenceModel(c.turbulenceModel)) {
        errors.emplace_back("Unsupported turbulence model selected.");
    }
    if (c.turbulenceWallTreatment == TurbulenceWallTreatment::ContinuousSpalding
        && !isTwoEquationRasModel(c.turbulenceModel)) {
        errors.emplace_back("Continuous Spalding wall treatment is available only for two-equation RANS models (k-epsilon/k-omega).");
    }
    const auto vectorFinite = [](const std::array<double, 3>& v) {
        return finite(v[0]) && finite(v[1]) && finite(v[2]);
    };
    if (!vectorFinite(c.inletVelocity)) errors.emplace_back("Inlet velocity components must be finite.");
    if (!vectorFinite(c.movingWallVelocity)) errors.emplace_back("Moving-wall velocity components must be finite.");
    if (!vectorFinite(c.initialVelocity)) errors.emplace_back("Initial velocity components must be finite.");
    if (!finite(c.outletKinematicPressure)) errors.emplace_back("Outlet kinematic pressure must be finite.");
    if (!finite(c.initialKinematicPressure)) errors.emplace_back("Initial kinematic pressure must be finite.");
    if (c.pressureReferenceCell < 0) errors.emplace_back("Pressure reference cell index cannot be negative.");
    if (!finite(c.pressureReferenceValue)) errors.emplace_back("Pressure reference value must be finite.");
    if (requiresTurbulenceIntensityInitialization(c.turbulenceModel)) {
        if (!finite(c.turbulenceIntensity) || c.turbulenceIntensity <= 0.0 || c.turbulenceIntensity >= 1.0)
            errors.emplace_back("Turbulence intensity must be between 0 and 1 (exclusive); enter 0.05 for 5%.");
        if (!finitePositive(c.turbulenceLengthScale)) errors.emplace_back("Turbulence length scale must be finite and positive [m].");
    }

    if (!c.ddtScheme.empty() && !supportedScheme(c.ddtScheme, "ddt"))
        errors.emplace_back("Unsupported Foundation 14 ddt scheme selection: " + c.ddtScheme);
    if (!c.d2dt2Scheme.empty() && c.d2dt2Scheme != "Euler")
        errors.emplace_back("Foundation 14 supports only Euler for d2dt2Schemes/default.");
    if (!c.ddtScheme.empty() && std::filesystem::is_regular_file(c.caseDirectory / "system/fvSolution")) {
        try {
            const auto solutionText = stripComments(readText(c.caseDirectory / "system/fvSolution"));
            const bool hasSimple = solutionText.find("SIMPLE") != std::string::npos;
            const bool hasPiso = solutionText.find("PISO") != std::string::npos;
            const bool hasPimple = solutionText.find("PIMPLE") != std::string::npos;
            const bool transientDdt = c.ddtScheme == "Euler" || c.ddtScheme == "backward"
                || c.ddtScheme.rfind("CrankNicolson", 0) == 0;
            const bool steadyDdt = c.ddtScheme == "steadyState" || c.ddtScheme == "localEuler";
            const bool transientPressureVelocity = hasPiso || hasPimple;
            if (transientDdt && hasSimple && !transientPressureVelocity)
                errors.emplace_back("The selected case uses steady SIMPLE controls. Euler/backward/CrankNicolson require a transient PISO/PIMPLE algorithm; do not change ddtSchemes alone.");
            if (steadyDdt && transientPressureVelocity && !hasSimple)
                errors.emplace_back("The selected case uses transient PISO/PIMPLE controls. steadyState/localEuler cannot be used as the physical time integrator for this transient case.");
            if (!hasSimple && !hasPiso && !hasPimple)
                errors.emplace_back("Cannot establish whether the selected case uses SIMPLE, PISO or PIMPLE; refusing to change its time scheme without matching solution controls.");
        } catch (const std::exception& error) {
            errors.emplace_back(std::string("Cannot validate time-scheme compatibility: ") + error.what());
        }
    }
    if (!c.gradientScheme.empty() && !supportedScheme(c.gradientScheme, "grad"))
        errors.emplace_back("Unsupported Foundation 14 gradient scheme selection: " + c.gradientScheme);
    if (!c.convectionScheme.empty() && !supportedScheme(c.convectionScheme, "div"))
        errors.emplace_back("Unsupported Foundation 14 convection scheme selection: " + c.convectionScheme);
    if (!c.turbulenceConvectionScheme.empty() && !supportedScheme(c.turbulenceConvectionScheme, "div"))
        errors.emplace_back("Unsupported Foundation 14 turbulence convection scheme selection: " + c.turbulenceConvectionScheme);
    if (!c.wallDistanceMethod.empty() && c.wallDistanceMethod != "meshWave"
        && c.wallDistanceMethod != "Poisson" && c.wallDistanceMethod != "advectionDiffusion")
        errors.emplace_back("Unsupported Foundation 14 wallDist method selection: " + c.wallDistanceMethod);
    if (!c.laplacianScheme.empty() && !supportedScheme(c.laplacianScheme, "laplacian"))
        errors.emplace_back("Unsupported Foundation 14 laplacian scheme selection: " + c.laplacianScheme);
    if (!c.surfaceNormalGradientScheme.empty() && !supportedScheme(c.surfaceNormalGradientScheme, "snGrad"))
        errors.emplace_back("Unsupported Foundation 14 surface-normal gradient scheme selection: " + c.surfaceNormalGradientScheme);

    const bool explicitConditions = hasExplicitConditions(c);
    if (c.patches.empty()) errors.emplace_back("At least one boundary patch must be configured.");
    if (std::filesystem::is_directory(c.caseDirectory)) {
        try {
            const auto meshPatches = discoverPatches(c.caseDirectory);
            std::map<std::string, std::string> actualTypes;
            for (const auto& meshPatch : meshPatches) actualTypes.emplace(meshPatch.name, meshPatch.meshType);
            std::set<std::string> configuredNames;
            for (const auto& configured : c.patches) {
                configuredNames.insert(configured.name);
                const auto actual = actualTypes.find(configured.name);
                if (actual == actualTypes.end()) {
                    errors.emplace_back("Configured patch '" + configured.name + "' does not exist in the selected case mesh.");
                } else if (actual->second != configured.meshType) {
                    errors.emplace_back("Mesh type for patch '" + configured.name + "' changed after the setup dialog was opened; reload the patch list.");
                }
            }
            for (const auto& actual : actualTypes) {
                if (configuredNames.count(actual.first) == 0) {
                    errors.emplace_back("Mesh patch '" + actual.first + "' has no boundary role assignment.");
                }
            }
        } catch (const std::exception& error) {
            errors.emplace_back(std::string("Cannot validate the case mesh patch list: ") + error.what());
        }
    }
    std::set<std::string> names;
    std::size_t inletCount = 0;
    std::size_t outletCount = 0;
    std::size_t movingWallCount = 0;
    for (const auto& patch : c.patches) {
        if (!validWord(patch.name)) errors.emplace_back("Invalid OpenFOAM patch name: " + patch.name);
        if (!names.insert(patch.name).second) errors.emplace_back("Duplicate patch configuration: " + patch.name);
        const auto existingType = lower(patch.meshType);
        if (!explicitConditions) {
            if (patch.role == BoundaryRole::Unassigned) errors.emplace_back("Assign a boundary role to patch '" + patch.name + "'.");
            if (patch.role == BoundaryRole::Inlet) ++inletCount;
            if (patch.role == BoundaryRole::Outlet) ++outletCount;
            if (patch.role == BoundaryRole::MovingWall) ++movingWallCount;
            if (patch.role == BoundaryRole::MovingWall && existingType != "wall")
                errors.emplace_back("Moving-wall patch '" + patch.name + "' must have mesh type wall.");
            if (existingType == "empty" && patch.role != BoundaryRole::Empty)
                errors.emplace_back("Patch '" + patch.name + "' is an empty 2D patch and must keep the Empty role.");
        } else {
            if (!isValidConditionName(patch.velocityCondition))
                errors.emplace_back("Patch '" + patch.name + "' has an invalid U condition name.");
            if (!isValidConditionName(patch.pressureCondition))
                errors.emplace_back("Patch '" + patch.name + "' has an invalid p condition name.");
            if (!vectorFinite(patch.velocityValue) || !finite(patch.pressureValue))
                errors.emplace_back("Patch '" + patch.name + "' has a non-finite boundary value.");
            const auto validateExtra = [&errors, &patch](const std::string& value, const char* field) {
                if (value.empty()) return;
                int braceDepth = 0;
                bool balanced = true;
                for (const char character : value) {
                    if (character == '{') ++braceDepth;
                    else if (character == '}' && --braceDepth < 0) balanced = false;
                }
                balanced = balanced && braceDepth == 0;
                static const std::regex typeOverride(R"(\btype\s+[A-Za-z_])");
                if (value.find("#include") != std::string::npos || std::regex_search(value, typeOverride)
                    || value.find(';') == std::string::npos || !balanced) {
                    errors.emplace_back("Additional " + std::string(field) + " entries for patch '" + patch.name
                        + "' must be balanced OpenFOAM dictionary entries ending in semicolons; type overrides and #include are not accepted.");
                }
            };
            validateExtra(patch.velocityAdditionalEntries, "U");
            validateExtra(patch.pressureAdditionalEntries, "p");
            const auto constraint = existingType == "empty" ? std::string("empty")
                : existingType == "wedge" || existingType == "wedgepatch" ? std::string("wedge")
                : existingType == "cyclic" || existingType == "cyclicami" ? std::string("cyclic")
                : existingType == "symmetryplane" || existingType == "symmetry" ? std::string("symmetryPlane") : std::string{};
            const auto matchesConstraint = [&constraint, &existingType](const std::string& fieldCondition) {
                if ((existingType == "symmetryplane" || existingType == "symmetry")
                    && (fieldCondition == "symmetry" || fieldCondition == "symmetryPlane")) return true;
                return fieldCondition == constraint;
            };
            if (!constraint.empty() && (!matchesConstraint(patch.velocityCondition) || !matchesConstraint(patch.pressureCondition)))
                errors.emplace_back("Patch '" + patch.name + "' is a " + existingType
                    + " mesh constraint and must use matching U and p field conditions (" + constraint + ").");
        }
    }
    if (!explicitConditions) {
        if (inletCount == 0 && outletCount == 0 && movingWallCount == 0) {
            errors.emplace_back("Configure an inlet/outlet pair for open flow, or at least one Moving wall for a closed driven-flow case.");
        } else if ((inletCount == 0) != (outletCount == 0)) {
            errors.emplace_back("Open-flow cases must configure both an inlet and outlet; a closed moving-wall case must not configure only one.");
        }
    }
    if (!explicitConditions && inletCount > 0) {
        const double inletSpeed = std::sqrt(c.inletVelocity[0] * c.inletVelocity[0]
            + c.inletVelocity[1] * c.inletVelocity[1] + c.inletVelocity[2] * c.inletVelocity[2]);
        if (!finitePositive(inletSpeed)) errors.emplace_back("Inlet velocity magnitude must be greater than zero.");
    }
    if (!explicitConditions && movingWallCount > 0) {
        const double wallSpeed = std::sqrt(c.movingWallVelocity[0] * c.movingWallVelocity[0]
            + c.movingWallVelocity[1] * c.movingWallVelocity[1] + c.movingWallVelocity[2] * c.movingWallVelocity[2]);
        if (!finitePositive(wallSpeed)) errors.emplace_back("Moving-wall velocity magnitude must be greater than zero.");
    }
    return errors;
}

TurbulenceInitialValues PhysicsConfigurationService::calculateTurbulenceValues(
    double inletSpeed, double intensity, double lengthScale)
{
    if (!finitePositive(inletSpeed) || !finite(intensity) || intensity <= 0.0 || intensity >= 1.0
        || !finitePositive(lengthScale)) {
        throw PhysicsConfigurationError("Turbulence initialisation requires positive speed/length and intensity between 0 and 1.");
    }
    TurbulenceInitialValues values;
    values.k = 1.5 * std::pow(inletSpeed * intensity, 2.0);
    values.epsilon = std::pow(cMu, 0.75) * std::pow(values.k, 1.5) / lengthScale;
    values.omega = std::sqrt(values.k) / (std::pow(cMu, 0.25) * lengthScale);
    if (!finitePositive(values.k) || !finitePositive(values.epsilon) || !finitePositive(values.omega)) {
        throw PhysicsConfigurationError("Derived turbulence initial values are outside the supported numerical range.");
    }
    return values;
}

PhysicsConfigurationResult PhysicsConfigurationService::apply(
    const PhysicsConfiguration& c, PhysicsConfigurationScope scope) const
{
    std::vector<std::string> errors;
    const auto requireCaseDirectory = [&]() {
        if (c.caseDirectory.empty() || !std::filesystem::is_directory(c.caseDirectory))
            errors.emplace_back("An existing OpenFOAM case directory is required.");
    };
    if (scope == PhysicsConfigurationScope::All) {
        errors = validateConfiguration(c);
    } else {
        // Validate only the selected tree task. A Materials edit, for example,
        // must not be blocked by an unrelated boundary or scheme configuration.
        requireCaseDirectory();
        switch (scope) {
        case PhysicsConfigurationScope::All:
            break;
        case PhysicsConfigurationScope::Materials:
            if (!finitePositive(c.density)) errors.emplace_back("Fluid density must be finite and greater than zero [kg/m3].");
            if (!finitePositive(c.dynamicViscosity)) errors.emplace_back("Dynamic viscosity must be finite and greater than zero [Pa s].");
            break;
        case PhysicsConfigurationScope::FluidModels:
            if ((c.turbulenceModel != TurbulenceModel::Laminar
                && !isRasTurbulenceModel(c.turbulenceModel)
                && !isLesTurbulenceModel(c.turbulenceModel))
                || isEulerianOnlyTurbulenceModel(c.turbulenceModel))
                errors.emplace_back("The selected Foundation 14 momentum-transport model is not supported by this structured editor; use Native Dictionary mode to preserve it.");
            if (c.turbulenceWallTreatment == TurbulenceWallTreatment::ContinuousSpalding
                && !isTwoEquationRasModel(c.turbulenceModel))
                errors.emplace_back("Continuous Spalding wall treatment is available only for two-equation RANS models.");
            if (requiresTurbulenceIntensityInitialization(c.turbulenceModel)) {
                if (!finite(c.turbulenceIntensity) || c.turbulenceIntensity <= 0.0 || c.turbulenceIntensity >= 1.0)
                    errors.emplace_back("Turbulence intensity must be between 0 and 1 (exclusive).");
                if (!finitePositive(c.turbulenceLengthScale)) errors.emplace_back("Turbulence length scale must be finite and positive [m].");
                const double speed = std::sqrt(c.inletVelocity[0] * c.inletVelocity[0]
                    + c.inletVelocity[1] * c.inletVelocity[1] + c.inletVelocity[2] * c.inletVelocity[2]);
                const double wallSpeed = std::sqrt(c.movingWallVelocity[0] * c.movingWallVelocity[0]
                    + c.movingWallVelocity[1] * c.movingWallVelocity[1] + c.movingWallVelocity[2] * c.movingWallVelocity[2]);
                if (!finitePositive(std::max(speed, wallSpeed)))
                    errors.emplace_back("RAS field initialization requires a positive characteristic inlet or moving-wall speed.");
                if (c.patches.empty()) errors.emplace_back("The case mesh must have discovered boundary patches before generating RAS fields.");
            }
            break;
        case PhysicsConfigurationScope::NumericalSchemes:
            if (!std::filesystem::is_directory(c.caseDirectory / "system"))
                errors.emplace_back("The selected case is missing its system directory.");
            if (!c.ddtScheme.empty() && !supportedScheme(c.ddtScheme, "ddt")) errors.emplace_back("Unsupported Foundation 14 ddt scheme: " + c.ddtScheme);
            if (!c.d2dt2Scheme.empty() && c.d2dt2Scheme != "Euler") errors.emplace_back("Foundation 14 supports only Euler for d2dt2Schemes/default.");
            if (!c.gradientScheme.empty() && !supportedScheme(c.gradientScheme, "grad")) errors.emplace_back("Unsupported Foundation 14 gradient scheme: " + c.gradientScheme);
            if (!c.convectionScheme.empty() && !supportedScheme(c.convectionScheme, "div")) errors.emplace_back("Unsupported Foundation 14 convection scheme: " + c.convectionScheme);
            if (!c.turbulenceConvectionScheme.empty() && !supportedScheme(c.turbulenceConvectionScheme, "div")) errors.emplace_back("Unsupported Foundation 14 turbulence convection scheme: " + c.turbulenceConvectionScheme);
            if (!c.laplacianScheme.empty() && !supportedScheme(c.laplacianScheme, "laplacian")) errors.emplace_back("Unsupported Foundation 14 laplacian scheme: " + c.laplacianScheme);
            if (!c.interpolationScheme.empty() && !supportedScheme(c.interpolationScheme, "interpolation")) errors.emplace_back("Unsupported Foundation 14 interpolation scheme: " + c.interpolationScheme);
            if (!c.surfaceNormalGradientScheme.empty() && !supportedScheme(c.surfaceNormalGradientScheme, "snGrad")) errors.emplace_back("Unsupported Foundation 14 snGrad scheme: " + c.surfaceNormalGradientScheme);
            if (!c.wallDistanceMethod.empty() && c.wallDistanceMethod != "meshWave" && c.wallDistanceMethod != "Poisson" && c.wallDistanceMethod != "advectionDiffusion") errors.emplace_back("Unsupported Foundation 14 wallDist method: " + c.wallDistanceMethod);
            if (!c.ddtScheme.empty() && std::filesystem::is_regular_file(c.caseDirectory / "system" / "fvSolution")) {
                try {
                    const std::string solution = stripComments(readText(c.caseDirectory / "system" / "fvSolution"));
                    const bool simple = findDictionaryBlock(solution, "SIMPLE").open != std::string::npos;
                    const bool piso = findDictionaryBlock(solution, "PISO").open != std::string::npos;
                    const bool pimple = findDictionaryBlock(solution, "PIMPLE").open != std::string::npos;
                    const bool transientDdt = c.ddtScheme == "Euler" || c.ddtScheme == "backward"
                        || c.ddtScheme.rfind("CrankNicolson", 0) == 0;
                    const bool steadyDdt = c.ddtScheme == "steadyState" || c.ddtScheme == "localEuler";
                    if (transientDdt && simple && !piso && !pimple)
                        errors.emplace_back("The selected case uses steady SIMPLE controls. Euler/backward/CrankNicolson requires a transient PISO/PIMPLE algorithm.");
                    if (steadyDdt && (piso || pimple) && !simple)
                        errors.emplace_back("The selected case uses transient PISO/PIMPLE controls. Select a transient ddt scheme or change the algorithm deliberately.");
                    if (!simple && !piso && !pimple)
                        errors.emplace_back("Cannot establish whether the case uses SIMPLE, PISO or PIMPLE; refusing the time-scheme change.");
                } catch (const std::exception& error) {
                    errors.emplace_back(std::string("Cannot validate ddtSchemes compatibility: ") + error.what());
                }
            }
            break;
        case PhysicsConfigurationScope::BoundaryConditions: {
            if (c.patches.empty()) errors.emplace_back("At least one mesh patch must be configured.");
            const bool explicitConditions = hasExplicitConditions(c);
            std::set<std::string> names;
            for (const auto& patch : c.patches) {
                if (!validWord(patch.name)) errors.emplace_back("Invalid OpenFOAM patch name: " + patch.name);
                if (!names.insert(patch.name).second) errors.emplace_back("Duplicate patch configuration: " + patch.name);
                if (explicitConditions) {
                    if (!isValidConditionName(patch.velocityCondition)) errors.emplace_back("Patch '" + patch.name + "' has an invalid U condition name.");
                    if (!isValidConditionName(patch.pressureCondition)) errors.emplace_back("Patch '" + patch.name + "' has an invalid p condition name.");
                } else if (patch.role == BoundaryRole::Unassigned) {
                    errors.emplace_back("Assign a boundary role to patch '" + patch.name + "'.");
                }
                if (!std::all_of(patch.velocityValue.begin(), patch.velocityValue.end(), [](double v) { return finite(v); }) || !finite(patch.pressureValue))
                    errors.emplace_back("Patch '" + patch.name + "' has a non-finite boundary value.");
            }
            break;
        }
        case PhysicsConfigurationScope::Initialization:
            if (!std::all_of(c.initialVelocity.begin(), c.initialVelocity.end(), [](double v) { return finite(v); }))
                errors.emplace_back("Initial velocity components must be finite.");
            if (!finite(c.initialKinematicPressure)) errors.emplace_back("Initial pressure must be finite.");
            if (c.patches.empty()) errors.emplace_back("Mesh patches must be discovered before field initialization.");
            if (requiresTurbulenceIntensityInitialization(c.turbulenceModel)) {
                if (!finite(c.turbulenceIntensity) || c.turbulenceIntensity <= 0.0 || c.turbulenceIntensity >= 1.0)
                    errors.emplace_back("Turbulence intensity must be between 0 and 1 (exclusive).");
                if (!finitePositive(c.turbulenceLengthScale)) errors.emplace_back("Turbulence length scale must be finite and positive [m].");
            }
            break;
        }
    }
    if (!errors.empty()) {
        std::ostringstream message;
        message << "Physics configuration is invalid for the selected task:";
        for (const auto& error : errors) message << "\n - " << error;
        throw PhysicsConfigurationError(message.str());
    }

    const auto target = std::filesystem::absolute(c.caseDirectory).lexically_normal();
    for (const auto& directory : {target, target / "0", target / "constant", target / "constant" / "polyMesh",
                                  target / "system", target / ".cfdworkbench-backups"}) {
        if (std::filesystem::is_symlink(directory)) {
            throw PhysicsConfigurationError("Refusing to modify a case through symbolic-link directory: " + directory.string());
        }
    }
    try {
        // Both CAD/ShipMesher and imported-mesh routes converge on this
        // idempotent workspace initializer before any scoped dictionary edit.
        // It creates only missing baseline dictionaries and preserves all
        // existing solver-, mesher- and user-owned content.
        (void)OpenFoamCaseScaffoldGenerator::ensureStandardCaseWorkspace(target);
    } catch (const std::exception& error) {
        throw PhysicsConfigurationError(std::string("Cannot initialize the active OpenFOAM case workspace: ") + error.what());
    }

    const bool hasInlet = std::any_of(c.patches.begin(), c.patches.end(), [](const auto& patch) {
        return patch.role == BoundaryRole::Inlet;
    });
    const auto& characteristicVelocity = hasInlet ? c.inletVelocity : c.movingWallVelocity;
    const double inletSpeed = std::sqrt(characteristicVelocity[0] * characteristicVelocity[0]
        + characteristicVelocity[1] * characteristicVelocity[1]
        + characteristicVelocity[2] * characteristicVelocity[2]);
    const bool needsTurbulenceFields = requiresTurbulenceInitialization(c.turbulenceModel)
        && (scope == PhysicsConfigurationScope::All || scope == PhysicsConfigurationScope::FluidModels
            || scope == PhysicsConfigurationScope::Initialization);
    TurbulenceInitialValues turbulence;
    if (needsTurbulenceFields && requiresTurbulenceIntensityInitialization(c.turbulenceModel))
        turbulence = calculateTurbulenceValues(inletSpeed, c.turbulenceIntensity, c.turbulenceLengthScale);
    if (needsTurbulenceFields && isSpalartAllmaras(c.turbulenceModel))
        turbulence.nuTilda = 3.0 * (c.dynamicViscosity / c.density);

    const bool editSchemes = scope == PhysicsConfigurationScope::All
        || scope == PhysicsConfigurationScope::NumericalSchemes
        || scope == PhysicsConfigurationScope::FluidModels;
    const bool editSolution = scope == PhysicsConfigurationScope::All
        || scope == PhysicsConfigurationScope::FluidModels;
    const bool updatePressureReference = scope == PhysicsConfigurationScope::All;
    auto files = renderConfigurationFiles(c, turbulence, editSchemes, editSolution, updatePressureReference);

    // Imported-mesh cases carry a serialised engineering model and a compact
    // model manifest. Keep both in sync when the GUI changes turbulence so a
    // later reopen/validation does not restore stale model metadata.
    if (scope == PhysicsConfigurationScope::All || scope == PhysicsConfigurationScope::FluidModels) {
        const auto modelMetadataPath = target / "system" / "cfdw-model.properties";
        if (std::filesystem::is_regular_file(modelMetadataPath)) {
            auto metadata = readText(modelMetadataPath);
            setMetadataEntry(metadata, "turbulence_model", turbulenceMetadataToken(c.turbulenceModel));
            setMetadataEntry(metadata, "turbulence_k", number(turbulence.k));
            setMetadataEntry(metadata, "turbulence_epsilon", number(turbulence.epsilon));
            setMetadataEntry(metadata, "turbulence_omega", number(turbulence.omega));
            files["system/cfdw-model.properties"] = std::move(metadata);
        }
        const auto engineeringModelPath = target / "system" / "cfdw-engineering-model.cfg";
        if (std::filesystem::is_regular_file(engineeringModelPath)) {
            auto engineeringModel = physics::deserializeEngineeringModelConfiguration(readText(engineeringModelPath));
            engineeringModel.turbulenceModel = c.turbulenceModel;
            engineeringModel.turbulenceWallTreatment = c.turbulenceWallTreatment;
            engineeringModel.turbulenceIntensity = c.turbulenceIntensity;
            engineeringModel.turbulenceLengthScale = c.turbulenceLengthScale;
            files["system/cfdw-engineering-model.cfg"] =
                physics::serializeEngineeringModelConfiguration(engineeringModel);
        }
    }

    // Each tree task owns a defined subset of the case. Filter the generated
    // transaction before touching disk, and preserve the complementary parts
    // of field files when changing only boundaryField or internalField.
    const auto keepOnly = [&files](const std::set<std::filesystem::path>& paths) {
        for (auto it = files.begin(); it != files.end();) {
            if (paths.count(it->first) == 0) it = files.erase(it);
            else ++it;
        }
    };
    switch (scope) {
    case PhysicsConfigurationScope::All:
        break;
    case PhysicsConfigurationScope::Materials:
        keepOnly({"constant/physicalProperties"});
        if (isVofCaseDirectory(target)) {
            throw PhysicsConfigurationError("VOF phase material properties are stored in constant/physicalProperties.<phase>. Edit the phase materials in Physics Model Selection; the single-phase physicalProperties editor is not applied to a VOF case.");
        }
        break;
    case PhysicsConfigurationScope::FluidModels: {
        // A turbulence-model change owns its transport model, required fields,
        // convection terms and linear-solver entries. Keep the rest of the
        // existing fvSchemes/fvSolution dictionaries intact.
        keepOnly({"constant/momentumTransport", "0/k", "0/nut", "0/epsilon", "0/omega", "0/nuTilda",
                  "system/fvSchemes", "system/fvSolution", "system/cfdw-model.properties",
                  "system/cfdw-engineering-model.cfg"});
        // Existing model fields are not regenerated: their initial values,
        // patch coefficients and custom entries belong to the user.
        for (const auto& field : {"0/k", "0/nut", "0/epsilon", "0/omega", "0/nuTilda"}) {
            const std::filesystem::path relative(field);
            const auto it = files.find(relative);
            if (it != files.end() && std::filesystem::is_regular_file(target / relative)) files.erase(it);
        }
        break;
    }
    case PhysicsConfigurationScope::NumericalSchemes:
        keepOnly({"system/fvSchemes"});
        break;
    case PhysicsConfigurationScope::BoundaryConditions: {
        const auto pressureField = isVofCaseDirectory(target) ? std::filesystem::path("0/p_rgh") : std::filesystem::path("0/p");
        keepOnly({"0/U", pressureField});
        for (auto& item : files) item.second = mergeExistingField(target / item.first, item.second, "boundaryField");
        break;
    }
    case PhysicsConfigurationScope::Initialization: {
        const auto pressureField = isVofCaseDirectory(target) ? std::filesystem::path("0/p_rgh") : std::filesystem::path("0/p");
        keepOnly({"0/U", pressureField, "0/k", "0/nut", "0/epsilon", "0/omega", "0/nuTilda"});
        for (auto& item : files) item.second = mergeExistingField(target / item.first, item.second, "internalField");
        break;
    }
    }
    if (files.empty()) throw PhysicsConfigurationError("The selected configuration task has no supported dictionary entries to write.");

    // Promote generic Gmsh/blockMesh patches to their physical OpenFOAM patch
    // types. Wall functions require a wall polyPatch; empty must remain empty.
    const auto boundaryPath = target / "constant" / "polyMesh" / "boundary";
    const auto blockMeshPath = target / "system" / "blockMeshDict";
    const bool hasPolyBoundary = std::filesystem::is_regular_file(boundaryPath);
    const bool hasBlockMesh = std::filesystem::is_regular_file(blockMeshPath);
    if (scope == PhysicsConfigurationScope::All && (hasPolyBoundary || hasBlockMesh)) {
        const auto updateBoundaryTypes = [&c](std::string meshBoundary) {
            for (const auto& patch : c.patches) {
                const auto meshType = lower(patch.meshType);
                if (meshType == "empty" || meshType == "symmetry" || meshType == "symmetryplane"
                    || meshType == "wedge" || meshType == "wedgepatch" || meshType == "cyclic"
                    || meshType == "cyclicami" || meshType == "processor" || meshType == "processorcyclic") continue;
                const auto desiredType = roleMeshType(patch.role);
                if (desiredType.empty()) continue;
                replacePatchMeshType(meshBoundary, patch.name, desiredType);
            }
            return meshBoundary;
        };
        if (hasPolyBoundary) {
            files["constant/polyMesh/boundary"] = updateBoundaryTypes(readText(boundaryPath));
        }
        if (hasBlockMesh) {
            files["system/blockMeshDict"] = updateBoundaryTypes(readText(blockMeshPath));
        }
    } else if (scope == PhysicsConfigurationScope::All) {
        throw PhysicsConfigurationError("Cannot update patch types: neither constant/polyMesh/boundary nor system/blockMeshDict exists.");
    }

    const auto stamp = uniqueStamp();
    const auto backupDirectory = target / ".cfdworkbench-backups" / ("phase6-" + std::to_string(stamp));
    std::error_code error;
    std::filesystem::create_directories(backupDirectory, error);
    if (error) throw PhysicsConfigurationError("Cannot create physics backup directory: " + error.message());

    std::set<std::filesystem::path> existed;
    for (const auto& item : files) {
        const auto destination = target / item.first;
        if (std::filesystem::is_symlink(destination)) {
            throw PhysicsConfigurationError("Refusing to replace symbolic-link file: " + destination.string());
        }
        if (std::filesystem::exists(destination)) {
            if (!std::filesystem::is_regular_file(destination)) {
                throw PhysicsConfigurationError("A configured target is not a regular file: " + destination.string());
            }
            const auto backup = backupDirectory / item.first;
            std::filesystem::create_directories(backup.parent_path(), error);
            if (error) throw PhysicsConfigurationError("Cannot create backup subdirectory: " + error.message());
            std::filesystem::copy_file(destination, backup, std::filesystem::copy_options::overwrite_existing, error);
            if (error) throw PhysicsConfigurationError("Cannot back up existing case file: " + destination.string());
            existed.insert(item.first);
        }
    }

    std::vector<std::filesystem::path> written;
    try {
        for (const auto& item : files) {
            const auto destination = target / item.first;
            std::filesystem::create_directories(destination.parent_path(), error);
            if (error) throw PhysicsConfigurationError("Cannot create case directory: " + error.message());
            writeAtomically(destination, item.second, stamp);
            written.push_back(item.first);
        }
    } catch (...) {
        // Best-effort transactional rollback: restore every old file from its
        // immutable backup, and remove files introduced by this operation.
        for (const auto& relative : written) {
            const auto destination = target / relative;
            std::error_code rollbackError;
            if (existed.count(relative) != 0) {
                std::filesystem::copy_file(backupDirectory / relative, destination,
                    std::filesystem::copy_options::overwrite_existing, rollbackError);
            } else {
                std::filesystem::remove(destination, rollbackError);
            }
        }
        throw;
    }

    PhysicsConfigurationResult result;
    result.caseDirectory = target;
    result.backupDirectory = backupDirectory;
    result.kinematicViscosity = c.dynamicViscosity / c.density;
    result.turbulenceValues = turbulence;
    for (const auto& item : files) result.filesWritten.push_back(target / item.first);
    return result;
}


namespace {

void setTopLevelScalarEntry(std::string& source, const std::string& key, const std::string& value)
{
    const std::regex pattern("(^|[\\n{;])([ \\t]*)" + escapeRegexWord(key) + R"([ \t]+[^;\n]*;)");
    if (std::regex_search(source, pattern)) {
        source = std::regex_replace(source, pattern, "$1$2" + key + " " + value + ";",
                                    std::regex_constants::format_first_only);
    } else {
        source += "\n" + key + " " + value + ";\n";
    }
}

void ensureTopLevelDictionary(std::string& source, const std::string& name,
                              const std::string& initialBody)
{
    if (findDictionaryBlock(source, name).open != std::string::npos) return;
    source += "\n" + name + "\n{\n" + initialBody + "\n}\n";
}

void ensureNestedDictionary(std::string& source, const std::string& parent,
                            const std::string& child, const std::string& initialBody)
{
    const auto parentBlock = findDictionaryBlock(source, parent);
    if (parentBlock.open == std::string::npos)
        throw PhysicsConfigurationError("Required OpenFOAM dictionary block is missing: " + parent);
    const std::string parentBody = blockContents(source, parentBlock);
    // Use the dictionary-aware scanner instead of a line-oriented regex:
    // valid OpenFOAM dictionaries may place sibling sub-dictionaries on one line.
    if (findDictionaryBlock(parentBody, child).open != std::string::npos) return;
    insertIntoBlock(source, parent, "    " + child + "\n    {\n" + initialBody + "\n    }");
}

void setNestedScalarEntry(std::string& source, const std::string& parent,
                          const std::string& child, const std::string& key,
                          const std::string& value, const std::string& initialBody = {})
{
    ensureNestedDictionary(source, parent, child, initialBody);
    const auto parentBlock = findDictionaryBlock(source, parent);
    std::string parentBody = blockContents(source, parentBlock);
    setScalarEntry(parentBody, child, key, value);
    source.replace(parentBlock.open + 1, parentBlock.close - parentBlock.open - 1, parentBody);
}

std::string scalarEntryValue(const std::string& source, const std::string& blockName,
                             const std::string& key, const std::string& fallback)
{
    std::string scope = source;
    if (!blockName.empty()) {
        const auto block = findDictionaryBlock(source, blockName);
        if (block.open == std::string::npos) return fallback;
        scope = blockContents(source, block);
    }
    const std::regex pattern("(^|[\\n{;])[ \\t]*" + escapeRegexWord(key) + R"([ \t]+([^;\n]+);)");
    std::smatch match;
    if (!std::regex_search(scope, match, pattern) || match.size() < 3) return fallback;
    std::string value = match[2].str();
    const auto first = value.find_first_not_of(" \t\r");
    const auto last = value.find_last_not_of(" \t\r");
    if (first == std::string::npos) return fallback;
    return value.substr(first, last - first + 1);
}

std::string dictionaryTemplate(const std::string& object)
{
    if (object == "fvSchemes") {
        return foamHeader("system", object)
            + "ddtSchemes { default steadyState; }\n"
              "d2dt2Schemes { default Euler; }\n"
              "gradSchemes { default Gauss linear; }\n"
              "divSchemes { default none; div(phi,U) bounded Gauss upwind; }\n"
              "laplacianSchemes { default Gauss linear corrected; }\n"
              "interpolationSchemes { default linear; }\n"
              "snGradSchemes { default corrected; }\n"
              "wallDist { method meshWave; }\n";
    }
    if (object == "fvSolution") {
        return foamHeader("system", object)
            + "solvers\n{\n"
              "    p { solver GAMG; smoother GaussSeidel; tolerance 1e-8; relTol 0.05; maxIter 1000; }\n"
              "    U { solver smoothSolver; smoother symGaussSeidel; tolerance 1e-8; relTol 0.1; maxIter 1000; }\n"
              "}\n"
              "SIMPLE { nNonOrthogonalCorrectors 0; }\n"
              "relaxationFactors { fields { p 0.3; } equations { U 0.7; } }\n";
    }
    return foamHeader("system", object);
}

void ensureSolverDictionary(std::string& solution, const std::string& field,
                            const std::string& initialBody)
{
    ensureNestedDictionary(solution, "solvers", field, initialBody);
}

void updateSolverDictionary(std::string& solution, const std::string& field,
                            const std::string& solver, const std::string& smoother,
                            double tolerance, double relTol, unsigned maxIter)
{
    const std::string initial = "        solver " + solver + ";\n"
        + "        smoother " + smoother + ";\n"
        + "        tolerance " + number(tolerance) + ";\n"
        + "        relTol " + number(relTol) + ";\n"
        + "        maxIter " + std::to_string(maxIter) + ";";
    ensureSolverDictionary(solution, field, initial);
    setNestedScalarEntry(solution, "solvers", field, "solver", solver, initial);
    setNestedScalarEntry(solution, "solvers", field, "smoother", smoother, initial);
    setNestedScalarEntry(solution, "solvers", field, "tolerance", number(tolerance), initial);
    setNestedScalarEntry(solution, "solvers", field, "relTol", number(relTol), initial);
    setNestedScalarEntry(solution, "solvers", field, "maxIter", std::to_string(maxIter), initial);
}

void updateSolverFinalAlias(std::string& solution, const std::string& field)
{
    const std::string finalName = field + "Final";
    ensureSolverDictionary(solution, finalName,
        "        $" + field + ";\n        relTol 0;");
    const auto finalBlock = findDictionaryBlock(solution, finalName);
    if (finalBlock.open == std::string::npos) return;
    std::string body = blockContents(solution, finalBlock);
    const std::regex aliasPattern(R"((^|\n)[ \t]*\$[A-Za-z][A-Za-z0-9_]*[ \t]*;)");
    if (!std::regex_search(body, aliasPattern)) body += "\n        $" + field + ";\n";
    solution.replace(finalBlock.open + 1, finalBlock.close - finalBlock.open - 1, body);
    setNestedScalarEntry(solution, "solvers", finalName, "relTol", "0", "        $" + field + ";");
}

void applyProjectSetupToDictionaries(const cfdworkbench::core::ProjectSimulationSetup& setup,
                                    std::map<std::filesystem::path, std::string>& files)
{
    auto control = files.count("system/controlDict") ? files.at("system/controlDict")
        : foamHeader("system", "controlDict");
    auto schemes = files.count("system/fvSchemes") ? files.at("system/fvSchemes")
        : dictionaryTemplate("fvSchemes");
    auto solution = files.count("system/fvSolution") ? files.at("system/fvSolution")
        : dictionaryTemplate("fvSolution");

    setTopLevelScalarEntry(control, "startFrom", setup.start_from);
    setTopLevelScalarEntry(control, "startTime", number(setup.start_time));
    setTopLevelScalarEntry(control, "stopAt", setup.stop_at);
    setTopLevelScalarEntry(control, "endTime", number(setup.end_time));
    setTopLevelScalarEntry(control, "deltaT", number(setup.delta_t));
    setTopLevelScalarEntry(control, "writeControl", setup.write_control);
    setTopLevelScalarEntry(control, "writeInterval", number(setup.write_interval_value));
    setTopLevelScalarEntry(control, "purgeWrite", std::to_string(setup.purge_write));
    setTopLevelScalarEntry(control, "writeFormat", setup.write_format);
    setTopLevelScalarEntry(control, "writePrecision", std::to_string(setup.write_precision));
    setTopLevelScalarEntry(control, "writeCompression", setup.write_compression ? "on" : "off");
    setTopLevelScalarEntry(control, "timeFormat", setup.time_format);
    setTopLevelScalarEntry(control, "timePrecision", std::to_string(setup.time_precision));
    setTopLevelScalarEntry(control, "runTimeModifiable", setup.run_time_modifiable ? "true" : "false");
    setTopLevelScalarEntry(control, "adjustTimeStep", setup.adjust_time_step ? "yes" : "no");
    setTopLevelScalarEntry(control, "maxCo", number(setup.max_co));

    ensureTopLevelDictionary(schemes, "ddtSchemes", "    default steadyState;");
    ensureTopLevelDictionary(schemes, "d2dt2Schemes", "    default Euler;");
    ensureTopLevelDictionary(schemes, "gradSchemes", "    default Gauss linear;");
    ensureTopLevelDictionary(schemes, "divSchemes", "    default none;");
    ensureTopLevelDictionary(schemes, "laplacianSchemes", "    default Gauss linear corrected;");
    ensureTopLevelDictionary(schemes, "interpolationSchemes", "    default linear;");
    ensureTopLevelDictionary(schemes, "snGradSchemes", "    default corrected;");
    ensureTopLevelDictionary(schemes, "wallDist", "    method meshWave;");
    setScalarEntry(schemes, "ddtSchemes", "default", setup.ddt_scheme);
    setScalarEntry(schemes, "d2dt2Schemes", "default", setup.d2dt2_scheme);
    if (!setup.gradient_scheme.empty()) setScalarEntry(schemes, "gradSchemes", "default", setup.gradient_scheme);
    if (!setup.convection_scheme.empty()) {
        ensureDivScheme(schemes, "div(phi,U)");
        setScalarEntry(schemes, "divSchemes", "div(phi,U)", setup.convection_scheme);
    }
    if (!setup.turbulence_convection_scheme.empty()) {
        const std::string stripped = stripComments(schemes);
        for (const auto* key : {"div(phi,k)", "div(phi,epsilon)", "div(phi,omega)", "div(phi,nuTilda)"}) {
            if (stripped.find(key) != std::string::npos) setScalarEntry(schemes, "divSchemes", key, setup.turbulence_convection_scheme);
        }
    }
    if (!setup.laplacian_scheme.empty()) setScalarEntry(schemes, "laplacianSchemes", "default", setup.laplacian_scheme);
    if (!setup.interpolation_scheme.empty()) setScalarEntry(schemes, "interpolationSchemes", "default", setup.interpolation_scheme);
    if (!setup.surface_normal_gradient_scheme.empty()) setScalarEntry(schemes, "snGradSchemes", "default", setup.surface_normal_gradient_scheme);
    if (!setup.wall_distance_method.empty()) setScalarEntry(schemes, "wallDist", "method", setup.wall_distance_method);

    ensureTopLevelDictionary(solution, "solvers", "    p { solver GAMG; smoother GaussSeidel; tolerance 1e-8; relTol 0.05; maxIter 1000; }\n"
        "    U { solver smoothSolver; smoother symGaussSeidel; tolerance 1e-8; relTol 0.1; maxIter 1000; }");
    updateSolverDictionary(solution, "p", setup.p_solver, setup.p_smoother,
                           setup.p_tolerance, setup.p_rel_tol, setup.p_max_iter);
    updateSolverDictionary(solution, "U", setup.u_solver, setup.u_smoother,
                           setup.u_tolerance, setup.u_rel_tol, setup.u_max_iter);
    updateSolverFinalAlias(solution, "p");
    updateSolverFinalAlias(solution, "U");
    setNestedScalarEntry(solution, "solvers", "pFinal", "tolerance", number(setup.p_final_tolerance),
                         "        $p;\n        relTol 0;");
    setNestedScalarEntry(solution, "solvers", "pFinal", "relTol", number(setup.p_final_rel_tol),
                         "        $p;\n        relTol 0;");
    setNestedScalarEntry(solution, "solvers", "UFinal", "tolerance", number(setup.u_final_tolerance),
                         "        $U;\n        relTol 0;");
    setNestedScalarEntry(solution, "solvers", "UFinal", "relTol", number(setup.u_final_rel_tol),
                         "        $U;\n        relTol 0;");
    const std::string cleanSolution = stripComments(solution);
    if (cleanSolution.find("p_rgh") != std::string::npos) {
        updateSolverDictionary(solution, "p_rgh", setup.p_solver, setup.p_smoother,
                               setup.p_tolerance, setup.p_rel_tol, setup.p_max_iter);
        updateSolverFinalAlias(solution, "p_rgh");
    }

    const std::string algorithm = setup.pressure_velocity_coupling;
    ensureTopLevelDictionary(solution, algorithm, "    nCorrectors " + std::to_string(setup.n_correctors) + ";\n"
        "    nOuterCorrectors " + std::to_string(setup.n_outer_correctors) + ";\n"
        "    nNonOrthogonalCorrectors " + std::to_string(setup.n_non_orthogonal_correctors) + ";");
    if (algorithm == "SIMPLE") {
        setScalarEntry(solution, algorithm, "nNonOrthogonalCorrectors", std::to_string(setup.n_non_orthogonal_correctors));
    } else {
        setScalarEntry(solution, algorithm, "nCorrectors", std::to_string(setup.n_correctors));
        setScalarEntry(solution, algorithm, "nNonOrthogonalCorrectors", std::to_string(setup.n_non_orthogonal_correctors));
        if (algorithm == "PIMPLE")
            setScalarEntry(solution, algorithm, "nOuterCorrectors", std::to_string(setup.n_outer_correctors));
    }
    ensureNestedDictionary(solution, algorithm, "residualControl", "        p " + number(setup.p_residual_control) + ";\n        U " + number(setup.u_residual_control) + ";");
    setNestedScalarEntry(solution, algorithm, "residualControl", "p", number(setup.p_residual_control));
    setNestedScalarEntry(solution, algorithm, "residualControl", "U", number(setup.u_residual_control));
    ensureTopLevelDictionary(solution, "relaxationFactors", "    fields { p " + number(setup.p_relaxation) + "; }\n"
        "    equations { U " + number(setup.u_relaxation) + "; }");
    ensureNestedDictionary(solution, "relaxationFactors", "fields", "        p " + number(setup.p_relaxation) + ";");
    ensureNestedDictionary(solution, "relaxationFactors", "equations", "        U " + number(setup.u_relaxation) + ";");
    setNestedScalarEntry(solution, "relaxationFactors", "fields", "p", number(setup.p_relaxation));
    setNestedScalarEntry(solution, "relaxationFactors", "equations", "U", number(setup.u_relaxation));
    if (cleanSolution.find("p_rgh") != std::string::npos)
        setNestedScalarEntry(solution, "relaxationFactors", "fields", "p_rgh", number(setup.p_relaxation),
                             "        p " + number(setup.p_relaxation) + ";");

    files["system/controlDict"] = std::move(control);
    files["system/fvSchemes"] = std::move(schemes);
    files["system/fvSolution"] = std::move(solution);
}

bool parseDoubleValue(const std::string& source, double& value)
{
    try {
        std::size_t consumed = 0;
        const double parsed = std::stod(source, &consumed);
        if (consumed != source.size() || !std::isfinite(parsed)) return false;
        value = parsed;
        return true;
    } catch (...) { return false; }
}

bool parseUnsignedValue(const std::string& source, unsigned& value)
{
    try {
        std::size_t consumed = 0;
        const unsigned long parsed = std::stoul(source, &consumed);
        if (consumed != source.size() || parsed > 100000000UL) return false;
        value = static_cast<unsigned>(parsed);
        return true;
    } catch (...) { return false; }
}

} // namespace

ProjectSimulationSetupWriteResult OpenFoamProjectSettingsService::apply(
    const std::filesystem::path& caseDirectory,
    const cfdworkbench::core::ProjectSimulationSetup& setup,
    bool writeControlDict,
    bool writeFvSchemes,
    bool writeFvSolution,
    bool writeDecomposeParDict) const
{
    const auto validation = cfdworkbench::core::validateProjectSimulationSetup(setup);
    if (!validation.empty()) {
        std::ostringstream message;
        message << "Project OpenFOAM settings are invalid:";
        for (const auto& issue : validation) message << "\n - " << issue;
        throw PhysicsConfigurationError(message.str());
    }
    std::error_code error;
    const auto target = std::filesystem::absolute(caseDirectory, error).lexically_normal();
    if (error || target.empty() || target == target.root_path() || !std::filesystem::is_directory(target))
        throw PhysicsConfigurationError("An existing active OpenFOAM case directory is required.");
    if (std::filesystem::is_symlink(target))
        throw PhysicsConfigurationError("Refusing to modify an OpenFOAM case reached through a symbolic link.");
    try {
        // Project-level time/scheme settings use the same scaffold as the
        // Physics editor. Missing defaults are created once; existing native
        // dictionaries are left untouched until the requested settings merge.
        (void)OpenFoamCaseScaffoldGenerator::ensureStandardCaseWorkspace(target);
    } catch (const std::exception& error) {
        throw PhysicsConfigurationError(std::string("Cannot initialize the active OpenFOAM case workspace: ") + error.what());
    }
    const auto systemDirectory = target / "system";
    if (std::filesystem::is_symlink(systemDirectory))
        throw PhysicsConfigurationError("Refusing to modify the case through a symbolic-link system directory.");
    std::filesystem::create_directories(systemDirectory, error);
    if (error) throw PhysicsConfigurationError("Cannot create case system directory: " + error.message());

    std::map<std::filesystem::path, std::string> files;
    for (const auto& relative : {std::filesystem::path("system/controlDict"),
                                 std::filesystem::path("system/fvSchemes"),
                                 std::filesystem::path("system/fvSolution")}) {
        const auto file = target / relative;
        if (std::filesystem::is_symlink(file))
            throw PhysicsConfigurationError("Refusing to replace a symbolic-link OpenFOAM dictionary: " + file.string());
        if (std::filesystem::exists(file) && !std::filesystem::is_regular_file(file))
            throw PhysicsConfigurationError("OpenFOAM dictionary path is not a regular file: " + file.string());
        if (std::filesystem::is_regular_file(file)) files[relative] = readText(file);
    }
    applyProjectSetupToDictionaries(setup, files);
    if (!writeControlDict) files.erase("system/controlDict");
    if (!writeFvSchemes) files.erase("system/fvSchemes");
    if (!writeFvSolution) files.erase("system/fvSolution");
    if (setup.parallel_processing_enabled && writeDecomposeParDict) {
        std::string decomposition = setup.decompose_par_dictionary;
        if (decomposition.find("FoamFile") == std::string::npos)
            decomposition = foamHeader("system", "decomposeParDict") + decomposition;
        files["system/decomposeParDict"] = std::move(decomposition);
    }

    const auto stamp = uniqueStamp();
    const auto backupDirectory = target / ".cfdworkbench-backups" / ("project-settings-" + std::to_string(stamp));
    std::filesystem::create_directories(backupDirectory, error);
    if (error) throw PhysicsConfigurationError("Cannot create project settings backup directory: " + error.message());

    std::set<std::filesystem::path> existed;
    for (const auto& item : files) {
        const auto destination = target / item.first;
        if (std::filesystem::is_symlink(destination))
            throw PhysicsConfigurationError("Refusing to replace symbolic-link OpenFOAM dictionary: " + destination.string());
        if (std::filesystem::exists(destination)) {
            if (!std::filesystem::is_regular_file(destination))
                throw PhysicsConfigurationError("Configured OpenFOAM dictionary is not a regular file: " + destination.string());
            const auto backup = backupDirectory / item.first;
            std::filesystem::create_directories(backup.parent_path(), error);
            if (error) throw PhysicsConfigurationError("Cannot create settings backup subdirectory: " + error.message());
            std::filesystem::copy_file(destination, backup, std::filesystem::copy_options::overwrite_existing, error);
            if (error) throw PhysicsConfigurationError("Cannot back up OpenFOAM dictionary: " + destination.string());
            existed.insert(item.first);
        }
    }

    std::vector<std::filesystem::path> written;
    try {
        for (const auto& item : files) {
            const auto destination = target / item.first;
            std::filesystem::create_directories(destination.parent_path(), error);
            if (error) throw PhysicsConfigurationError("Cannot create dictionary directory: " + error.message());
            writeAtomically(destination, item.second, stamp);
            written.push_back(item.first);
        }
    } catch (...) {
        for (const auto& relative : written) {
            const auto destination = target / relative;
            std::error_code rollbackError;
            if (existed.count(relative) != 0) {
                std::filesystem::copy_file(backupDirectory / relative, destination,
                    std::filesystem::copy_options::overwrite_existing, rollbackError);
            } else {
                std::filesystem::remove(destination, rollbackError);
            }
        }
        throw;
    }

    ProjectSimulationSetupWriteResult result;
    result.caseDirectory = target;
    result.backupDirectory = backupDirectory;
    for (const auto& item : files) result.filesWritten.push_back(target / item.first);
    return result;
}

cfdworkbench::core::ProjectSimulationSetup OpenFoamProjectSettingsService::readFromCase(
    const std::filesystem::path& caseDirectory,
    cfdworkbench::core::ProjectSimulationSetup fallback)
{
    const auto controlPath = caseDirectory / "system/controlDict";
    const auto schemesPath = caseDirectory / "system/fvSchemes";
    const auto solutionPath = caseDirectory / "system/fvSolution";
    auto control = std::filesystem::is_regular_file(controlPath) ? stripComments(readText(controlPath)) : std::string{};
    auto schemes = std::filesystem::is_regular_file(schemesPath) ? stripComments(readText(schemesPath)) : std::string{};
    auto solution = std::filesystem::is_regular_file(solutionPath) ? stripComments(readText(solutionPath)) : std::string{};

    auto readWord = [](const std::string& source, const std::string& block, const std::string& key,
                       std::string& destination) {
        destination = scalarEntryValue(source, block, key, destination);
    };
    auto nestedScope = [](const std::string& source, const std::string& parent,
                          const std::string& child) -> std::string {
        const auto parentBlock = findDictionaryBlock(source, parent);
        if (parentBlock.open == std::string::npos) return {};
        const std::string parentBody = blockContents(source, parentBlock);
        const auto childBlock = findDictionaryBlock(parentBody, child);
        if (childBlock.open == std::string::npos) return {};
        return blockContents(parentBody, childBlock);
    };
    auto readNestedWord = [&](const std::string& parent, const std::string& child,
                              const std::string& key, std::string& destination) {
        const std::string scope = nestedScope(solution, parent, child);
        if (!scope.empty()) destination = scalarEntryValue(scope, {}, key, destination);
    };

    readWord(control, {}, "startFrom", fallback.start_from);
    readWord(control, {}, "stopAt", fallback.stop_at);
    readWord(control, {}, "writeControl", fallback.write_control);
    readWord(control, {}, "writeFormat", fallback.write_format);
    readWord(control, {}, "timeFormat", fallback.time_format);
    readWord(schemes, "ddtSchemes", "default", fallback.ddt_scheme);
    fallback.time_mode = (fallback.ddt_scheme == "steadyState" || fallback.ddt_scheme == "localEuler")
        ? "steady" : "transient";
    readWord(schemes, "d2dt2Schemes", "default", fallback.d2dt2_scheme);
    readWord(schemes, "gradSchemes", "default", fallback.gradient_scheme);
    readWord(schemes, "divSchemes", "div(phi,U)", fallback.convection_scheme);
    readWord(schemes, "divSchemes", "div(phi,k)", fallback.turbulence_convection_scheme);
    readWord(schemes, "laplacianSchemes", "default", fallback.laplacian_scheme);
    readWord(schemes, "interpolationSchemes", "default", fallback.interpolation_scheme);
    readWord(schemes, "snGradSchemes", "default", fallback.surface_normal_gradient_scheme);
    readWord(schemes, "wallDist", "method", fallback.wall_distance_method);

    auto readDouble = [](const std::string& source, const std::string& block, const std::string& key, double& target) {
        double value = target;
        if (parseDoubleValue(scalarEntryValue(source, block, key, number(target)), value)) target = value;
    };
    auto readUnsigned = [](const std::string& source, const std::string& block, const std::string& key, unsigned& target) {
        unsigned value = target;
        if (parseUnsignedValue(scalarEntryValue(source, block, key, std::to_string(target)), value)) target = value;
    };
    auto readNestedDouble = [&](const std::string& parent, const std::string& child,
                                const std::string& key, double& target) {
        const std::string scope = nestedScope(solution, parent, child);
        if (scope.empty()) return;
        readDouble(scope, {}, key, target);
    };
    auto readNestedUnsigned = [&](const std::string& parent, const std::string& child,
                                  const std::string& key, unsigned& target) {
        const std::string scope = nestedScope(solution, parent, child);
        if (scope.empty()) return;
        readUnsigned(scope, {}, key, target);
    };
    readDouble(control, {}, "startTime", fallback.start_time);
    readDouble(control, {}, "endTime", fallback.end_time);
    readDouble(control, {}, "deltaT", fallback.delta_t);
    readDouble(control, {}, "writeInterval", fallback.write_interval_value);
    readUnsigned(control, {}, "purgeWrite", fallback.purge_write);
    readUnsigned(control, {}, "writePrecision", fallback.write_precision);
    readUnsigned(control, {}, "timePrecision", fallback.time_precision);
    readDouble(control, {}, "maxCo", fallback.max_co);
    const auto isEnabled = [](const std::string& value) {
        return value == "on" || value == "yes" || value == "true" || value == "1";
    };
    fallback.write_compression = isEnabled(scalarEntryValue(control, {}, "writeCompression", fallback.write_compression ? "on" : "off"));
    fallback.run_time_modifiable = isEnabled(scalarEntryValue(control, {}, "runTimeModifiable", fallback.run_time_modifiable ? "true" : "false"));
    fallback.adjust_time_step = isEnabled(scalarEntryValue(control, {}, "adjustTimeStep", fallback.adjust_time_step ? "yes" : "no"));

    const std::string algorithm = findDictionaryBlock(solution, "PIMPLE").open != std::string::npos ? "PIMPLE"
        : findDictionaryBlock(solution, "PISO").open != std::string::npos ? "PISO" : "SIMPLE";
    fallback.pressure_velocity_coupling = algorithm;
    readUnsigned(solution, algorithm, "nCorrectors", fallback.n_correctors);
    readUnsigned(solution, algorithm, "nOuterCorrectors", fallback.n_outer_correctors);
    readUnsigned(solution, algorithm, "nNonOrthogonalCorrectors", fallback.n_non_orthogonal_correctors);
    readNestedWord("solvers", "p", "solver", fallback.p_solver);
    readNestedWord("solvers", "p", "smoother", fallback.p_smoother);
    readNestedWord("solvers", "U", "solver", fallback.u_solver);
    readNestedWord("solvers", "U", "smoother", fallback.u_smoother);
    readNestedDouble("solvers", "p", "tolerance", fallback.p_tolerance);
    readNestedDouble("solvers", "p", "relTol", fallback.p_rel_tol);
    readNestedUnsigned("solvers", "p", "maxIter", fallback.p_max_iter);
    readNestedDouble("solvers", "U", "tolerance", fallback.u_tolerance);
    readNestedDouble("solvers", "U", "relTol", fallback.u_rel_tol);
    readNestedUnsigned("solvers", "U", "maxIter", fallback.u_max_iter);
    readNestedDouble("solvers", "pFinal", "tolerance", fallback.p_final_tolerance);
    readNestedDouble("solvers", "pFinal", "relTol", fallback.p_final_rel_tol);
    readNestedDouble("solvers", "UFinal", "tolerance", fallback.u_final_tolerance);
    readNestedDouble("solvers", "UFinal", "relTol", fallback.u_final_rel_tol);
    readNestedDouble(algorithm, "residualControl", "p", fallback.p_residual_control);
    readNestedDouble(algorithm, "residualControl", "U", fallback.u_residual_control);
    readNestedDouble("relaxationFactors", "fields", "p", fallback.p_relaxation);
    readNestedDouble("relaxationFactors", "equations", "U", fallback.u_relaxation);
    fallback.write_interval = static_cast<unsigned>(std::max(1.0, std::min(100000000.0, fallback.write_interval_value)));
    return fallback;
}

} // namespace cfdworkbench::openfoam
