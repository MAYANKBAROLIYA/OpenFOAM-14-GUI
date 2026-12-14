#include "backends/openfoam/lid_driven_cavity_case_generator.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <locale>
#include <sstream>
#include <system_error>
#include <utility>

namespace cfdworkbench::openfoam {
namespace {

constexpr const char* markerName = ".cfdworkbench-generated";

bool finitePositive(double value)
{
    return std::isfinite(value) && value > 0.0;
}

std::string number(double value)
{
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(12) << std::defaultfloat << value;
    return stream.str();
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
        << "    version     2.0;\n"
        << "    format      ascii;\n"
        << "    class       " << fieldClass << ";\n"
        << "    location    \"" << location << "\";\n"
        << "    object      " << object << ";\n"
        << "}\n"
        << "// ************************************************************************* //\n\n";
    return out.str();
}

std::string renderBlockMesh(const LidDrivenCavityConfiguration& c)
{
    std::ostringstream out;
    out << foamHeader("system", "blockMeshDict")
        << "convertToMeters 1;\n\n"
        << "vertices\n(\n"
        << "    (0 0 0)\n"
        << "    (" << number(c.length) << " 0 0)\n"
        << "    (" << number(c.length) << " " << number(c.height) << " 0)\n"
        << "    (0 " << number(c.height) << " 0)\n"
        << "    (0 0 " << number(c.thickness) << ")\n"
        << "    (" << number(c.length) << " 0 " << number(c.thickness) << ")\n"
        << "    (" << number(c.length) << " " << number(c.height) << " " << number(c.thickness) << ")\n"
        << "    (0 " << number(c.height) << " " << number(c.thickness) << ")\n"
        << ");\n\n"
        << "blocks\n(\n"
        << "    hex (0 1 2 3 4 5 6 7) (" << c.cellsX << " " << c.cellsY
        << " 1) simpleGrading (1 1 1)\n"
        << ");\n\n"
        << "edges ();\n\n"
        << "boundary\n(\n"
        << "    bottomWall\n    {\n        type wall;\n        faces ((0 1 5 4));\n    }\n"
        << "    rightWall\n    {\n        type wall;\n        faces ((1 2 6 5));\n    }\n"
        << "    topWall\n    {\n        type wall;\n        faces ((3 7 6 2));\n    }\n"
        << "    leftWall\n    {\n        type wall;\n        faces ((0 4 7 3));\n    }\n"
        << "    frontAndBack\n    {\n        type empty;\n        faces ((0 3 2 1) (4 5 6 7));\n    }\n"
        << ");\n\nmergePatchPairs ();\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderVelocity(const LidDrivenCavityConfiguration& c)
{
    std::ostringstream out;
    out << foamHeader("0", "U", "volVectorField")
        << "dimensions      [0 1 -1 0 0 0 0];\n"
        << "internalField   uniform (0 0 0);\n\n"
        << "boundaryField\n{\n"
        << "    bottomWall\n    {\n        type            noSlip;\n    }\n\n"
        << "    rightWall\n    {\n        type            noSlip;\n    }\n\n"
        << "    topWall\n    {\n        type            fixedValue;\n"
        << "        value           uniform (" << number(c.lidVelocity) << " 0 0);\n"
        << "    }\n\n"
        << "    leftWall\n    {\n        type            noSlip;\n    }\n\n"
        << "    frontAndBack\n    {\n        type            empty;\n    }\n"
        << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderPressure()
{
    std::ostringstream out;
    out << foamHeader("0", "p", "volScalarField")
        << "dimensions      [0 2 -2 0 0 0 0];\n"
        << "internalField   uniform 0;\n\n"
        << "boundaryField\n{\n"
        << "    bottomWall\n    {\n        type            zeroGradient;\n    }\n\n"
        << "    rightWall\n    {\n        type            zeroGradient;\n    }\n\n"
        << "    topWall\n    {\n        type            zeroGradient;\n    }\n\n"
        << "    leftWall\n    {\n        type            zeroGradient;\n    }\n\n"
        << "    frontAndBack\n    {\n        type            empty;\n    }\n"
        << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderPhysicalProperties(const LidDrivenCavityConfiguration& c)
{
    std::ostringstream out;
    out << foamHeader("constant", "physicalProperties")
        << "viscosityModel  constant;\n"
        << "nu              " << number(c.kinematicViscosity) << ";\n"
        << "rho             1;\n\n"
        << "// Kinematic viscosity nu = " << number(c.kinematicViscosity) << " m2/s; rho=1 kg/m3 keeps mu/rho=nu.\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderMomentumTransport()
{
    return foamHeader("constant", "momentumTransport")
        + "simulationType  laminar;\n\n"
        + "// ************************************************************************* //\n";
}

std::string renderControlDict(const LidDrivenCavityConfiguration& c)
{
    std::ostringstream out;
    out << foamHeader("system", "controlDict")
        << "solver          incompressibleFluid;\n\n"
        << "startFrom       startTime;\n"
        << "startTime       0;\n"
        << "stopAt          endTime;\n"
        << "endTime         " << (c.transient ? number(c.endTime) : std::to_string(c.maximumIterations)) << ";\n"
        << "deltaT          " << (c.transient ? number(c.deltaT) : "1") << ";\n\n"
        << "writeControl    timeStep;\n"
        << "writeInterval   " << c.writeInterval << ";\n"
        << "purgeWrite      0;\n"
        << "writeFormat     ascii;\n"
        << "writePrecision  10;\n"
        << "writeCompression off;\n"
        << "timeFormat      general;\n"
        << "timePrecision   8;\n"
        << "runTimeModifiable true;\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderFvSchemes(const LidDrivenCavityConfiguration& c)
{
    std::ostringstream out;
    const std::string ddt = c.transient ? c.ddtScheme : "steadyState";
    out << foamHeader("system", "fvSchemes")
        << "ddtSchemes\n{\n    default         " << ddt << ";\n}\n\n"
        << "d2dt2Schemes\n{\n    default         Euler;\n}\n\n"
        << "gradSchemes\n{\n    default         Gauss linear;\n    grad(U)         cellLimited Gauss linear 1;\n}\n\n"
        << "divSchemes\n{\n    default         none;\n"
        << "    div(phi,U)      bounded Gauss linearUpwindV grad(U);\n"
        << "    div((nuEff*dev2(T(grad(U))))) Gauss linear;\n}\n\n"
        << "laplacianSchemes\n{\n    default         Gauss linear corrected;\n}\n\n"
        << "interpolationSchemes\n{\n    default         linear;\n}\n\n"
        << "snGradSchemes\n{\n    default         corrected;\n}\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderFvSolution(const LidDrivenCavityConfiguration& c)
{
    std::ostringstream out;
    out << foamHeader("system", "fvSolution")
        << "solvers\n{\n"
        << "    p\n    {\n        solver          GAMG;\n        smoother        DICGaussSeidel;\n"
        << "        tolerance       1e-10;\n        relTol          0.01;\n    }\n\n"
        << "    U\n    {\n        solver          smoothSolver;\n        smoother        symGaussSeidel;\n"
        << "        tolerance       1e-10;\n        relTol          0.05;\n    }\n"
        << "}\n\n";
    if (c.transient) {
        out << "PIMPLE\n{\n"
            << "    momentumPredictor yes;\n"
            << "    nOuterCorrectors 1;\n"
            << "    nCorrectors " << c.nCorrectors << ";\n"
            << "    nNonOrthogonalCorrectors 0;\n"
            << "    pRefCell       0;\n"
            << "    pRefValue      0;\n"
            << "}\n\n"
            << "relaxationFactors\n{\n    equations\n    {\n        \".*\" 1;\n    }\n}\n\n";
    } else {
        out << "SIMPLE\n{\n"
            << "    nNonOrthogonalCorrectors 0;\n"
            << "    pRefCell       0;\n"
            << "    pRefValue      0;\n"
            << "    residualControl\n    {\n"
            << "        p               1e-7;\n"
            << "        U               1e-7;\n"
            << "    }\n}\n\n"
            << "relaxationFactors\n{\n"
            << "    fields\n    {\n        p 0.3;\n    }\n"
            << "    equations\n    {\n        U 0.7;\n    }\n}\n\n";
    }
    out << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderSamplingDictionary(const LidDrivenCavityConfiguration& c)
{
    std::ostringstream out;
    out << foamHeader("system", "cfdworkbenchPostProcessingDict")
        << "    cfdwLineSamples\n    {\n"
        << "        type sets;\n        libs (\"libsampling.so\");\n"
        << "        writeControl writeTime;\n        setFormat raw;\n"
        << "        interpolationScheme cellPoint;\n        fields (U p);\n"
        << "        sets\n        {\n"
        << "            uCentreline\n            {\n"
        << "                type uniform;\n                axis y;\n"
        << "                start (" << number(c.length * 0.5) << " 0 " << number(c.thickness * 0.5) << ");\n"
        << "                end (" << number(c.length * 0.5) << " " << number(c.height) << " " << number(c.thickness * 0.5) << ");\n"
        << "                nPoints " << (c.cellsY + 1) << ";\n"
        << "            }\n\n"
        << "            vCentreline\n            {\n"
        << "                type uniform;\n                axis x;\n"
        << "                start (0 " << number(c.height * 0.5) << " " << number(c.thickness * 0.5) << ");\n"
        << "                end (" << number(c.length) << " " << number(c.height * 0.5) << " " << number(c.thickness * 0.5) << ");\n"
        << "                nPoints " << (c.cellsX + 1) << ";\n"
        << "            }\n"
        << "        }\n"
        << "    }\n\n// ************************************************************************* //\n";
    return out.str();
}

std::vector<std::pair<std::filesystem::path, std::string>> renderFiles(
    const LidDrivenCavityConfiguration& c)
{
    return {
        {"system/blockMeshDict", renderBlockMesh(c)},
        {"system/controlDict", renderControlDict(c)},
        {"system/fvSchemes", renderFvSchemes(c)},
        {"system/fvSolution", renderFvSolution(c)},
        {"system/cfdworkbenchPostProcessingDict", renderSamplingDictionary(c)},
        {"constant/physicalProperties", renderPhysicalProperties(c)},
        {"constant/momentumTransport", renderMomentumTransport()},
        {"0/U", renderVelocity(c)},
        {"0/p", renderPressure()},
    };
}

void writeAtomically(const std::filesystem::path& destination, const std::string& contents)
{
    if (std::filesystem::is_symlink(destination))
        throw LidDrivenCavityCaseGenerationError("Refusing to replace a symbolic link: " + destination.string());
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto temporary = destination.string() + ".tmp." + std::to_string(stamp);
    const auto backup = destination.string() + ".bak." + std::to_string(stamp);
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        if (!stream) throw LidDrivenCavityCaseGenerationError("Cannot create generated file: " + temporary);
        stream.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        stream.flush();
        if (!stream) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw LidDrivenCavityCaseGenerationError("Failed while writing generated file: " + temporary);
        }
    }
    const bool hadDestination = std::filesystem::exists(destination);
    std::error_code error;
    if (hadDestination) {
        if (!std::filesystem::is_regular_file(destination)) {
            std::filesystem::remove(temporary, error);
            throw LidDrivenCavityCaseGenerationError("Generated target is not a regular file: " + destination.string());
        }
        std::filesystem::rename(destination, backup, error);
        if (error) {
            std::filesystem::remove(temporary);
            throw LidDrivenCavityCaseGenerationError("Cannot stage existing generated file: " + destination.string());
        }
    }
    std::filesystem::rename(temporary, destination, error);
    if (error) {
        if (hadDestination) {
            std::error_code restoreError;
            std::filesystem::rename(backup, destination, restoreError);
            if (restoreError)
                throw LidDrivenCavityCaseGenerationError("Failed to install generated file and restore backup: " + destination.string());
        }
        std::filesystem::remove(temporary, error);
        throw LidDrivenCavityCaseGenerationError("Cannot commit generated file: " + destination.string());
    }
    if (hadDestination) std::filesystem::remove(backup, error);
}

std::string readText(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return {};
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

bool isSafeCaseName(const std::string& name)
{
    if (name.empty() || name.size() > 64) return false;
    return std::all_of(name.begin(), name.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
            || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}

bool hasBalancedDelimiters(const std::string& content)
{
    std::vector<char> stack;
    bool inSingle = false, inDouble = false, lineComment = false, blockComment = false;
    for (std::size_t i = 0; i < content.size(); ++i) {
        const char ch = content[i];
        const char next = i + 1 < content.size() ? content[i + 1] : '\0';
        if (lineComment) { if (ch == '\n') lineComment = false; continue; }
        if (blockComment) { if (ch == '*' && next == '/') { blockComment = false; ++i; } continue; }
        if (!inSingle && !inDouble && ch == '/' && next == '/') { lineComment = true; ++i; continue; }
        if (!inSingle && !inDouble && ch == '/' && next == '*') { blockComment = true; ++i; continue; }
        if (ch == '\\' && (inSingle || inDouble)) { ++i; continue; }
        if (ch == '\'' && !inDouble) { inSingle = !inSingle; continue; }
        if (ch == '"' && !inSingle) { inDouble = !inDouble; continue; }
        if (inSingle || inDouble) continue;
        if (ch == '{' || ch == '(' || ch == '[') stack.push_back(ch);
        else if (ch == '}' || ch == ')' || ch == ']') {
            if (stack.empty()) return false;
            const char open = stack.back(); stack.pop_back();
            if ((ch == '}' && open != '{') || (ch == ')' && open != '(') || (ch == ']' && open != '[')) return false;
        }
    }
    return stack.empty() && !inSingle && !inDouble && !blockComment;
}

std::string markerContents(const LidDrivenCavityConfiguration& c, bool complete)
{
    std::ostringstream out;
    out << "generator=CFDWorkbench\n"
        << "generatorVersion=0.8.1\n"
        << "openfoamFamily=Foundation\n"
        << "openfoamVersion=14\n"
        << "caseName=" << c.caseName << "\n"
        << "template=lidDrivenCavity2D\n"
        << "length=" << number(c.length) << "\n"
        << "height=" << number(c.height) << "\n"
        << "cellsX=" << c.cellsX << "\n"
        << "cellsY=" << c.cellsY << "\n"
        << "kinematicViscosity=" << number(c.kinematicViscosity) << "\n"
        << "lidVelocity=" << number(c.lidVelocity) << "\n"
        << "reynoldsNumber=" << number(c.lidVelocity * c.length / c.kinematicViscosity) << "\n"
        << "timeMode=" << (c.transient ? "transient" : "steady") << "\n"
        << "ddtScheme=" << (c.transient ? c.ddtScheme : "steadyState") << "\n"
        << "generationState=" << (complete ? "complete" : "incomplete") << "\n";
    return out.str();
}

} // namespace

std::vector<std::string> LidDrivenCavityCaseGenerator::validateConfiguration(
    const LidDrivenCavityConfiguration& c)
{
    std::vector<std::string> errors;
    if (!isSafeCaseName(c.caseName)) errors.emplace_back("Case name must be 1–64 characters using only letters, digits, '_' or '-'.");
    if (c.targetDirectory.empty()) errors.emplace_back("A target case directory is required.");
    if (!finitePositive(c.length)) errors.emplace_back("Cavity length must be finite and positive.");
    if (!finitePositive(c.height)) errors.emplace_back("Cavity height must be finite and positive.");
    if (!finitePositive(c.thickness)) errors.emplace_back("2D extrusion thickness must be finite and positive.");
    if (c.cellsX < 4 || c.cellsX > 10000) errors.emplace_back("X cell count must be between 4 and 10000.");
    if (c.cellsY < 4 || c.cellsY > 10000) errors.emplace_back("Y cell count must be between 4 and 10000.");
    if (static_cast<std::uint64_t>(c.cellsX) * c.cellsY > 50000000ULL)
        errors.emplace_back("Requested cavity mesh exceeds the 50-million-cell safety limit.");
    if (!finitePositive(c.kinematicViscosity)) errors.emplace_back("Kinematic viscosity nu must be finite and positive.");
    if (!finitePositive(c.lidVelocity)) errors.emplace_back("Lid velocity must be finite and positive.");
    if (c.maximumIterations == 0 || c.maximumIterations > 100000000U)
        errors.emplace_back("Maximum SIMPLE iterations must be between 1 and 100000000.");
    if (c.writeInterval == 0 || (!c.transient && c.writeInterval > c.maximumIterations))
        errors.emplace_back("Write interval must be positive and, for steady SIMPLE, no greater than the iteration limit.");
    if (c.transient) {
        if (!finitePositive(c.endTime)) errors.emplace_back("Transient endTime must be finite and positive.");
        if (!finitePositive(c.deltaT)) errors.emplace_back("Transient deltaT must be finite and positive.");
        if (c.nCorrectors == 0 || c.nCorrectors > 100U) errors.emplace_back("PIMPLE nCorrectors must be between 1 and 100.");
        if (c.ddtScheme != "Euler" && c.ddtScheme != "backward"
            && c.ddtScheme != "CrankNicolson 0.5" && c.ddtScheme != "CrankNicolson 0.9"
            && c.ddtScheme != "CrankNicolson 1")
            errors.emplace_back("Transient cavity ddtScheme must be Euler, backward or CrankNicolson with a supported coefficient.");
    }
    const double reynolds = c.lidVelocity * c.length / c.kinematicViscosity;
    if (!std::isfinite(reynolds) || reynolds > 1.0e8)
        errors.emplace_back("The requested Reynolds number is outside the supported configuration range (0, 1e8].");
    return errors;
}

LidDrivenCavityGenerationResult LidDrivenCavityCaseGenerator::generate(
    const LidDrivenCavityConfiguration& c) const
{
    const auto validation = validateConfiguration(c);
    if (!validation.empty()) {
        std::ostringstream message;
        message << "Lid-driven cavity configuration is invalid:";
        for (const auto& issue : validation) message << "\n - " << issue;
        throw LidDrivenCavityCaseGenerationError(message.str());
    }

    std::error_code error;
    const auto target = std::filesystem::absolute(c.targetDirectory, error).lexically_normal();
    if (error || target.empty() || target == target.root_path())
        throw LidDrivenCavityCaseGenerationError("The target directory is not a safe case directory.");
    std::filesystem::create_directories(target, error);
    if (error) throw LidDrivenCavityCaseGenerationError("Cannot create case directory: " + target.string());
    if (std::filesystem::is_symlink(target))
        throw LidDrivenCavityCaseGenerationError("Refusing to generate a case through a symbolic-link target directory.");

    const auto marker = target / markerName;
    if (std::filesystem::is_symlink(marker))
        throw LidDrivenCavityCaseGenerationError("Refusing to follow a symbolic-link generation marker.");
    if (std::filesystem::exists(marker)) {
        if (!std::filesystem::is_regular_file(marker))
            throw LidDrivenCavityCaseGenerationError("The CFD Workbench generation marker is not a regular file.");
        const std::string markerText = readText(marker);
        if (markerText.find("generator=CFDWorkbench\n") == std::string::npos
            || markerText.find("openfoamFamily=Foundation\n") == std::string::npos
            || markerText.find("openfoamVersion=14\n") == std::string::npos) {
            throw LidDrivenCavityCaseGenerationError("The existing marker is not a recognized CFD Workbench Foundation 14 case.");
        }
        if (markerText.find("template=lidDrivenCavity2D\n") == std::string::npos) {
            throw LidDrivenCavityCaseGenerationError("The selected directory belongs to a different Workbench case template. Choose an empty directory or an existing CFD Workbench lid-driven cavity case.");
        }
    } else {
        for (const auto& entry : std::filesystem::directory_iterator(target)) {
            throw LidDrivenCavityCaseGenerationError("Target directory is not empty and is not a CFD Workbench-generated case: " + entry.path().string());
        }
    }

    writeAtomically(marker, markerContents(c, false));
    for (const auto& relative : {std::filesystem::path("0"), std::filesystem::path("constant"), std::filesystem::path("system")}) {
        const auto directory = target / relative;
        if (std::filesystem::is_symlink(directory))
            throw LidDrivenCavityCaseGenerationError("Refusing to write through symbolic-link directory: " + directory.string());
        std::filesystem::create_directories(directory, error);
        if (error) throw LidDrivenCavityCaseGenerationError("Cannot create case subdirectory: " + directory.string());
    }

    LidDrivenCavityGenerationResult result;
    result.caseDirectory = target;
    result.reynoldsNumber = c.lidVelocity * c.length / c.kinematicViscosity;
    for (const auto& file : renderFiles(c)) {
        const auto destination = target / file.first;
        writeAtomically(destination, file.second);
        result.filesWritten.push_back(destination);
    }
    writeAtomically(marker, markerContents(c, true));
    result.filesWritten.push_back(marker);

    const auto generatedIssues = validateGeneratedCase(target);
    if (!generatedIssues.empty()) {
        std::ostringstream message;
        message << "Generated cavity case failed structural validation:";
        for (const auto& issue : generatedIssues) message << "\n - " << issue;
        throw LidDrivenCavityCaseGenerationError(message.str());
    }
    return result;
}

std::vector<std::string> LidDrivenCavityCaseGenerator::validateGeneratedCase(
    const std::filesystem::path& caseDirectory)
{
    std::vector<std::string> errors;
    const std::vector<std::pair<std::string, std::string>> required = {
        {"system/blockMeshDict", "blockMeshDict"},
        {"system/controlDict", "controlDict"},
        {"system/fvSchemes", "fvSchemes"},
        {"system/fvSolution", "fvSolution"},
        {"system/cfdworkbenchPostProcessingDict", "cfdworkbenchPostProcessingDict"},
        {"constant/physicalProperties", "physicalProperties"},
        {"constant/momentumTransport", "momentumTransport"},
        {"0/U", "U"}, {"0/p", "p"}
    };
    std::vector<std::string> content;
    for (const auto& item : required) {
        const auto path = caseDirectory / item.first;
        if (std::filesystem::is_symlink(path) || !std::filesystem::is_regular_file(path)) {
            errors.emplace_back("Required case file is missing, not regular or a symbolic link: " + item.first);
            content.emplace_back();
            continue;
        }
        const auto text = readText(path);
        if (text.empty()) errors.emplace_back("Required case file is empty: " + item.first);
        if (text.find("object      " + item.second + ";") == std::string::npos)
            errors.emplace_back("Incorrect or missing FoamFile object header in " + item.first);
        if (!hasBalancedDelimiters(text)) errors.emplace_back("Unbalanced dictionary delimiters in " + item.first);
        content.push_back(text);
    }
    const auto marker = caseDirectory / markerName;
    if (!std::filesystem::is_regular_file(marker)
        || readText(marker).find("template=lidDrivenCavity2D\n") == std::string::npos
        || readText(marker).find("generationState=complete\n") == std::string::npos) {
        errors.emplace_back("The complete lid-driven cavity generation marker is missing.");
    }
    if (!content.empty()) {
        const auto& block = content[0];
        for (const char* patch : {"bottomWall", "rightWall", "topWall", "leftWall", "frontAndBack"}) {
            if (block.find(std::string("    ") + patch + "\n") == std::string::npos)
                errors.emplace_back(std::string("blockMeshDict is missing patch ") + patch + ".");
        }
        if (block.find("hex (0 1 2 3 4 5 6 7)") == std::string::npos
            || block.find(" 1) simpleGrading") == std::string::npos
            || block.find("type empty;") == std::string::npos)
            errors.emplace_back("The cavity mesh is not configured as a one-cell 2D extrusion with empty front/back patches.");
        const auto& u = content[7];
        const auto& p = content[8];
        for (const char* patch : {"bottomWall", "rightWall", "topWall", "leftWall", "frontAndBack"}) {
            if (u.find(std::string("    ") + patch + "\n") == std::string::npos)
                errors.emplace_back(std::string("0/U is missing patch ") + patch + ".");
            if (p.find(std::string("    ") + patch + "\n") == std::string::npos)
                errors.emplace_back(std::string("0/p is missing patch ") + patch + ".");
        }
        if (u.find("type            fixedValue;") == std::string::npos
            || u.find("topWall") == std::string::npos
            || u.find("type            noSlip;") == std::string::npos
            || u.find("type            empty;") == std::string::npos)
            errors.emplace_back("Velocity BCs must prescribe the moving lid, stationary no-slip walls and empty front/back.");
        if (p.find("type            zeroGradient;") == std::string::npos
            || p.find("type            empty;") == std::string::npos)
            errors.emplace_back("Pressure BCs must use zeroGradient on walls and empty on front/back.");
        if (content[1].find("solver          incompressibleFluid;") == std::string::npos)
            errors.emplace_back("controlDict must select Foundation 14 incompressibleFluid.");
        const bool transientCase = readText(marker).find("timeMode=transient\n") != std::string::npos;
        if (content[2].find("d2dt2Schemes\n{\n    default         Euler;") == std::string::npos)
            errors.emplace_back("Cavity fvSchemes must contain d2dt2Schemes/default Euler.");
        if (content[2].find("ddtSchemes") == std::string::npos
            || content[2].find("div(phi,U)") == std::string::npos)
            errors.emplace_back("fvSchemes is missing the time-derivative or momentum convection scheme.");
        if (transientCase) {
            if (content[2].find("default         Euler;") == std::string::npos
                && content[2].find("default         backward;") == std::string::npos
                && content[2].find("default         CrankNicolson") == std::string::npos)
                errors.emplace_back("Transient cavity fvSchemes must use Euler, backward or CrankNicolson.");
            if (content[3].find("PIMPLE") == std::string::npos || content[3].find("pRefCell") == std::string::npos)
                errors.emplace_back("Transient cavity fvSolution is missing PIMPLE pressure reference controls.");
            if (content[1].find("deltaT          0.001;") == std::string::npos
                && content[1].find("deltaT          ") == std::string::npos)
                errors.emplace_back("Transient cavity controlDict is missing deltaT.");
        } else {
            if (content[2].find("steadyState") == std::string::npos)
                errors.emplace_back("Steady cavity fvSchemes must use steadyState time integration.");
            if (content[3].find("SIMPLE") == std::string::npos
                || content[3].find("pRefCell") == std::string::npos
                || content[3].find("pRefValue") == std::string::npos)
                errors.emplace_back("fvSolution is missing SIMPLE pressure reference controls.");
        }
        if (content[5].find("viscosityModel  constant;") == std::string::npos
            || content[5].find("nu              ") == std::string::npos)
            errors.emplace_back("physicalProperties must define constant kinematic viscosity.");
        if (content[6].find("simulationType  laminar;") == std::string::npos)
            errors.emplace_back("momentumTransport must select laminar flow.");
        if (content[4].find("uCentreline") == std::string::npos
            || content[4].find("vCentreline") == std::string::npos)
            errors.emplace_back("Cavity centreline sampling configuration is incomplete.");
    }
    return errors;
}

} // namespace cfdworkbench::openfoam
