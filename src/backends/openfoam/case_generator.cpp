#include "backends/openfoam/case_generator.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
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
        << "    format      ascii;\n"
        << "    class       " << fieldClass << ";\n"
        << "    location    \"" << location << "\";\n"
        << "    object      " << object << ";\n"
        << "}\n"
        << "// ************************************************************************* //\n\n";
    return out.str();
}

std::string renderBlockMesh(const OpenFoamCaseConfiguration& c)
{
    const auto& m = c.mesh;
    const double L = m.length;
    const double H = m.height;
    const double T = m.thickness;
    std::ostringstream out;
    out << foamHeader("system", "blockMeshDict")
        << "convertToMeters 1;\n\n"
        << "vertices\n(\n"
        << "    (0 0 0)\n"
        << "    (" << number(L) << " 0 0)\n"
        << "    (" << number(L) << " " << number(H) << " 0)\n"
        << "    (0 " << number(H) << " 0)\n"
        << "    (0 0 " << number(T) << ")\n"
        << "    (" << number(L) << " 0 " << number(T) << ")\n"
        << "    (" << number(L) << " " << number(H) << " " << number(T) << ")\n"
        << "    (0 " << number(H) << " " << number(T) << ")\n"
        << ");\n\n"
        << "blocks\n(\n"
        << "    hex (0 1 2 3 4 5 6 7) (" << m.cellsX << " " << m.cellsY
        << " 1) simpleGrading (1 1 1)\n"
        << ");\n\n"
        << "edges ();\n\n"
        << "boundary\n(\n"
        << "    inlet\n    {\n        type patch;\n        faces ((0 4 7 3));\n    }\n"
        << "    outlet\n    {\n        type patch;\n        faces ((1 2 6 5));\n    }\n"
        << "    bottomWall\n    {\n        type wall;\n        faces ((0 1 5 4));\n    }\n"
        << "    topWall\n    {\n        type wall;\n        faces ((3 7 6 2));\n    }\n"
        << "    frontAndBack\n    {\n        type empty;\n        faces ((0 3 2 1) (4 5 6 7));\n    }\n"
        << ");\n\nmergePatchPairs ();\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderVelocity(const OpenFoamCaseConfiguration& c)
{
    std::ostringstream out;
    out << foamHeader("0", "U", "volVectorField")
        << "dimensions      [velocity];\n"
        << "internalField   uniform (0 0 0);\n\n"
        << "boundaryField\n{\n"
        << "    inlet\n    {\n        type            "
        << (c.boundaryMode == ChannelBoundaryMode::PressureDriven ? "zeroGradient" : "fixedValue")
        << ";\n";
    if (c.boundaryMode == ChannelBoundaryMode::VelocityInletPressureOutlet) {
        out << "        value           uniform (" << number(c.inletVelocity) << " 0 0);\n";
    }
    out << "    }\n\n"
        << "    outlet\n    {\n        type            zeroGradient;\n    }\n\n"
        << "    bottomWall\n    {\n        type            noSlip;\n    }\n\n"
        << "    topWall\n    {\n        type            noSlip;\n    }\n\n"
        << "    frontAndBack\n    {\n        type            empty;\n    }\n"
        << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderPressure(const OpenFoamCaseConfiguration& c)
{
    std::ostringstream out;
    out << foamHeader("0", "p", "volScalarField")
        << "dimensions      [kinematicPressure];\n"
        << "internalField   uniform 0;\n\n"
        << "boundaryField\n{\n"
        << "    inlet\n    {\n        type            "
        << (c.boundaryMode == ChannelBoundaryMode::PressureDriven ? "fixedValue" : "zeroGradient")
        << ";\n";
    if (c.boundaryMode == ChannelBoundaryMode::PressureDriven) {
        out << "        value           uniform " << number(c.inletKinematicPressure) << ";\n";
    }
    out << "    }\n\n"
        << "    outlet\n    {\n        type            fixedValue;\n        value           uniform 0;\n    }\n\n"
        << "    bottomWall\n    {\n        type            zeroGradient;\n    }\n\n"
        << "    topWall\n    {\n        type            zeroGradient;\n    }\n\n"
        << "    frontAndBack\n    {\n        type            empty;\n    }\n"
        << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderPhysicalProperties(const OpenFoamCaseConfiguration& c)
{
    std::ostringstream out;
    out << foamHeader("constant", "physicalProperties")
        << "viscosityModel  constant;\n\n"
        << "// Kinematic viscosity [m2/s]\n"
        << "nu              " << number(c.kinematicViscosity) << ";\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderMomentumTransport()
{
    return foamHeader("constant", "momentumTransport")
        + "simulationType  laminar;\n\n"
        + "// ************************************************************************* //\n";
}

std::string renderControlDict(const OpenFoamCaseConfiguration& c)
{
    std::ostringstream out;
    out << foamHeader("system", "controlDict")
        << "solver          incompressibleFluid;\n\n"
        << "startFrom       startTime;\n"
        << "startTime       0;\n"
        << "stopAt          endTime;\n"
        << "endTime         " << number(c.endTime) << ";\n"
        << "deltaT          " << number(c.deltaT) << ";\n\n"
        << "writeControl    timeStep;\n"
        << "writeInterval   " << c.writeInterval << ";\n"
        << "purgeWrite      0;\n"
        << "writeFormat     ascii;\n"
        << "writePrecision  8;\n"
        << "writeCompression off;\n"
        << "timeFormat      general;\n"
        << "timePrecision   8;\n"
        << "runTimeModifiable true;\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderFvSchemes(const OpenFoamCaseConfiguration& c)
{
    const bool steady = c.timeMode == CaseTimeMode::Steady;
    std::ostringstream out;
    out << foamHeader("system", "fvSchemes")
        << "ddtSchemes\n{\n    default         " << (steady ? "steadyState" : "Euler") << ";\n}\n\n"
        << "d2dt2Schemes\n{\n    default         Euler;\n}\n\n"
        << "gradSchemes\n{\n    default         Gauss linear;\n}\n\n"
        << "divSchemes\n{\n    default         none;\n"
        << "    div(phi,U)      " << (steady ? "bounded Gauss upwind" : "Gauss upwind") << ";\n"
        << "    div((nuEff*dev2(T(grad(U))))) Gauss linear;\n}\n\n"
        << "laplacianSchemes\n{\n    default         Gauss linear corrected;\n}\n\n"
        << "interpolationSchemes\n{\n    default         linear;\n}\n\n"
        << "snGradSchemes\n{\n    default         corrected;\n}\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderFvSolution(const OpenFoamCaseConfiguration& c)
{
    const bool steady = c.timeMode == CaseTimeMode::Steady;
    std::ostringstream out;
    out << foamHeader("system", "fvSolution")
        << "solvers\n{\n"
        << "    p\n    {\n        solver          GAMG;\n        smoother        DIC;\n"
        << "        tolerance       1e-8;\n        relTol          0.05;\n    }\n\n"
        << "    pFinal\n    {\n        $p;\n        relTol          0;\n    }\n\n"
        << "    U\n    {\n        solver          smoothSolver;\n        smoother        symGaussSeidel;\n"
        << "        tolerance       1e-8;\n        relTol          0.1;\n    }\n\n"
        << "    UFinal\n    {\n        $U;\n        relTol          0;\n    }\n}\n\n"
        << "PIMPLE\n{\n"
        << "    momentumPredictor " << (steady ? "no" : "yes") << ";\n"
        << "    nOuterCorrectors  " << (steady ? 1 : 2) << ";\n"
        << "    nCorrectors       " << (steady ? 1 : 2) << ";\n"
        << "    nNonOrthogonalCorrectors 0;\n"
        << "}\n\n";
    if (steady) {
        out << "relaxationFactors\n{\n"
            << "    fields\n    {\n        p 0.3;\n    }\n"
            << "    equations\n    {\n        U 0.7;\n    }\n}\n\n";
    } else {
        out << "relaxationFactors\n{\n    equations\n    {\n        \".*\" 1;\n    }\n}\n\n";
    }
    out << "// ************************************************************************* //\n";
    return out.str();
}

std::vector<std::pair<std::filesystem::path, std::string>> renderFiles(
    const OpenFoamCaseConfiguration& c)
{
    return {
        {"system/blockMeshDict", renderBlockMesh(c)},
        {"system/controlDict", renderControlDict(c)},
        {"system/fvSchemes", renderFvSchemes(c)},
        {"system/fvSolution", renderFvSolution(c)},
        {"constant/physicalProperties", renderPhysicalProperties(c)},
        {"constant/momentumTransport", renderMomentumTransport()},
        {"0/U", renderVelocity(c)},
        {"0/p", renderPressure(c)},
    };
}

void writeAtomically(const std::filesystem::path& destination, const std::string& contents)
{
    if (std::filesystem::is_symlink(destination)) {
        throw CaseGenerationError("Refusing to replace a symbolic link: " + destination.string());
    }
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto temporary = destination.string() + ".tmp." + std::to_string(stamp);
    const auto backup = destination.string() + ".bak." + std::to_string(stamp);
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        if (!stream) {
            throw CaseGenerationError("Cannot create generated file: " + temporary);
        }
        stream.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        stream.flush();
        if (!stream) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw CaseGenerationError("Failed while writing generated file: " + temporary);
        }
    }

    const bool hadDestination = std::filesystem::exists(destination);
    std::error_code error;
    if (hadDestination) {
        std::filesystem::rename(destination, backup, error);
        if (error) {
            std::filesystem::remove(temporary);
            throw CaseGenerationError("Cannot stage existing generated file: " + destination.string());
        }
    }

    std::filesystem::rename(temporary, destination, error);
    if (error) {
        if (hadDestination) {
            std::error_code restoreError;
            std::filesystem::rename(backup, destination, restoreError);
        }
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw CaseGenerationError("Cannot commit generated file: " + destination.string());
    }
    if (hadDestination) {
        std::filesystem::remove(backup, error);
    }
}

std::string markerContents(const OpenFoamCaseConfiguration& c, bool complete)
{
    std::ostringstream out;
    out << "generator=CFDWorkbench\n"
        << "generatorVersion=0.5.0\n"
        << "openfoamFamily=Foundation\n"
        << "openfoamVersion=14\n"
        << "caseName=" << c.caseName << "\n"
        << "template=laminar2DChannel\n"
        << "generationState=" << (complete ? "complete" : "incomplete") << "\n";
    return out.str();
}

bool hasBalancedDelimiters(const std::string& content)
{
    std::vector<char> stack;
    bool inSingle = false;
    bool inDouble = false;
    bool lineComment = false;
    bool blockComment = false;
    for (std::size_t i = 0; i < content.size(); ++i) {
        const char ch = content[i];
        const char next = i + 1 < content.size() ? content[i + 1] : '\0';
        if (lineComment) {
            if (ch == '\n') lineComment = false;
            continue;
        }
        if (blockComment) {
            if (ch == '*' && next == '/') { blockComment = false; ++i; }
            continue;
        }
        if (!inSingle && !inDouble && ch == '/' && next == '/') { lineComment = true; ++i; continue; }
        if (!inSingle && !inDouble && ch == '/' && next == '*') { blockComment = true; ++i; continue; }
        if (ch == '\\' && (inSingle || inDouble)) { ++i; continue; }
        if (ch == '\'' && !inDouble) { inSingle = !inSingle; continue; }
        if (ch == '"' && !inSingle) { inDouble = !inDouble; continue; }
        if (inSingle || inDouble) continue;
        if (ch == '{' || ch == '(' || ch == '[') stack.push_back(ch);
        else if (ch == '}' || ch == ')' || ch == ']') {
            if (stack.empty()) return false;
            const char open = stack.back();
            stack.pop_back();
            if ((ch == '}' && open != '{') || (ch == ')' && open != '(')
                || (ch == ']' && open != '[')) return false;
        }
    }
    return stack.empty() && !inSingle && !inDouble && !blockComment;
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

} // namespace

std::vector<std::string> OpenFoamCaseGenerator::validateConfiguration(
    const OpenFoamCaseConfiguration& c)
{
    std::vector<std::string> errors;
    if (!isSafeCaseName(c.caseName)) {
        errors.emplace_back("Case name must be 1–64 characters using only letters, digits, '_' or '-'.");
    }
    if (c.targetDirectory.empty()) errors.emplace_back("A target case directory is required.");
    if (c.timeMode != CaseTimeMode::Steady && c.timeMode != CaseTimeMode::Transient)
        errors.emplace_back("Unsupported time mode selected.");
    if (c.boundaryMode != ChannelBoundaryMode::VelocityInletPressureOutlet
        && c.boundaryMode != ChannelBoundaryMode::PressureDriven)
        errors.emplace_back("Unsupported channel boundary-condition mode selected.");
    if (!finitePositive(c.mesh.length)) errors.emplace_back("Channel length must be finite and greater than zero.");
    if (!finitePositive(c.mesh.height)) errors.emplace_back("Channel height must be finite and greater than zero.");
    if (!finitePositive(c.mesh.thickness)) errors.emplace_back("2D extrusion thickness must be finite and greater than zero.");
    if (c.mesh.cellsX == 0 || c.mesh.cellsX > 10000) errors.emplace_back("X cell count must be between 1 and 10000.");
    if (c.mesh.cellsY == 0 || c.mesh.cellsY > 10000) errors.emplace_back("Y cell count must be between 1 and 10000.");
    if (static_cast<std::uint64_t>(c.mesh.cellsX) * c.mesh.cellsY > 50000000ULL)
        errors.emplace_back("Requested mesh exceeds the 50-million-cell safety limit.");
    if (!finitePositive(c.kinematicViscosity)) errors.emplace_back("Kinematic viscosity nu must be finite and greater than zero.");
    if (c.boundaryMode == ChannelBoundaryMode::VelocityInletPressureOutlet
        && (!std::isfinite(c.inletVelocity) || c.inletVelocity <= 0.0))
        errors.emplace_back("Inlet velocity must be finite and greater than zero for a velocity inlet.");
    if (c.boundaryMode == ChannelBoundaryMode::PressureDriven
        && (!std::isfinite(c.inletKinematicPressure) || c.inletKinematicPressure <= 0.0))
        errors.emplace_back("Inlet kinematic pressure must be finite and greater than zero for pressure-driven flow.");
    if (!finitePositive(c.endTime)) errors.emplace_back("End time/iteration limit must be finite and greater than zero.");
    if (!finitePositive(c.deltaT)) errors.emplace_back("deltaT must be finite and greater than zero.");
    if (c.writeInterval == 0 || c.writeInterval > 100000000U)
        errors.emplace_back("Write interval must be between 1 and 100000000 time steps.");
    return errors;
}

CaseGenerationResult OpenFoamCaseGenerator::generate(
    const OpenFoamCaseConfiguration& c) const
{
    const auto validation = validateConfiguration(c);
    if (!validation.empty()) {
        std::ostringstream message;
        message << "Case configuration is invalid:";
        for (const auto& issue : validation) message << "\n - " << issue;
        throw CaseGenerationError(message.str());
    }

    std::error_code error;
    const auto target = std::filesystem::absolute(c.targetDirectory, error).lexically_normal();
    if (error || target.empty() || target == target.root_path()) {
        throw CaseGenerationError("The target directory is not a safe case directory.");
    }
    std::filesystem::create_directories(target, error);
    if (error) throw CaseGenerationError("Cannot create case directory: " + target.string());
    if (std::filesystem::is_symlink(target)) {
        throw CaseGenerationError("Refusing to generate a case through a symbolic-link target directory.");
    }

    const auto marker = target / markerName;
    if (std::filesystem::is_symlink(marker)) {
        throw CaseGenerationError("Refusing to follow a symbolic-link generation marker.");
    }
    if (std::filesystem::exists(marker)) {
        if (!std::filesystem::is_regular_file(marker)) {
            throw CaseGenerationError("The CFD Workbench generation marker is not a regular file.");
        }
        const std::string markerText = readText(marker);
        if (markerText.find("generator=CFDWorkbench\n") == std::string::npos
            || markerText.find("openfoamFamily=Foundation\n") == std::string::npos
            || markerText.find("openfoamVersion=14\n") == std::string::npos) {
            throw CaseGenerationError("The existing generation marker is not recognized as a CFD Workbench Foundation 14 case.");
        }
    } else {
        for (const auto& entry : std::filesystem::directory_iterator(target)) {
            throw CaseGenerationError("Target directory is not empty and is not a CFD Workbench-generated case: "
                                      + entry.path().string());
        }
    }
    // Mark ownership before writing the first file. An interrupted first
    // generation can then be safely resumed without deleting user data.
    writeAtomically(marker, markerContents(c, false));

    for (const auto& relative : {std::filesystem::path("0"), std::filesystem::path("constant"),
                                 std::filesystem::path("system")}) {
        const auto directory = target / relative;
        if (std::filesystem::exists(directory) && std::filesystem::is_symlink(directory)) {
            throw CaseGenerationError("Refusing to write through symbolic-link directory: " + directory.string());
        }
        std::filesystem::create_directories(directory, error);
        if (error) throw CaseGenerationError("Cannot create case subdirectory: " + directory.string());
    }

    CaseGenerationResult result;
    result.caseDirectory = target;
    for (const auto& file : renderFiles(c)) {
        const auto destination = target / file.first;
        writeAtomically(destination, file.second);
        result.filesWritten.push_back(destination);
    }
    writeAtomically(marker, markerContents(c, true));
    result.filesWritten.push_back(marker);

    const auto generatedValidation = validateGeneratedCase(target);
    if (!generatedValidation.empty()) {
        std::ostringstream message;
        message << "Generated case failed structural validation:";
        for (const auto& issue : generatedValidation) message << "\n - " << issue;
        throw CaseGenerationError(message.str());
    }
    return result;
}

std::vector<std::string> OpenFoamCaseGenerator::validateGeneratedCase(
    const std::filesystem::path& caseDirectory)
{
    std::vector<std::string> errors;
    const std::vector<std::pair<std::string, std::string>> required = {
        {"system/blockMeshDict", "blockMeshDict"},
        {"system/controlDict", "controlDict"},
        {"system/fvSchemes", "fvSchemes"},
        {"system/fvSolution", "fvSolution"},
        {"constant/physicalProperties", "physicalProperties"},
        {"constant/momentumTransport", "momentumTransport"},
        {"0/U", "U"},
        {"0/p", "p"},
    };
    std::vector<std::string> contents;
    contents.reserve(required.size());
    for (const auto& item : required) {
        const auto path = caseDirectory / item.first;
        if (std::filesystem::is_symlink(path) || !std::filesystem::is_regular_file(path)) {
            errors.emplace_back("Required case file is missing, not regular, or a symbolic link: " + item.first);
            contents.emplace_back();
            continue;
        }
        const std::string content = readText(path);
        if (content.empty()) errors.emplace_back("Required case file is empty: " + item.first);
        if (content.find("object      " + item.second + ";") == std::string::npos) {
            errors.emplace_back("OpenFOAM FoamFile object header is missing or incorrect: " + item.first);
        }
        if (!hasBalancedDelimiters(content)) errors.emplace_back("Unbalanced dictionary delimiters: " + item.first);
        contents.push_back(content);
    }
    const auto markerPath = caseDirectory / markerName;
    if (!std::filesystem::is_regular_file(markerPath)) {
        errors.emplace_back("CFD Workbench generation marker is missing.");
    } else if (readText(markerPath).find("generationState=complete") == std::string::npos) {
        errors.emplace_back("CFD Workbench generation marker reports an incomplete generation.");
    }

    if (contents.size() > 2
        && contents[2].find("d2dt2Schemes\n{\n    default         Euler;") == std::string::npos)
        errors.emplace_back("fvSchemes must contain d2dt2Schemes/default Euler for OpenFOAM Foundation 14.");
    const std::string& block = contents[0];
    const std::string& u = contents[6];
    const std::string& p = contents[7];
    for (const char* patch : {"inlet", "outlet", "bottomWall", "topWall", "frontAndBack"}) {
        if (block.find(std::string("    ") + patch + "\n") == std::string::npos)
            errors.emplace_back(std::string("Mesh patch is missing: ") + patch);
        if (u.find(std::string("    ") + patch + "\n") == std::string::npos)
            errors.emplace_back(std::string("Velocity field boundary is missing: ") + patch);
        if (p.find(std::string("    ") + patch + "\n") == std::string::npos)
            errors.emplace_back(std::string("Pressure field boundary is missing: ") + patch);
    }
    if (contents[1].find("solver          incompressibleFluid;") == std::string::npos)
        errors.emplace_back("controlDict does not select the OpenFOAM Foundation 14 incompressibleFluid module.");
    if (contents[4].find("viscosityModel  constant;") == std::string::npos
        || contents[4].find("nu              ") == std::string::npos)
        errors.emplace_back("physicalProperties does not define constant kinematic viscosity.");
    if (contents[5].find("simulationType  laminar;") == std::string::npos)
        errors.emplace_back("momentumTransport does not select laminar flow.");
    if (contents[2].find("div(phi,U)") == std::string::npos)
        errors.emplace_back("fvSchemes is missing the velocity convection scheme.");
    if (contents[3].find("PIMPLE") == std::string::npos)
        errors.emplace_back("fvSolution is missing the Foundation 14 PIMPLE controls.");
    return errors;
}

double OpenFoamCaseGenerator::poiseuilleMeanVelocity(double deltaKinematicPressure,
                                                      double channelHeight,
                                                      double kinematicViscosity,
                                                      double channelLength)
{
    if (!finitePositive(deltaKinematicPressure) || !finitePositive(channelHeight)
        || !finitePositive(kinematicViscosity) || !finitePositive(channelLength)) {
        throw std::invalid_argument("Poiseuille reference inputs must all be finite and positive.");
    }
    return deltaKinematicPressure * channelHeight * channelHeight
        / (12.0 * kinematicViscosity * channelLength);
}

double OpenFoamCaseGenerator::poiseuilleMaximumVelocity(double deltaKinematicPressure,
                                                         double channelHeight,
                                                         double kinematicViscosity,
                                                         double channelLength)
{
    return 1.5 * poiseuilleMeanVelocity(deltaKinematicPressure, channelHeight,
                                        kinematicViscosity, channelLength);
}

} // namespace cfdworkbench::openfoam
