#include "backends/openfoam/three_d_case_generator.h"

#include "backends/openfoam/physics_configuration.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <fstream>
#include <functional>
#include <iomanip>
#include <locale>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>
#include <utility>

namespace cfdworkbench::openfoam {
namespace {

constexpr const char* markerName = ".cfdworkbench-generated";
const char* templateName(const ThreeDCaseConfiguration& c, bool nativePolyMeshSource = false)
{
    if (nativePolyMeshSource) return "importedOpenFoamPolyMesh3D";
    return c.extrudedTwoDimensional ? "importedMesh2DExtruded" : "importedMesh3D";
}

bool finitePositive(double value)
{
    return std::isfinite(value) && value > 0.0;
}

PressureVelocityCoupling effectiveCoupling(const ThreeDCaseConfiguration& c)
{
    if (c.pressureVelocityCoupling != PressureVelocityCoupling::Automatic)
        return c.pressureVelocityCoupling;
    return c.timeMode == CaseTimeMode::Steady
        ? PressureVelocityCoupling::SIMPLE : PressureVelocityCoupling::PIMPLE;
}

const char* couplingName(PressureVelocityCoupling coupling)
{
    switch (coupling) {
    case PressureVelocityCoupling::SIMPLE: return "SIMPLE";
    case PressureVelocityCoupling::PISO: return "PISO";
    case PressureVelocityCoupling::PIMPLE: return "PIMPLE";
    default: return "Automatic";
    }
}

std::string number(double value)
{
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(12) << std::defaultfloat << value;
    return stream.str();
}

std::string vectorValue(const std::array<double, 3>& value)
{
    return "(" + number(value[0]) + " " + number(value[1]) + " " + number(value[2]) + ")";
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

std::string turbulenceModelToken(TurbulenceModel model)
{
    switch (model) {
    case TurbulenceModel::Laminar: return "laminar";
    case TurbulenceModel::KEpsilon: return "kEpsilon";
    case TurbulenceModel::RNGkEpsilon: return "RNGkEpsilon";
    case TurbulenceModel::RealizableKE: return "realizableKE";
    case TurbulenceModel::KOmegaSST: return "kOmegaSST";
    case TurbulenceModel::KOmega: return "kOmega";
    case TurbulenceModel::KOmega2006: return "kOmega2006";
    case TurbulenceModel::KOmegaSSTSAS: return "kOmegaSSTSAS";
    case TurbulenceModel::SpalartAllmaras: return "SpalartAllmaras";
    case TurbulenceModel::LESSmagorinsky: return "Smagorinsky";
    case TurbulenceModel::LESWALE: return "WALE";
    case TurbulenceModel::LESkEqn: return "kEqn";
    case TurbulenceModel::LESdynamicKEqn: return "dynamicKEqn";
    case TurbulenceModel::LaheyKEpsilon: return "LaheyKEpsilon";
    case TurbulenceModel::KOmegaSSTSato: return "kOmegaSSTSato";
    case TurbulenceModel::ContinuousGasKEpsilon: return "continuousGasKEpsilon";
    case TurbulenceModel::MixtureKEpsilon: return "mixtureKEpsilon";
    case TurbulenceModel::LESSmagorinskyZhang: return "SmagorinskyZhang";
    case TurbulenceModel::LESNicenoKEqn: return "NicenoKEqn";
    case TurbulenceModel::LESContinuousGasKEqn: return "continuousGasKEqn";
    }
    return "unsupported";
}

std::string patchMeshType(const physics::BoundaryConditionConfiguration& patch)
{
    if (!patch.meshPatchType.empty()) return patch.meshPatchType;
    switch (patch.type) {
    case physics::BoundaryConditionType::NoSlipWall:
    case physics::BoundaryConditionType::SlipWall: return "wall";
    case physics::BoundaryConditionType::Symmetry: return "symmetryPlane";
    case physics::BoundaryConditionType::VelocityInlet:
    case physics::BoundaryConditionType::PressureOutlet:
    case physics::BoundaryConditionType::ZeroGradient: return "patch";
    case physics::BoundaryConditionType::Unassigned: break;
    }
    return {};
}

std::string velocityCondition(const physics::BoundaryConditionConfiguration& patch)
{
    if (!patch.velocityCondition.empty()) {
        // Older saved projects may store the field token `symmetry`. For a
        // polyMesh symmetryPlane patch Foundation 14 requires the field token
        // to be symmetryPlane as well; normalize only this legacy mismatch.
        if (patchMeshType(patch) == "symmetryPlane" && patch.velocityCondition == "symmetry")
            return "symmetryPlane";
        return patch.velocityCondition;
    }
    switch (patch.type) {
    case physics::BoundaryConditionType::VelocityInlet: return "fixedValue";
    case physics::BoundaryConditionType::PressureOutlet: return "pressureInletOutletVelocity";
    case physics::BoundaryConditionType::NoSlipWall: return "noSlip";
    case physics::BoundaryConditionType::SlipWall: return "slip";
    case physics::BoundaryConditionType::Symmetry: return "symmetryPlane";
    case physics::BoundaryConditionType::ZeroGradient: return "zeroGradient";
    case physics::BoundaryConditionType::Unassigned: return {};
    }
    return {};
}

std::string pressureCondition(const physics::BoundaryConditionConfiguration& patch)
{
    if (!patch.pressureCondition.empty()) {
        if (patchMeshType(patch) == "symmetryPlane" && patch.pressureCondition == "symmetry")
            return "symmetryPlane";
        return patch.pressureCondition;
    }
    switch (patch.type) {
    case physics::BoundaryConditionType::PressureOutlet: return "fixedValue";
    case physics::BoundaryConditionType::Symmetry: return "symmetryPlane";
    case physics::BoundaryConditionType::VelocityInlet:
    case physics::BoundaryConditionType::NoSlipWall:
    case physics::BoundaryConditionType::ZeroGradient: return "zeroGradient";
    case physics::BoundaryConditionType::SlipWall: return "fixedFluxPressure";
    case physics::BoundaryConditionType::Unassigned: return {};
    }
    return {};
}

bool validFoamWord(const std::string& value)
{
    static const std::regex pattern("^[A-Za-z_][A-Za-z0-9_.-]*$");
    return std::regex_match(value, pattern);
}

bool safeCaseName(const std::string& value)
{
    static const std::regex pattern("^[A-Za-z0-9_-]{1,64}$");
    return std::regex_match(value, pattern);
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

void writeAtomically(const std::filesystem::path& destination, const std::string& contents)
{
    if (std::filesystem::is_symlink(destination)) {
        throw ThreeDCaseGenerationError("Refusing to replace a symbolic-link file: " + destination.string());
    }
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto temporary = destination.string() + ".tmp." + std::to_string(stamp);
    const auto backup = destination.string() + ".bak." + std::to_string(stamp);
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        if (!stream) throw ThreeDCaseGenerationError("Cannot create generated file: " + temporary);
        stream.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        stream.flush();
        if (!stream) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw ThreeDCaseGenerationError("Failed while writing generated file: " + temporary);
        }
    }
    const bool hadDestination = std::filesystem::exists(destination);
    std::error_code error;
    if (hadDestination) {
        std::filesystem::rename(destination, backup, error);
        if (error) {
            std::filesystem::remove(temporary);
            throw ThreeDCaseGenerationError("Cannot stage existing generated file: " + destination.string());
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
        throw ThreeDCaseGenerationError("Cannot commit generated file: " + destination.string());
    }
    if (hadDestination) std::filesystem::remove(backup, error);
}

void copyAtomically(const std::filesystem::path& source, const std::filesystem::path& destination)
{
    if (!std::filesystem::is_regular_file(source) || std::filesystem::file_size(source) == 0) {
        throw ThreeDCaseGenerationError("The source Gmsh mesh is missing or empty: " + source.string());
    }
    if (std::filesystem::is_symlink(destination)) {
        throw ThreeDCaseGenerationError("Refusing to replace a symbolic-link mesh file: " + destination.string());
    }
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto temporary = destination.string() + ".tmp." + std::to_string(stamp);
    const auto backup = destination.string() + ".bak." + std::to_string(stamp);
    std::error_code error;
    std::filesystem::copy_file(source, temporary, std::filesystem::copy_options::overwrite_existing, error);
    if (error) throw ThreeDCaseGenerationError("Cannot stage source Gmsh mesh: " + error.message());
    const bool hadDestination = std::filesystem::exists(destination);
    if (hadDestination) {
        std::filesystem::rename(destination, backup, error);
        if (error) {
            std::filesystem::remove(temporary);
            throw ThreeDCaseGenerationError("Cannot stage the previous Gmsh mesh copy: " + error.message());
        }
    }
    std::filesystem::rename(temporary, destination, error);
    if (error) {
        if (hadDestination) {
            std::error_code ignored;
            std::filesystem::rename(backup, destination, ignored);
        }
        std::filesystem::remove(temporary);
        throw ThreeDCaseGenerationError("Cannot commit the case Gmsh mesh copy: " + error.message());
    }
    if (hadDestination) std::filesystem::remove(backup, error);
}


// Copy a prepared native polyMesh into the staged case. Copying only the
// required five files would discard useful OpenFOAM mesh metadata such as
// cellZones, faceZones, pointZones and sets, so retain every regular file while
// refusing symlinks and special files. Generation remains staged/atomic.
void copyPolyMeshDirectory(const std::filesystem::path& source,
                           const std::filesystem::path& destination)
{
    if (!std::filesystem::is_directory(source) || std::filesystem::is_symlink(source))
        throw ThreeDCaseGenerationError("The selected OpenFOAM polyMesh source is missing or unsafe: " + source.string());
    for (const char* required : {"points", "faces", "owner", "neighbour", "boundary"}) {
        const auto path = source / required;
        if (std::filesystem::is_symlink(path) || !std::filesystem::is_regular_file(path)
            || std::filesystem::file_size(path) == 0)
            throw ThreeDCaseGenerationError("The selected OpenFOAM polyMesh is missing a required regular file: " + std::string(required));
    }
    std::error_code error;
    std::filesystem::create_directories(destination, error);
    if (error) throw ThreeDCaseGenerationError("Cannot create staged constant/polyMesh: " + error.message());
    for (std::filesystem::recursive_directory_iterator it(source, error), end; it != end; it.increment(error)) {
        if (error) throw ThreeDCaseGenerationError("Cannot enumerate the source polyMesh: " + error.message());
        if (it->is_symlink(error) || error)
            throw ThreeDCaseGenerationError("The source polyMesh contains a symbolic link; refusing an unsafe recursive copy.");
        const auto relative = std::filesystem::relative(it->path(), source, error);
        if (error || relative.empty() || relative.is_absolute())
            throw ThreeDCaseGenerationError("Cannot resolve a safe relative path inside the source polyMesh.");
        const auto target = destination / relative;
        if (it->is_directory(error)) {
            std::filesystem::create_directories(target, error);
        } else if (it->is_regular_file(error)) {
            std::filesystem::create_directories(target.parent_path(), error);
            if (!error) std::filesystem::copy_file(it->path(), target,
                std::filesystem::copy_options::overwrite_existing, error);
        } else {
            throw ThreeDCaseGenerationError("The source polyMesh contains a non-regular filesystem entry: " + relative.generic_string());
        }
        if (error) throw ThreeDCaseGenerationError("Cannot copy polyMesh entry '" + relative.generic_string() + "': " + error.message());
    }
}

bool sameFileContents(const std::filesystem::path& first, const std::filesystem::path& second)
{
    std::error_code error;
    if (!std::filesystem::is_regular_file(first, error) || error) return false;
    if (!std::filesystem::is_regular_file(second, error) || error) return false;
    const auto firstSize = std::filesystem::file_size(first, error);
    if (error) return false;
    const auto secondSize = std::filesystem::file_size(second, error);
    if (error || firstSize != secondSize) return false;

    std::ifstream a(first, std::ios::binary);
    std::ifstream b(second, std::ios::binary);
    if (!a || !b) return false;
    std::array<char, 64U * 1024U> aBuffer{};
    std::array<char, 64U * 1024U> bBuffer{};
    while (a && b) {
        a.read(aBuffer.data(), static_cast<std::streamsize>(aBuffer.size()));
        b.read(bBuffer.data(), static_cast<std::streamsize>(bBuffer.size()));
        const auto aCount = a.gcount();
        const auto bCount = b.gcount();
        if (aCount != bCount || !std::equal(aBuffer.begin(), aBuffer.begin() + aCount, bBuffer.begin()))
            return false;
    }
    return a.eof() && b.eof();
}

// Re-generation may retain time directories/postProcessing only when the
// complete native mesh source is unchanged. This comparison is intentionally
// content-based rather than path-based.
bool sameDirectoryContents(const std::filesystem::path& first, const std::filesystem::path& second)
{
    if (!std::filesystem::is_directory(first) || !std::filesystem::is_directory(second)) return false;
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator it(first, error), end; it != end && !error; it.increment(error)) {
        if (it->is_symlink(error) || error) return false;
        const auto relative = std::filesystem::relative(it->path(), first, error);
        if (error) return false;
        const auto other = second / relative;
        if (it->is_directory(error)) {
            if (!std::filesystem::is_directory(other, error) || error) return false;
        } else if (it->is_regular_file(error)) {
            if (!sameFileContents(it->path(), other)) return false;
        } else return false;
    }
    if (error) return false;
    for (std::filesystem::recursive_directory_iterator it(second, error), end; it != end && !error; it.increment(error)) {
        if (it->is_symlink(error) || error) return false;
        const auto relative = std::filesystem::relative(it->path(), second, error);
        if (error || !std::filesystem::exists(first / relative, error) || error) return false;
    }
    return !error;
}

bool isNumericTimeDirectory(const std::string& name)
{
    if (name == "0") return false; // the initial field directory is merged separately
    static const std::regex numericTime(R"(^[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?$)");
    return std::regex_match(name, numericTime);
}

bool isProcessorDirectory(const std::string& name)
{
    if (name.rfind("processor", 0) != 0 || name.size() <= 9U) return false;
    return std::all_of(name.begin() + 9, name.end(), [](unsigned char value) { return std::isdigit(value) != 0; });
}

bool isGeneratedTurbulenceInitialField(const std::filesystem::path& relative)
{
    if (relative.parent_path() != std::filesystem::path("0")) return false;
    const auto filename = relative.filename().string();
    return filename == "k" || filename == "epsilon" || filename == "omega"
        || filename == "nut" || filename == "nuTilda" || filename == "R";
}

void mergePreservedCaseEntries(const std::filesystem::path& previousCase,
                               const std::filesystem::path& stagedCase,
                               bool preserveMeshOutputs)
{
    std::error_code error;
    std::function<void(const std::filesystem::path&, const std::filesystem::path&)> mergeDirectory;
    mergeDirectory = [&](const std::filesystem::path& oldDirectory,
                         const std::filesystem::path& relativeDirectory) {
        std::filesystem::directory_iterator iterator(oldDirectory,
            std::filesystem::directory_options::skip_permission_denied, error);
        if (error) throw ThreeDCaseGenerationError("Cannot inspect the previous case while preserving user files: " + error.message());
        const std::filesystem::directory_iterator end;
        for (; iterator != end; iterator.increment(error)) {
            if (error) throw ThreeDCaseGenerationError("Cannot enumerate the previous case while preserving user files: " + error.message());
            const auto& entry = *iterator;
            const bool symbolicLink = entry.is_symlink(error);
            if (error) throw ThreeDCaseGenerationError("Cannot inspect a previous case entry: " + error.message());
            if (symbolicLink) continue;
            const auto name = entry.path().filename().string();
            const auto relative = relativeDirectory / entry.path().filename();
            if (relative == std::filesystem::path(markerName)) continue;

            // Mesh-dependent outputs are historical results for a particular
            // mesh/patch contract. Preserve them only when source mesh and
            // physical patch/cell-zone manifests are unchanged.
            if (!preserveMeshOutputs && relativeDirectory.empty()
                && (name == "postProcessing" || isNumericTimeDirectory(name) || isProcessorDirectory(name)))
                continue;
            if (!preserveMeshOutputs && relative == std::filesystem::path("constant/polyMesh"))
                continue;

            // These fields are generated according to the currently selected
            // turbulence model. Do not resurrect stale fields from a previous
            // RAS/LES model when the new staged model no longer creates them.
            if (isGeneratedTurbulenceInitialField(relative)
                && !std::filesystem::exists(stagedCase / relative))
                continue;

            const auto destination = stagedCase / relative;
            if (entry.is_directory(error)) {
                if (!std::filesystem::exists(destination, error)) {
                    std::filesystem::create_directories(destination, error);
                    if (error) throw ThreeDCaseGenerationError("Cannot preserve native case directory '" + relative.generic_string() + "': " + error.message());
                } else if (!std::filesystem::is_directory(destination, error)) {
                    // A new generated file owns this path; do not replace it
                    // with an old directory of the same name.
                    error.clear();
                    continue;
                }
                mergeDirectory(entry.path(), relative);
            } else if (entry.is_regular_file(error)) {
                if (!std::filesystem::exists(destination, error)) {
                    std::filesystem::create_directories(destination.parent_path(), error);
                    if (error) throw ThreeDCaseGenerationError("Cannot create parent while preserving native file '" + relative.generic_string() + "': " + error.message());
                    std::filesystem::copy_file(entry.path(), destination, std::filesystem::copy_options::none, error);
                    if (error) throw ThreeDCaseGenerationError("Cannot preserve native case file '" + relative.generic_string() + "': " + error.message());
                }
            }
            error.clear();
        }
    };
    mergeDirectory(previousCase, {});
}

std::string renderPhysicalProperties(const physics::EngineeringModelConfiguration& model)
{
    const double nu = model.dynamicViscosity / model.density;
    std::ostringstream out;
    out << foamHeader("constant", "physicalProperties")
        << "viscosityModel  constant;\n\n"
        << "// Material: " << model.materialName << "\n"
        << "// Workbench density [kg/m3]: " << number(model.density) << "\n"
        << "// Workbench dynamic viscosity [Pa.s]: " << number(model.dynamicViscosity) << " (nu = mu/rho)\n"
        << "nu              " << number(nu) << ";\n"
        << "rho             " << number(model.density) << ";\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderMomentumTransport(const physics::EngineeringModelConfiguration& model)
{
    std::ostringstream out;
    out << foamHeader("constant", "momentumTransport");
    if (model.turbulenceModel == TurbulenceModel::Laminar) {
        out << "simulationType  laminar;\n";
    } else if (isLesTurbulenceModel(model.turbulenceModel)) {
        out << "simulationType  LES;\n\n"
            << "LES\n{\n"
            << "    model           " << turbulenceModelToken(model.turbulenceModel) << ";\n"
            << "    turbulence      on;\n"
            << "    delta           cubeRootVol;\n"
            << "}\n";
    } else {
        out << "simulationType  RAS;\n\n"
            << "RAS\n{\n"
            << "    model           " << turbulenceModelToken(model.turbulenceModel) << ";\n"
            << "    turbulence      on;\n"
            << "    viscosityModel  Newtonian;\n"
            << "}\n";
    }
    out << "\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderControlDict(const ThreeDCaseConfiguration& c)
{
    std::ostringstream out;
    out << foamHeader("system", "controlDict")
        // Foundation 14 foamRun selects its run-time solver module from the
        // native `solver` entry in controlDict. Do not write the legacy selector:
        // inspectSolverCase() and foamRun's solver selection both require this.
        << "solver          incompressibleFluid;\n\n"
        << "startFrom       " << c.startFrom << ";\n"
        << "startTime       " << number(c.startTime) << ";\n"
        << "stopAt          " << c.stopAt << ";\n"
        << "endTime         " << number(c.endTime) << ";\n"
        << "deltaT          " << number(c.deltaT) << ";\n\n"
        << "writeControl    " << c.writeControl << ";\n"
        << "writeInterval   " << number(c.writeIntervalValue) << ";\n"
        << "purgeWrite      " << c.purgeWrite << ";\n"
        << "writeFormat     " << c.writeFormat << ";\n"
        << "writePrecision  " << c.writePrecision << ";\n"
        << "writeCompression " << (c.writeCompression ? "on" : "off") << ";\n"
        << "timeFormat      " << c.timeFormat << ";\n"
        << "timePrecision   " << c.timePrecision << ";\n"
        << "runTimeModifiable " << (c.runTimeModifiable ? "true" : "false") << ";\n"
        << "adjustTimeStep  " << (c.adjustTimeStep ? "yes" : "no") << ";\n";
    if (c.adjustTimeStep) out << "maxCo           " << number(c.maxCo) << ";\n";
    out << "\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderFvSchemes(const ThreeDCaseConfiguration& c,
                           const physics::EngineeringModelConfiguration& model)
{
    const bool steady = c.timeMode == CaseTimeMode::Steady;
    const std::string ddt = c.ddtScheme.empty() ? (steady ? "steadyState" : "Euler") : c.ddtScheme;
    const std::string grad = c.gradientScheme.empty() ? "Gauss linear" : c.gradientScheme;
    const std::string convection = c.convectionScheme.empty()
        ? (steady ? "bounded Gauss linearUpwind grad(U)" : "Gauss linearUpwind grad(U)")
        : c.convectionScheme;
    const std::string laplacian = c.laplacianScheme.empty() ? "Gauss linear corrected" : c.laplacianScheme;
    const std::string interpolation = c.interpolationScheme.empty() ? "linear" : c.interpolationScheme;
    const std::string snGrad = c.surfaceNormalGradientScheme.empty() ? "corrected" : c.surfaceNormalGradientScheme;
    const std::string scalarConvection = c.turbulenceConvectionScheme.empty()
        ? (steady ? "bounded Gauss limitedLinear 1" : "Gauss limitedLinear 1")
        : c.turbulenceConvectionScheme;
    const std::string wallDistance = c.wallDistanceMethod.empty() ? "meshWave" : c.wallDistanceMethod;
    std::ostringstream out;
    const std::string d2dt2 = c.d2dt2Scheme.empty() ? "Euler" : c.d2dt2Scheme;
    out << foamHeader("system", "fvSchemes")
        << "ddtSchemes\n{\n    default         " << ddt << ";\n}\n\n"
        << "d2dt2Schemes\n{\n    default         " << d2dt2 << ";\n}\n\n"
        << "gradSchemes\n{\n    default         " << grad << ";\n}\n\n"
        << "divSchemes\n{\n    default         none;\n"
        << "    div(phi,U)      " << convection << ";\n";
    if (isTwoEquationRasModel(model.turbulenceModel) || isLESKEqnModel(model.turbulenceModel)) {
        out << "    div(phi,k)      " << scalarConvection << ";\n";
        if (isKEpsilonFamily(model.turbulenceModel)) {
            out << "    div(phi,epsilon) " << scalarConvection << ";\n";
        } else if (isKOmegaFamily(model.turbulenceModel)) {
            out << "    div(phi,omega)  " << scalarConvection << ";\n";
        }
    } else if (isSpalartAllmaras(model.turbulenceModel)) {
        out << "    div(phi,nuTilda) " << scalarConvection << ";\n";
    }
    out << "    div((nuEff*dev2(T(grad(U))))) Gauss linear;\n}\n\n"
        << "laplacianSchemes\n{\n    default         " << laplacian << ";\n}\n\n"
        << "interpolationSchemes\n{\n    default         " << interpolation << ";\n}\n\n"
        << "snGradSchemes\n{\n    default         " << snGrad << ";\n}\n\n"
        << "wallDist\n{\n    method          " << wallDistance << ";\n}\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderFvSolution(const ThreeDCaseConfiguration& c,
                             const physics::EngineeringModelConfiguration& model)
{
    const auto coupling = effectiveCoupling(c);
    const bool steady = coupling == PressureVelocityCoupling::SIMPLE;
    std::string transportedFields = "U";
    if (isKEpsilonFamily(model.turbulenceModel)) transportedFields = "U|k|epsilon";
    else if (isKOmegaFamily(model.turbulenceModel)) transportedFields = "U|k|omega";
    else if (isSpalartAllmaras(model.turbulenceModel)) transportedFields = "U|nuTilda";
    else if (isLESKEqnModel(model.turbulenceModel)) transportedFields = "U|k";

    std::ostringstream out;
    out << foamHeader("system", "fvSolution")
        << "solvers\n{\n"
        << "    p\n    {\n        solver          " << c.pSolver << ";\n";
    if (c.pSolver == "GAMG") out << "        smoother        " << c.pSmoother << ";\n";
    out << "        tolerance       " << number(c.pTolerance) << ";\n"
        << "        relTol          " << number(c.pRelTol) << ";\n"
        << "        maxIter         " << c.pMaxIter << ";\n    }\n\n"
        << "    pFinal\n    {\n        $p;\n"
        << "        tolerance       " << number(c.pFinalTolerance) << ";\n"
        << "        relTol          " << number(c.pFinalRelTol) << ";\n    }\n\n"
        << "    pcorr\n    {\n        solver          " << c.pSolver << ";\n"
        << "        tolerance       " << number(c.pTolerance) << ";\n"
        << "        relTol          0;\n        maxIter         " << c.pMaxIter << ";\n    }\n\n"
        << "    \"(" << transportedFields << ")\"\n    {\n"
        << "        solver          " << c.uSolver << ";\n";
    if (c.uSolver == "smoothSolver") out << "        smoother        " << c.uSmoother << ";\n";
    out << "        tolerance       " << number(c.uTolerance) << ";\n"
        << "        relTol          " << number(c.uRelTol) << ";\n"
        << "        maxIter         " << c.uMaxIter << ";\n    }\n";
    if (!steady) {
        const std::string finalPattern = transportedFields == "U"
            ? "UFinal" : "(" + transportedFields + ")Final";
        out << "\n    \"" << finalPattern << "\"\n    {\n"
            << "        $U;\n"
            << "        relTol          " << number(c.uFinalRelTol) << ";\n"
            << "        tolerance       " << number(c.uFinalTolerance) << ";\n    }\n";
    }
    out << "}\n\n";
    if (steady) {
        out << "SIMPLE\n{\n"
            << "    nNonOrthogonalCorrectors " << c.nNonOrthogonalCorrectors << ";\n"
            << "    pRefCell       " << model.pressureReferenceCell << ";\n"
            << "    pRefValue      " << number(model.pressureReferenceValue) << ";\n"
            << "    residualControl\n    {\n"
            << "        p               " << number(c.pResidualControl) << ";\n"
            << "        U               " << number(c.uResidualControl) << ";\n";
        if (isKEpsilonFamily(model.turbulenceModel)) out << "        k               1e-5;\n        epsilon         1e-5;\n";
        else if (isKOmegaFamily(model.turbulenceModel)) out << "        k               1e-5;\n        omega           1e-5;\n";
        else if (isLESKEqnModel(model.turbulenceModel)) out << "        k               1e-5;\n";
        else if (isSpalartAllmaras(model.turbulenceModel)) out << "        nuTilda         1e-5;\n";
        out << "    }\n}\n\n"
            << "relaxationFactors\n{\n"
            << "    fields\n    {\n        p " << number(c.pRelaxation) << ";\n    }\n"
            << "    equations\n    {\n        U " << number(c.uRelaxation) << ";\n";
        if (isKEpsilonFamily(model.turbulenceModel)) out << "        k 0.7;\n        epsilon 0.7;\n";
        if (isKOmegaFamily(model.turbulenceModel)) out << "        k 0.7;\n        omega 0.7;\n";
        if (isLESKEqnModel(model.turbulenceModel)) out << "        k 0.7;\n";
        if (isSpalartAllmaras(model.turbulenceModel)) out << "        nuTilda 0.7;\n";
        out << "    }\n}\n";
    } else {
        const unsigned outerCorrectors = coupling == PressureVelocityCoupling::PISO ? 1U : c.nOuterCorrectors;
        out << "PIMPLE\n{\n"
            << "    momentumPredictor yes;\n"
            << "    nOuterCorrectors " << outerCorrectors << ";\n"
            << "    nCorrectors " << c.nCorrectors << ";\n"
            << "    nNonOrthogonalCorrectors " << c.nNonOrthogonalCorrectors << ";\n"
            << "    pRefCell       " << model.pressureReferenceCell << ";\n"
            << "    pRefValue      " << number(model.pressureReferenceValue) << ";\n"
            << "}\n\n"
            << "relaxationFactors\n{\n    equations\n    {\n        \".*\" 1;\n    }\n}\n";
    }
    out << "\n// ************************************************************************* //\n";
    return out.str();
}

std::string velocityBoundary(const physics::BoundaryConditionConfiguration& patch,
                              const physics::EngineeringModelConfiguration& model)
{
    const auto condition = velocityCondition(patch);
    const auto value = vectorValue(patch.velocity);
    const auto initialValue = vectorValue(model.initialVelocity);
    std::ostringstream out;
    out << "    " << patch.name << "\n    {\n        type            " << condition << ";\n";
    if (condition == "fixedValue" || condition == "movingWallVelocity"
        || condition == "pressureInletOutletVelocity" || condition == "calculated") {
        out << "        value           uniform " << value << ";\n";
    } else if (condition == "fixedGradient") {
        out << "        gradient        uniform " << value << ";\n"
            << "        value           uniform " << initialValue << ";\n";
    } else if (condition == "inletOutlet") {
        out << "        inletValue      uniform " << value << ";\n"
            << "        value           uniform " << value << ";\n";
    } else if (condition == "freestreamVelocity" || condition == "freestream") {
        // Foundation 14 reads freestreamValue; value is not a required
        // entry for the freestream patch-field class.
        out << "        freestreamValue uniform " << value << ";\n";
    } else if (condition == "symmetryPlane" || condition == "symmetry" || condition == "slip" || condition == "noSlip"
               || condition == "zeroGradient" || condition == "wedge") {
        // These patch fields require only their type entry.
    }
    out << "    }\n";
    return out.str();
}

std::string pressureBoundary(const physics::BoundaryConditionConfiguration& patch,
                             const physics::EngineeringModelConfiguration& model)
{
    const auto condition = pressureCondition(patch);
    const auto pValue = number(patch.kinematicPressure);
    const auto pInitial = number(model.initialKinematicPressure);
    std::ostringstream out;
    out << "    " << patch.name << "\n    {\n        type            " << condition << ";\n";
    if (condition == "fixedValue" || condition == "fixedFluxPressure" || condition == "calculated") {
        out << "        value           uniform " << pValue << ";\n";
    } else if (condition == "fixedGradient") {
        out << "        gradient        uniform " << pValue << ";\n"
            << "        value           uniform " << pInitial << ";\n";
    } else if (condition == "inletOutlet") {
        out << "        inletValue      uniform " << pValue << ";\n"
            << "        value           uniform " << pValue << ";\n";
    } else if (condition == "totalPressure") {
        // Foundation 14 documents p0 as the mandatory entry. Optional field
        // names retain their defaults (U, phi, rho, psi=none, gamma=1).
        out << "        p0              uniform " << pValue << ";\n";
    } else if (condition == "symmetryPlane" || condition == "symmetry" || condition == "zeroGradient" || condition == "wedge") {
        // Constraint and zero-gradient patch fields require no value entry.
    } else if (condition == "prghPressure" || condition == "prghTotalPressure") {
        throw ThreeDCaseGenerationError(condition + " is for p_rgh and cannot be written for incompressibleFluid's kinematic p field.");
    }
    out << "    }\n";
    return out.str();
}

std::string renderVelocity(const ThreeDCaseConfiguration& c)
{
    const auto& model = c.engineeringModel;
    std::ostringstream out;
    out << foamHeader("0", "U", "volVectorField")
        << "dimensions      [0 1 -1 0 0 0 0];\n"
        << "internalField   uniform " << vectorValue(model.initialVelocity) << ";\n\n"
        << "boundaryField\n{\n";
    for (const auto& patch : model.boundaryConditions) out << velocityBoundary(patch, model) << '\n';
    out << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderPressure(const ThreeDCaseConfiguration& c)
{
    const auto& model = c.engineeringModel;
    std::ostringstream out;
    out << foamHeader("0", "p", "volScalarField")
        << "dimensions      [0 2 -2 0 0 0 0];\n"
        << "internalField   uniform " << number(model.initialKinematicPressure) << ";\n\n"
        << "boundaryField\n{\n";
    for (const auto& patch : model.boundaryConditions) out << pressureBoundary(patch, model) << '\n';
    out << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

std::string scalarPatch(const std::string& name, const std::string& type, double value)
{
    std::ostringstream out;
    out << "    " << name << "\n    {\n        type            " << type << ";\n";
    if (type != "symmetryPlane" && type != "symmetry" && type != "wedge" && type != "empty") {
        out << "        value           uniform " << number(value) << ";\n";
    }
    out << "    }\n";
    return out.str();
}

std::string renderTurbulenceField(const std::string& field,
                                  const std::string& dimensions,
                                  double internalValue,
                                  const ThreeDCaseConfiguration& c,
                                  const TurbulenceInitialValues& values)
{
    std::ostringstream out;
    out << foamHeader("0", field, "volScalarField")
        << "dimensions      " << dimensions << ";\n"
        << "internalField   uniform " << number(internalValue) << ";\n\n"
        << "boundaryField\n{\n";
    for (const auto& patch : c.engineeringModel.boundaryConditions) {
        const std::string meshType = patchMeshType(patch);
        const std::string uCondition = velocityCondition(patch);
        const double fieldValue = field == "k" ? values.k
            : field == "epsilon" ? values.epsilon
            : field == "omega" ? values.omega
            : field == "nuTilda" ? values.nuTilda : 0.0;

        if (meshType == "empty") {
            out << scalarPatch(patch.name, "empty", internalValue) << '\n';
        } else if (meshType == "symmetryPlane") {
            out << scalarPatch(patch.name, "symmetryPlane", internalValue) << '\n';
        } else if (meshType == "wedge") {
            out << scalarPatch(patch.name, "wedge", internalValue) << '\n';
        } else if (meshType == "wall" && (uCondition == "noSlip" || uCondition == "movingWallVelocity")) {
            if (field == "nuTilda") {
                out << scalarPatch(patch.name, "fixedValue", 0.0) << '\n';
                continue;
            }
            if (field == "nut" && isSpalartAllmaras(c.engineeringModel.turbulenceModel)) {
                // In the Spalart-Allmaras formulation nut is derived by the
                // model from nuTilda; it is not a k-based wall-function field.
                out << scalarPatch(patch.name, "calculated", 0.0) << '\n';
                continue;
            }
            std::string wallFunction;
            if (field == "k") wallFunction = "kqRWallFunction";
            else if (field == "epsilon") wallFunction = "epsilonWallFunction";
            else if (field == "omega") wallFunction = "omegaWallFunction";
            else if (field == "nut" && isTwoEquationRasModel(c.engineeringModel.turbulenceModel)
                     && c.engineeringModel.turbulenceWallTreatment == TurbulenceWallTreatment::ContinuousSpalding)
                wallFunction = "nutUSpaldingWallFunction";
            else wallFunction = "nutkWallFunction";
            out << scalarPatch(patch.name, wallFunction, field == "nut" ? 0.0 : internalValue) << '\n';
        } else if (meshType == "wall" && uCondition == "slip") {
            // A slip wall has no no-slip wall-function treatment. Keep the
            // turbulence scalars zero-gradient and nut explicitly calculated.
            out << scalarPatch(patch.name, field == "nut" ? "calculated" : "zeroGradient",
                               field == "nut" ? 0.0 : internalValue) << '\n';
        } else if (uCondition == "fixedValue") {
            if (field == "nut") out << scalarPatch(patch.name, "calculated", 0.0) << '\n';
            else out << scalarPatch(patch.name, "fixedValue", fieldValue) << '\n';
        } else if (uCondition == "inletOutlet" || uCondition == "freestream"
                   || uCondition == "freestreamVelocity") {
            if (field == "nut") {
                out << scalarPatch(patch.name, "calculated", 0.0) << '\n';
            } else if (uCondition == "inletOutlet") {
                std::ostringstream block;
                block << "    " << patch.name << "\n    {\n"
                      << "        type            inletOutlet;\n"
                      << "        inletValue      uniform " << number(fieldValue) << ";\n"
                      << "        value           uniform " << number(internalValue) << ";\n"
                      << "    }\n";
                out << block.str() << '\n';
            } else {
                std::ostringstream block;
                block << "    " << patch.name << "\n    {\n"
                      << "        type            freestream;\n"
                      << "        freestreamValue uniform " << number(fieldValue) << ";\n"
                      << "    }\n";
                out << block.str() << '\n';
            }
        } else {
            if (field == "nut") out << scalarPatch(patch.name, "calculated", 0.0) << '\n';
            else out << scalarPatch(patch.name, "zeroGradient", internalValue) << '\n';
        }
    }
    out << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderPatchTypeManifest(const physics::EngineeringModelConfiguration& model)
{
    std::ostringstream out;
    out << "# patchName\tpolyMeshPatchType\tengineeringBoundaryCondition\n";
    for (const auto& patch : model.boundaryConditions) {
        out << patch.name << '\t' << patchMeshType(patch) << '\t'
            << velocityCondition(patch) << "/" << pressureCondition(patch) << '\n';
    }
    return out.str();
}

std::string renderCellZoneManifest(const physics::EngineeringModelConfiguration& model)
{
    std::ostringstream out;
    out << "# cellZoneName\tphysicalTag\tcellCount\trole\tmaterial\n";
    for (const auto& zone : model.cellZones) {
        out << zone.name << '\t' << zone.physicalTag << '\t' << zone.cellCount << '\t'
            << physics::cellZoneRoleName(zone.role) << '\t' << zone.materialName << '\n';
    }
    return out.str();
}

std::string renderConversionScript()
{
    // OpenFOAM Foundation 14 rejects case working-directory paths containing
    // spaces (fileName::stripInvalid). Run every OpenFOAM/Gmsh command in a
    // temporary WSL ext4 directory, then transactionally deploy the validated
    // polyMesh back to the original case. The user's Windows/OneDrive path and
    // original MSH 4.1 source are never passed to OpenFOAM or modified.
    return R"script(#!/usr/bin/env bash
set -euo pipefail

case_root="$(pwd -P)"
mesh_file_argument="${1:-constant/geometry/source.msh}"
case "$mesh_file_argument" in
  /*|..|../*|*/../*|*/..)
    echo "CFD Workbench: source mesh argument must remain inside the case root." >&2
    exit 2
    ;;
esac

if [[ ! -s "$case_root/$mesh_file_argument" ]]; then
  echo "CFD Workbench: Gmsh mesh not found or empty: $case_root/$mesh_file_argument" >&2
  exit 2
fi
for required in "$case_root/system/cfdw-patch-types.tsv" "$case_root/system/cfdw-cell-zones.tsv"; do
  if [[ ! -s "$required" ]]; then
    echo "CFD Workbench: required M5 case manifest is missing or empty: $required" >&2
    exit 2
  fi
done
for tool in gmsh gmshToFoam foamDictionary checkMesh; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "CFD Workbench: required command '$tool' was not found in the WSL OpenFOAM environment." >&2
    exit 3
  fi
done

poly_mesh="$case_root/constant/polyMesh"
backup="$case_root/constant/polyMesh.cfdw-backup"
if [[ -e "$backup" || -L "$backup" ]]; then
  echo "CFD Workbench: stale conversion backup exists: $backup. Preserve it and inspect before retrying." >&2
  exit 4
fi
if [[ -L "$poly_mesh" || ( -e "$poly_mesh" && ! -d "$poly_mesh" ) ]]; then
  echo "CFD Workbench: constant/polyMesh must be a real directory, not a file or symbolic link." >&2
  exit 4
fi

# /tmp resides on the WSL Linux filesystem. Never execute OpenFOAM with a
# current working directory under /mnt/c when that path contains spaces.
stage_root="$(mktemp -d /tmp/cfdw-m5-convert.XXXXXX)"
stage_case="$stage_root/case"
deploy_temp="$case_root/constant/.polyMesh.cfdw-new.$$"
msh2_temp="$case_root/constant/geometry/.source_openfoam_msh22.msh2.cfdw-new.$$"
deployment_started=0
had_old_poly_mesh=0

cleanup() {
  local status=$?
  trap - EXIT
  if [[ $status -ne 0 && $deployment_started -eq 1 ]]; then
    rm -rf -- "$poly_mesh" || true
    if [[ $had_old_poly_mesh -eq 1 && -d "$backup" ]]; then
      if ! mv -- "$backup" "$poly_mesh"; then
        echo "CFD Workbench: CRITICAL: failed to restore the previous polyMesh from $backup." >&2
      fi
    fi
  fi
  rm -rf -- "$deploy_temp" "$msh2_temp" "$stage_root"
  exit "$status"
}
trap cleanup EXIT

mkdir -p -- "$stage_case/system" "$stage_case/constant/geometry"
cp -a -- "$case_root/system/." "$stage_case/system/"
cp -a -- "$case_root/constant/geometry/." "$stage_case/constant/geometry/"
if [[ "$stage_case" == *[[:space:]]* ]]; then
  echo "CFD Workbench: generated OpenFOAM staging directory unexpectedly contains whitespace: $stage_case" >&2
  exit 5
fi
echo "CFD Workbench: using OpenFOAM-safe WSL staging directory: $stage_case"
cd -- "$stage_case"

mesh_file="$mesh_file_argument"
converted_mesh="constant/geometry/source_openfoam_msh22.msh2"

rm -f -- "$converted_mesh"
gmsh "$mesh_file" -format msh2 -setnumber Mesh.Binary 0 -o "$converted_mesh" -save
if [[ ! -s "$converted_mesh" ]]; then
  echo "CFD Workbench: Gmsh did not produce an MSH 2.2 conversion." >&2
  exit 5
fi
mesh_format=$(awk '/^\$MeshFormat/{getline; print $1; exit}' "$converted_mesh")
mesh_binary=$(awk '/^\$MeshFormat/{getline; print $2; exit}' "$converted_mesh")
if [[ "$mesh_format" != "2.2" || "$mesh_binary" != "0" ]]; then
  echo "CFD Workbench: expected ASCII MSH 2.2 but got version=$mesh_format binary=$mesh_binary." >&2
  exit 6
fi
if ! grep -q '^\$PhysicalNames$' "$converted_mesh"; then
  echo "CFD Workbench: converted MSH file has no \$PhysicalNames section; refusing to lose patch/cell-zone names." >&2
  exit 7
fi

while IFS=$'\t' read -r patch_name poly_type engineering_type; do
  [[ -z "$patch_name" || "$patch_name" == \#* ]] && continue
  if ! grep -Fq "\"${patch_name}\"" "$converted_mesh"; then
    echo "CFD Workbench: physical boundary '$patch_name' was lost during MSH 2.2 export." >&2
    exit 8
  fi
done < system/cfdw-patch-types.tsv
while IFS=$'\t' read -r zone_name physical_tag cell_count role material; do
  [[ -z "$zone_name" || "$zone_name" == \#* ]] && continue
  if ! grep -Fq "\"${zone_name}\"" "$converted_mesh"; then
    echo "CFD Workbench: physical volume region '$zone_name' was lost during MSH 2.2 export." >&2
    exit 9
  fi
done < system/cfdw-cell-zones.tsv

gmshToFoam "$converted_mesh"
while IFS=$'\t' read -r patch_name poly_type engineering_type; do
  [[ -z "$patch_name" || "$patch_name" == \#* ]] && continue
  case "$poly_type" in
    patch|wall|symmetryPlane|wedge|empty) ;;
    *) echo "CFD Workbench: invalid polyPatch type for $patch_name: $poly_type" >&2; exit 10 ;;
  esac
  case "$poly_type" in
    patch) physical_type=patch ;;
    wall) physical_type=wall ;;
    symmetryPlane) physical_type=symmetry ;;
    wedge) physical_type=wedge ;;
    empty) physical_type=empty ;;
  esac

  # polyBoundaryMesh is a list. Foundation 14's foamDictionary exposes its
  # first list entry as entry0, with the named patch nested below it. A dotted
  # path such as "walls.type" creates a literal top-level keyword instead of
  # changing the actual patch; use the documented list/sub-dictionary path.
  patch_type_entry="entry0/${patch_name}/type"
  patch_physical_type_entry="entry0/${patch_name}/physicalType"
  foamDictionary -entry "$patch_type_entry" -set "$poly_type" constant/polyMesh/boundary
  foamDictionary -entry "$patch_physical_type_entry" -set "$physical_type" constant/polyMesh/boundary

  actual_poly_type=$(foamDictionary -entry "$patch_type_entry" -value constant/polyMesh/boundary)
  actual_physical_type=$(foamDictionary -entry "$patch_physical_type_entry" -value constant/polyMesh/boundary)
  actual_poly_type=$(printf '%s\n' "$actual_poly_type" | awk 'NF { value=$0 } END { gsub(/[;[:space:]]/, "", value); print value }')
  actual_physical_type=$(printf '%s\n' "$actual_physical_type" | awk 'NF { value=$0 } END { gsub(/[;[:space:]]/, "", value); print value }')
  if [[ "$actual_poly_type" != "$poly_type" || "$actual_physical_type" != "$physical_type" ]]; then
    echo "CFD Workbench: failed to apply polyPatch types for '$patch_name' (type='$actual_poly_type', physicalType='$actual_physical_type'; expected '$poly_type'/'$physical_type')." >&2
    exit 12
  fi
  echo "CFD Workbench: verified patch '$patch_name' type=$actual_poly_type physicalType=$actual_physical_type."
done < system/cfdw-patch-types.tsv

for required in points faces owner neighbour boundary cellZones; do
  if [[ ! -s "constant/polyMesh/$required" ]]; then
    echo "CFD Workbench: gmshToFoam did not create a non-empty constant/polyMesh/$required file." >&2
    exit 11
  fi
done

echo "__CFDW_CHECKMESH_BEGIN__"
if checkMesh -allTopology -allGeometry 2>&1; then
  checkmesh_status=0
else
  checkmesh_status=$?
fi
echo "__CFDW_CHECKMESH_EXIT__=${checkmesh_status}"
if [[ "$checkmesh_status" -ne 0 ]]; then
  exit "$checkmesh_status"
fi
echo "__CFDW_CHECKMESH_END__"

# Prepare complete results beside the original case, then atomically switch
# polyMesh. No original mesh is changed unless conversion and checkMesh finish.
cp -a -- constant/polyMesh "$deploy_temp"
cp -- "$converted_mesh" "$msh2_temp"
deployment_started=1
if [[ -d "$poly_mesh" ]]; then
  mv -- "$poly_mesh" "$backup"
  had_old_poly_mesh=1
fi
mv -- "$deploy_temp" "$poly_mesh"
mv -- "$msh2_temp" "$case_root/constant/geometry/source_openfoam_msh22.msh2"
rm -rf -- "$backup"
deployment_started=0

echo "CFD Workbench: validated polyMesh and staged MSH 2.2 file were committed to the original case."
echo "CFD Workbench: mesh conversion completed and checkMesh exited with status 0. Review the complete checkMesh assessment; a zero exit code does not mean every quality check passed."
)script";
}

std::string renderStandaloneCheckMeshScript()
{
    // A previously converted M5 case must also run checkMesh from a path
    // without spaces. Stage only system/ and constant/ (not result time data)
    // because checkMesh consumes the polyMesh and case dictionaries.
    return R"script(#!/usr/bin/env bash
set -euo pipefail

case_root="$(pwd -P)"
poly_mesh="$case_root/constant/polyMesh"
if [[ ! -d "$poly_mesh" || -L "$poly_mesh" ]]; then
  echo "CFD Workbench: constant/polyMesh is missing or is not a real directory." >&2
  exit 2
fi
for required in points faces owner neighbour boundary; do
  if [[ ! -s "$poly_mesh/$required" ]]; then
    echo "CFD Workbench: constant/polyMesh/$required is missing or empty." >&2
    exit 2
  fi
done
if ! command -v checkMesh >/dev/null 2>&1; then
  echo "CFD Workbench: checkMesh was not found in the WSL OpenFOAM environment." >&2
  exit 3
fi

stage_root="$(mktemp -d /tmp/cfdw-m5-checkmesh.XXXXXX)"
stage_case="$stage_root/case"
cleanup() {
  local status=$?
  trap - EXIT
  rm -rf -- "$stage_root"
  exit "$status"
}
trap cleanup EXIT
mkdir -p -- "$stage_case/system" "$stage_case/constant"
cp -a -- "$case_root/system/." "$stage_case/system/"
cp -a -- "$case_root/constant/." "$stage_case/constant/"
if [[ "$stage_case" == *[[:space:]]* ]]; then
  echo "CFD Workbench: generated checkMesh staging directory unexpectedly contains whitespace: $stage_case" >&2
  exit 4
fi
cd -- "$stage_case"
echo "CFD Workbench: running checkMesh from OpenFOAM-safe WSL staging directory: $stage_case"
echo "__CFDW_CHECKMESH_BEGIN__"
if checkMesh -allTopology -allGeometry 2>&1; then
  checkmesh_status=0
else
  checkmesh_status=$?
fi
echo "__CFDW_CHECKMESH_EXIT__=${checkmesh_status}"
if [[ "$checkmesh_status" -ne 0 ]]; then
  exit "$checkmesh_status"
fi
echo "__CFDW_CHECKMESH_END__"
)script";
}

std::string renderModelMetadata(const ThreeDCaseConfiguration& c,
                                double nu,
                                const TurbulenceInitialValues& values,
                                bool nativePolyMeshSource)
{
    const auto& model = c.engineeringModel;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "format=1\n"
        << "generator=CFDWorkbench\n"
        << "template=" << templateName(c, nativePolyMeshSource) << "\n"
        << "openfoam_family=Foundation\n"
        << "openfoam_version=14\n"
        << "case_name=" << c.caseName << "\n"
        << "mesh_signature=" << model.meshSignature << "\n"
        << "mesh_source=" << (nativePolyMeshSource ? "constant/polyMesh" : "constant/geometry/source.msh") << "\n"
        << "material_name=" << model.materialName << "\n"
        << "density_kg_m3=" << number(model.density) << "\n"
        << "dynamic_viscosity_pa_s=" << number(model.dynamicViscosity) << "\n"
        << "kinematic_viscosity_m2_s=" << number(nu) << "\n"
        << "turbulence_model=" << turbulenceModelToken(model.turbulenceModel) << "\n"
        << "time_mode=" << (c.timeMode == CaseTimeMode::Steady ? "steady" : "transient") << "\n"
        << "pressure_velocity_coupling=" << couplingName(effectiveCoupling(c)) << "\n"
        << "end_time=" << number(c.endTime) << "\n"
        << "delta_t=" << number(c.deltaT) << "\n"
        << "write_interval=" << c.writeInterval << "\n"
        << "pressure_reference_cell=" << model.pressureReferenceCell << "\n"
        << "pressure_reference_value=" << number(model.pressureReferenceValue) << "\n"
        << "initial_velocity=" << vectorValue(model.initialVelocity) << "\n"
        << "initial_kinematic_pressure=" << number(model.initialKinematicPressure) << "\n"
        << "turbulence_k=" << number(values.k) << "\n"
        << "turbulence_epsilon=" << number(values.epsilon) << "\n"
        << "turbulence_omega=" << number(values.omega) << "\n";
    return out.str();
}

std::string markerContents(const ThreeDCaseConfiguration& c, bool complete, bool nativePolyMeshSource)
{
    std::ostringstream out;
    out << "generator=CFDWorkbench\n"
        << "generatorVersion=0.8.0\n"
        << "openfoamFamily=Foundation\n"
        << "openfoamVersion=14\n"
        << "caseName=" << c.caseName << "\n"
        << "template=" << templateName(c, nativePolyMeshSource) << "\n"
        << "meshSource=" << (nativePolyMeshSource ? "OpenFOAMPolyMesh" : "Gmsh") << "\n"
        << "generationState=" << (complete ? "complete" : "incomplete") << "\n";
    return out.str();
}

std::vector<std::pair<std::filesystem::path, std::string>> renderFiles(
    const ThreeDCaseConfiguration& c, const TurbulenceInitialValues& turbulence,
    bool nativePolyMeshSource)
{
    const auto& model = c.engineeringModel;
    std::vector<std::pair<std::filesystem::path, std::string>> files = {
        {"system/controlDict", renderControlDict(c)},
        {"system/fvSchemes", renderFvSchemes(c, model)},
        {"system/fvSolution", renderFvSolution(c, model)},
        {"constant/physicalProperties", renderPhysicalProperties(model)},
        {"constant/momentumTransport", renderMomentumTransport(model)},
        {"0/U", renderVelocity(c)},
        {"0/p", renderPressure(c)},
        {"system/cfdw-patch-types.tsv", renderPatchTypeManifest(model)},
        {"system/cfdw-cell-zones.tsv", renderCellZoneManifest(model)},
        {"system/cfdw-check-mesh.sh", renderStandaloneCheckMeshScript()},
        {"system/cfdw-model.properties", renderModelMetadata(c, model.dynamicViscosity / model.density, turbulence, nativePolyMeshSource)},
    };
    if (!nativePolyMeshSource) files.emplace_back("system/cfdw-convert-gmsh-to-foam.sh", renderConversionScript());
    if (c.parallelProcessingEnabled && !c.decomposeParDictionary.empty()) {
        files.emplace_back("system/decomposeParDict", c.decomposeParDictionary);
    }
    if (isSpalartAllmaras(model.turbulenceModel)) {
        files.emplace_back("0/nuTilda", renderTurbulenceField("nuTilda", "[0 2 -1 0 0 0 0]", turbulence.nuTilda, c, turbulence));
        files.emplace_back("0/nut", renderTurbulenceField("nut", "[0 2 -1 0 0 0 0]", 0.0, c, turbulence));
    } else if (isTwoEquationRasModel(model.turbulenceModel)) {
        files.emplace_back("0/k", renderTurbulenceField("k", "[0 2 -2 0 0 0 0]", turbulence.k, c, turbulence));
        files.emplace_back("0/nut", renderTurbulenceField("nut", "[0 2 -1 0 0 0 0]", 0.0, c, turbulence));
        if (isKEpsilonFamily(model.turbulenceModel)) {
            files.emplace_back("0/epsilon", renderTurbulenceField("epsilon", "[0 2 -3 0 0 0 0]", turbulence.epsilon, c, turbulence));
        } else {
            files.emplace_back("0/omega", renderTurbulenceField("omega", "[0 0 -1 0 0 0 0]", turbulence.omega, c, turbulence));
        }
    } else if (isLesTurbulenceModel(model.turbulenceModel)) {
        files.emplace_back("0/nut", renderTurbulenceField("nut", "[0 2 -1 0 0 0 0]", 0.0, c, turbulence));
        if (isLESKEqnModel(model.turbulenceModel))
            files.emplace_back("0/k", renderTurbulenceField("k", "[0 2 -2 0 0 0 0]", turbulence.k, c, turbulence));
    }
    return files;
}

bool recognizedMarker(const std::string& text)
{
    const bool knownTemplate = text.find("template=importedMesh3D\n") != std::string::npos
        || text.find("template=importedMesh2DExtruded\n") != std::string::npos
        || text.find("template=importedOpenFoamPolyMesh3D\n") != std::string::npos;
    return text.find("generator=CFDWorkbench\n") != std::string::npos
        && text.find("openfoamFamily=Foundation\n") != std::string::npos
        && text.find("openfoamVersion=14\n") != std::string::npos
        && knownTemplate;
}

} // namespace

void ThreeDCaseGenerator::refreshConversionScript(const std::filesystem::path& caseDirectory)
{
    std::error_code error;
    const auto root = std::filesystem::absolute(caseDirectory, error).lexically_normal();
    if (error || root.empty() || root == root.root_path() || root.filename().empty()) {
        throw ThreeDCaseGenerationError("The selected M5 case directory is not a safe conversion-script target.");
    }
    if (std::filesystem::is_symlink(root) || !std::filesystem::is_directory(root)) {
        throw ThreeDCaseGenerationError("Refusing to refresh the conversion helper outside a real M5 case directory.");
    }

    const auto marker = root / markerName;
    const auto vofMarker = root / ".cfdworkbench-vof-generated";
    const auto eulerianMarker = root / ".cfdworkbench-eulerian-generated";
    const bool isM5Marker = std::filesystem::is_regular_file(marker)
        && !std::filesystem::is_symlink(marker);
    const bool isVofMarker = std::filesystem::is_regular_file(vofMarker)
        && !std::filesystem::is_symlink(vofMarker);
    const bool isEulerianMarker = std::filesystem::is_regular_file(eulerianMarker)
        && !std::filesystem::is_symlink(eulerianMarker);
    if (!isM5Marker && !isVofMarker && !isEulerianMarker) {
        throw ThreeDCaseGenerationError("The selected directory is not a recognized CFD Workbench imported-mesh case.");
    }
    const auto markerText = readText(isEulerianMarker ? eulerianMarker : (isVofMarker ? vofMarker : marker));
    if (markerText.find("meshSource=OpenFOAMPolyMesh\n") != std::string::npos)
        throw ThreeDCaseGenerationError("This case already contains a native OpenFOAM polyMesh. Gmsh conversion is not applicable; use Check Mesh or run the solver.");
    const bool validM5 = isM5Marker && recognizedMarker(markerText);
    const bool validVof = isVofMarker
        && markerText.find("template=importedMesh3DVOF\n") != std::string::npos
        && markerText.find("openfoamVersion=14\n") != std::string::npos;
    const bool validEulerian = isEulerianMarker
        && markerText.find("template=importedMesh3DEulerian\n") != std::string::npos
        && markerText.find("openfoamVersion=14\n") != std::string::npos;
    if ((!validM5 && !validVof && !validEulerian)
        || markerText.find("generationState=complete\n") == std::string::npos) {
        throw ThreeDCaseGenerationError("The selected directory is not a complete CFD Workbench Foundation 14 imported-mesh case.");
    }

    for (const auto& relativeDirectory : {
             std::filesystem::path("system"),
             std::filesystem::path("constant"),
             std::filesystem::path("constant/geometry")}) {
        const auto path = root / relativeDirectory;
        if (std::filesystem::is_symlink(path) || !std::filesystem::is_directory(path)) {
            throw ThreeDCaseGenerationError("Cannot refresh the M5 helper through a missing or symbolic-link case directory: "
                                            + relativeDirectory.string());
        }
    }

    for (const auto& relative : {
             std::filesystem::path("constant/geometry/source.msh"),
             std::filesystem::path("system/cfdw-patch-types.tsv"),
             std::filesystem::path("system/cfdw-cell-zones.tsv")}) {
        const auto path = root / relative;
        if (std::filesystem::is_symlink(path) || !std::filesystem::is_regular_file(path)
            || std::filesystem::file_size(path) == 0) {
            throw ThreeDCaseGenerationError("Cannot refresh the M5 conversion helper because a required case file is missing or unsafe: "
                                            + relative.string());
        }
    }

    const auto scriptPath = root / "system/cfdw-convert-gmsh-to-foam.sh";
    if (std::filesystem::is_symlink(scriptPath)) {
        throw ThreeDCaseGenerationError("Refusing to replace a symbolic-link M5 conversion helper: " + scriptPath.string());
    }

    // Generated conversion helpers live inside each case directory. Updating
    // the application executable does not update helpers already written to
    // older cases, because conversion launches that case-local script by
    // relative path. Refresh only this generated helper immediately before
    // conversion; do not regenerate or replace any other case file.
    writeAtomically(scriptPath, renderConversionScript());

    const auto refreshed = readText(scriptPath);
    if (refreshed.find("foamDictionary -entry \"$patch_type_entry\" -value constant/polyMesh/boundary") == std::string::npos
        || refreshed.find("foamDictionary -entry \"$patch_physical_type_entry\" -value constant/polyMesh/boundary") == std::string::npos) {
        throw ThreeDCaseGenerationError("The refreshed M5 conversion helper does not contain the required foamDictionary -value readback commands.");
    }
}

std::vector<std::string> ThreeDCaseGenerator::validateConfiguration(
    const mesh::MeshData& meshData, const ThreeDCaseConfiguration& c)
{
    std::vector<std::string> errors;
    if (!safeCaseName(c.caseName)) errors.emplace_back("Case name must be 1–64 letters, digits, '_' or '-'.");
    if (c.targetDirectory.empty()) errors.emplace_back("A target 3D case directory is required.");
    const bool nativePolyMeshSource = meshData.format == mesh::MeshFormat::OpenFoamPolyMesh;
    if (nativePolyMeshSource) {
        if (meshData.source_path.empty() || !std::filesystem::is_directory(meshData.source_path))
            errors.emplace_back("The imported OpenFOAM mesh has no accessible constant/polyMesh source directory.");
    } else {
        if (c.sourceMeshPath.empty()) errors.emplace_back("A source Gmsh MSH file is required.");
        else if (!std::filesystem::is_regular_file(c.sourceMeshPath) || std::filesystem::file_size(c.sourceMeshPath) == 0)
            errors.emplace_back("The source Gmsh file must exist and be non-empty.");
        if (meshData.format != mesh::MeshFormat::Gmsh22 && meshData.format != mesh::MeshFormat::Gmsh41)
            errors.emplace_back("Unsupported mesh source. Import Gmsh MSH 2.2/4.1 or an ASCII OpenFOAM constant/polyMesh directory.");
    }
    if (meshData.topological_dimension != 3) errors.emplace_back("The unified 3D case generator requires a prepared 3D volume mesh. Extrude 2D Gmsh meshes in the mesh-preparation stage first.");
    if (c.timeMode != CaseTimeMode::Steady && c.timeMode != CaseTimeMode::Transient)
        errors.emplace_back("Unsupported steady/transient simulation mode.");
    const auto coupling = effectiveCoupling(c);
    if (coupling != PressureVelocityCoupling::SIMPLE && coupling != PressureVelocityCoupling::PISO
        && coupling != PressureVelocityCoupling::PIMPLE)
        errors.emplace_back("Unsupported pressure-velocity coupling selection.");
    if (c.timeMode == CaseTimeMode::Steady && coupling != PressureVelocityCoupling::SIMPLE)
        errors.emplace_back("Foundation 14 incompressibleFluid steady cases require SIMPLE coupling.");
    if (c.timeMode == CaseTimeMode::Transient && coupling == PressureVelocityCoupling::SIMPLE)
        errors.emplace_back("Transient incompressibleFluid cases require PISO-style or PIMPLE coupling.");
    if (!finitePositive(c.endTime)) errors.emplace_back("End time / steady iteration limit must be finite and greater than zero.");
    if (!finitePositive(c.deltaT)) errors.emplace_back("Time step deltaT must be finite and greater than zero.");
    if (c.writeInterval == 0 || c.writeInterval > 100000000U || !finitePositive(c.writeIntervalValue)) errors.emplace_back("controlDict writeInterval must be positive and finite.");
    if (c.nCorrectors == 0 || c.nCorrectors > 100U) errors.emplace_back("Transient pressure corrector count must be between 1 and 100.");
    if (c.nOuterCorrectors == 0 || c.nOuterCorrectors > 100U) errors.emplace_back("PIMPLE outer corrector count must be between 1 and 100.");
    if (c.nNonOrthogonalCorrectors > 20U) errors.emplace_back("Non-orthogonal corrector count must be between 0 and 20.");
    const auto safeWord = [](const std::string& value) {
        return !value.empty() && std::all_of(value.begin(), value.end(), [](unsigned char ch) {
            return std::isalnum(ch) || ch == '_';
        });
    };
    for (const auto& setting : {std::pair<const std::string*, const char*>{&c.startFrom, "controlDict startFrom"},
                                {&c.stopAt, "controlDict stopAt"}, {&c.writeControl, "controlDict writeControl"},
                                {&c.writeFormat, "controlDict writeFormat"}, {&c.timeFormat, "controlDict timeFormat"},
                                {&c.pSolver, "fvSolution p solver"}, {&c.pSmoother, "fvSolution p smoother"},
                                {&c.uSolver, "fvSolution U solver"}, {&c.uSmoother, "fvSolution U smoother"}}) {
        if (!safeWord(*setting.first)) errors.emplace_back(std::string(setting.second) + " must be a native OpenFOAM word.");
    }
    if (!finitePositive(c.startTime + 1.0e-300) || c.startTime < 0.0 || !finitePositive(c.maxCo))
        errors.emplace_back("controlDict startTime and maxCo must be finite and valid.");
    if (c.startFrom != "firstTime" && c.startFrom != "startTime" && c.startFrom != "latestTime")
        errors.emplace_back("controlDict startFrom must be firstTime, startTime or latestTime.");
    if (c.stopAt != "endTime" && c.stopAt != "noWriteNow" && c.stopAt != "writeNow" && c.stopAt != "nextWrite")
        errors.emplace_back("controlDict stopAt must be endTime, noWriteNow or writeNow.");
    if (c.writeControl != "timeStep" && c.writeControl != "runTime" && c.writeControl != "adjustableRunTime"
        && c.writeControl != "cpuTime" && c.writeControl != "clockTime")
        errors.emplace_back("controlDict writeControl is not a supported native writeControl value.");
    if (c.writeFormat != "ascii" && c.writeFormat != "binary")
        errors.emplace_back("controlDict writeFormat must be ascii or binary.");
    if (c.parallelProcessingEnabled) {
        const bool hasSubdomainCount = c.decomposeParDictionary.find("numberOfSubdomains") != std::string::npos;
        const bool hasMethod = c.decomposeParDictionary.find("method") != std::string::npos;
        if (c.decomposeParDictionary.empty() || c.decomposeParDictionary.size() > 65536U
            || !hasSubdomainCount || !hasMethod) {
            errors.emplace_back("Enabled parallel processing requires a native decomposeParDict with numberOfSubdomains and method entries (maximum 64 KiB).");
        }
    }
    if (c.timeFormat != "fixed" && c.timeFormat != "scientific" && c.timeFormat != "general")
        errors.emplace_back("controlDict timeFormat must be fixed, scientific or general.");
    if (c.writePrecision < 1U || c.writePrecision > 16U || c.timePrecision < 1U || c.timePrecision > 16U)
        errors.emplace_back("controlDict writePrecision/timePrecision must be between 1 and 16.");
    const auto validTol = [](double value) { return std::isfinite(value) && value > 0.0; };
    if (!validTol(c.pTolerance) || !validTol(c.pFinalTolerance) || !validTol(c.uTolerance) || !validTol(c.uFinalTolerance)
        || !validTol(c.pResidualControl) || !validTol(c.uResidualControl))
        errors.emplace_back("fvSolution tolerance and residualControl values must be positive and finite.");
    if (c.pMaxIter == 0U || c.uMaxIter == 0U || !std::isfinite(c.pRelTol) || c.pRelTol < 0.0
        || !std::isfinite(c.uRelTol) || c.uRelTol < 0.0 || !std::isfinite(c.pFinalRelTol) || c.pFinalRelTol < 0.0
        || !std::isfinite(c.uFinalRelTol) || c.uFinalRelTol < 0.0)
        errors.emplace_back("fvSolution maxIter/relTol settings are invalid.");
    if (!std::isfinite(c.pRelaxation) || c.pRelaxation <= 0.0 || c.pRelaxation > 1.0
        || !std::isfinite(c.uRelaxation) || c.uRelaxation <= 0.0 || c.uRelaxation > 1.0)
        errors.emplace_back("fvSolution relaxation factors must be in (0,1].");
    const auto validScheme = [](const std::string& value) {
        static const std::regex safeScheme(R"(^[A-Za-z0-9_().<>/ +*=-]+$)");
        return value.empty() || std::regex_match(value, safeScheme);
    };
    for (const auto* selection : {&c.ddtScheme, &c.d2dt2Scheme, &c.gradientScheme, &c.convectionScheme,
                                  &c.turbulenceConvectionScheme, &c.laplacianScheme,
                                  &c.interpolationScheme, &c.surfaceNormalGradientScheme,
                                  &c.wallDistanceMethod}) {
        if (!validScheme(*selection)) {
            errors.emplace_back("Finite-volume scheme entries must be a single safe Foundation 14 scheme expression.");
            break;
        }
    }
    if (!c.d2dt2Scheme.empty() && c.d2dt2Scheme != "Euler")
        errors.emplace_back("Foundation 14 supports only Euler for d2dt2Schemes/default.");
    if (!c.wallDistanceMethod.empty()
        && c.wallDistanceMethod != "meshWave" && c.wallDistanceMethod != "Poisson"
        && c.wallDistanceMethod != "advectionDiffusion") {
        errors.emplace_back("wallDist method must be meshWave, Poisson or advectionDiffusion.");
    }
    const bool transientDdt = c.ddtScheme == "Euler" || c.ddtScheme == "backward"
        || c.ddtScheme.rfind("CrankNicolson", 0) == 0;
    const bool steadyDdt = c.ddtScheme == "steadyState" || c.ddtScheme == "localEuler";
    if (c.timeMode == CaseTimeMode::Steady && transientDdt)
        errors.emplace_back("A steady SIMPLE case cannot use Euler, backward or CrankNicolson. Select Transient PIMPLE or use steadyState/localEuler.");
    if (c.timeMode == CaseTimeMode::Transient && steadyDdt)
        errors.emplace_back("A transient PIMPLE case cannot use steadyState/localEuler. Select Euler, backward or CrankNicolson.");

    if (meshData.cell_count == 0) errors.emplace_back("The imported mesh contains no 3D volume cells.");
    if (c.extrudedTwoDimensional) {
        const auto empty = std::count_if(c.engineeringModel.boundaryConditions.begin(), c.engineeringModel.boundaryConditions.end(),
            [](const auto& patch) { return patch.name == "frontAndBack" && patch.meshPatchType == "empty"
                && patch.velocityCondition == "empty" && patch.pressureCondition == "empty"; });
        if (empty != 1) errors.emplace_back("An extruded 2D case requires exactly one frontAndBack patch with empty mesh, U and p types.");
    } else if (!nativePolyMeshSource) {
        const auto empty = std::count_if(c.engineeringModel.boundaryConditions.begin(), c.engineeringModel.boundaryConditions.end(),
            [](const auto& patch) { return patch.meshPatchType == "empty" || patch.velocityCondition == "empty" || patch.pressureCondition == "empty"; });
        if (empty != 0) errors.emplace_back("A true 3D Gmsh case cannot contain empty/frontAndBack patches.");
    }
    // Gmsh requires physical groups because gmshToFoam needs to reconstruct
    // patch/cell-zone identity. A native polyMesh already has its patch table,
    // so it must not be revalidated as if it were an MSH file.
    if (!nativePolyMeshSource) for (const auto& element : meshData.elements) {
        if (element.dimension == 2 || element.dimension == 3) {
            const std::size_t tagCount = !element.physical_tags.empty()
                ? element.physical_tags.size() : (element.physical_tag > 0 ? 1U : 0U);
            if (tagCount != 1) {
                errors.emplace_back("Each boundary surface and volume cell must have exactly one physical group. MSH 2.2/gmshToFoam uses the first physical tag; ambiguous memberships are rejected to prevent silent group loss.");
                break;
            }
        }
        if (element.dimension == 2 && element.gmsh_type != 2 && element.gmsh_type != 3) {
            errors.emplace_back("Foundation 14 gmshToFoam requires linear triangle (Gmsh type 2) or quadrilateral (type 3) boundary elements; found Gmsh element type " + std::to_string(element.gmsh_type) + ". Re-mesh with first-order elements.");
            break;
        }
        if (element.dimension == 3 && element.gmsh_type != 4 && element.gmsh_type != 5
            && element.gmsh_type != 6 && element.gmsh_type != 7) {
            errors.emplace_back("Foundation 14 gmshToFoam supports linear tetrahedron (type 4), hexahedron (5), prism (6) and pyramid (7) volume cells; found Gmsh element type " + std::to_string(element.gmsh_type) + ". Re-mesh with first-order elements.");
            break;
        }
    }

    if (isEulerianOnlyTurbulenceModel(c.engineeringModel.turbulenceModel))
        errors.emplace_back("This single-phase/VOF case path cannot use a turbulence model registered only for multiphaseEuler.");
    const auto modelErrors = physics::validateEngineeringModelConfiguration(
        meshData, c.engineeringModel, c.extrudedTwoDimensional);
    errors.insert(errors.end(), modelErrors.begin(), modelErrors.end());

    std::set<std::string> patchNames;
    for (const auto& patch : c.engineeringModel.boundaryConditions) {
        if (!validFoamWord(patch.name)) errors.emplace_back("Boundary patch name is not a valid OpenFOAM word: " + patch.name);
        if (!patchNames.insert(patch.name).second) errors.emplace_back("Duplicate patch name: " + patch.name);
    }
    std::set<std::string> zoneNames;
    for (const auto& zone : c.engineeringModel.cellZones) {
        if (!validFoamWord(zone.name)) errors.emplace_back("Cell-zone name is not a valid OpenFOAM word: " + zone.name);
        if (!zoneNames.insert(zone.name).second) errors.emplace_back("Duplicate cell-zone name: " + zone.name);
    }
    if (c.engineeringModel.turbulenceModel != TurbulenceModel::Laminar) {
        bool hasWall = false;
        for (const auto& patch : c.engineeringModel.boundaryConditions) {
            hasWall = hasWall || patch.type == physics::BoundaryConditionType::NoSlipWall;
        }
        if (!hasWall) errors.emplace_back("RANS cases require at least one no-slip wall patch so wall-function fields can be defined consistently.");
    }
    if (meshData.source_path.empty()) {
        errors.emplace_back("The imported mesh has no source path; re-import the mesh before case generation.");
    } else if (!nativePolyMeshSource
        && std::filesystem::absolute(meshData.source_path).lexically_normal()
           != std::filesystem::absolute(c.sourceMeshPath).lexically_normal()) {
        // The Gmsh reader result and the file handed to the generator must
        // identify the same source, preventing stale GUI mesh state.
        errors.emplace_back("The selected Gmsh file does not match the currently loaded mesh source path.");
    } else {
        try {
            // Re-parse the source immediately before generation. This catches
            // a mesh edited on disk after the user configured its patches.
            const auto diskMesh = nativePolyMeshSource
                ? mesh::readOpenFoamPolyMesh(meshData.source_path)
                : mesh::readGmsh(c.sourceMeshPath);
            if (physics::meshModelSignature(diskMesh.mesh) != c.engineeringModel.meshSignature) {
                errors.emplace_back("The source mesh has changed since physics was configured. Re-import the mesh and reapply physics before generating a case.");
            }
        } catch (const std::exception& error) {
            errors.emplace_back(std::string("Cannot re-validate the source mesh: ") + error.what());
        }
    }
    return errors;
}

ThreeDCaseGenerationResult ThreeDCaseGenerator::generate(
    const mesh::MeshData& meshData, const ThreeDCaseConfiguration& c) const
{
    const auto issues = validateConfiguration(meshData, c);
    if (!issues.empty()) {
        std::ostringstream message;
        message << "3D OpenFOAM case configuration is invalid:";
        for (const auto& issue : issues) message << "\n - " << issue;
        throw ThreeDCaseGenerationError(message.str());
    }

    const auto& model = c.engineeringModel;
    const bool nativePolyMeshSource = meshData.format == mesh::MeshFormat::OpenFoamPolyMesh;
    const double nu = model.dynamicViscosity / model.density;
    double maximumInletSpeed = 0.0;
    for (const auto& patch : model.boundaryConditions) {
        if (patch.type == physics::BoundaryConditionType::VelocityInlet) {
            const double speed = std::sqrt(patch.velocity[0] * patch.velocity[0]
                + patch.velocity[1] * patch.velocity[1] + patch.velocity[2] * patch.velocity[2]);
            maximumInletSpeed = std::max(maximumInletSpeed, speed);
        }
    }
    TurbulenceInitialValues turbulence;
    if (requiresTurbulenceIntensityInitialization(model.turbulenceModel)) {
        turbulence = PhysicsConfigurationService::calculateTurbulenceValues(
            maximumInletSpeed, model.turbulenceIntensity, model.turbulenceLengthScale);
    }
    if (isSpalartAllmaras(model.turbulenceModel))
        turbulence.nuTilda = 3.0 * nu;

    std::error_code error;
    const auto target = std::filesystem::absolute(c.targetDirectory, error).lexically_normal();
    if (error || target.empty() || target == target.root_path() || target.filename().empty()) {
        throw ThreeDCaseGenerationError("The target directory is not a safe 3D case directory.");
    }
    const auto parent = target.parent_path();
    if (parent.empty()) throw ThreeDCaseGenerationError("The target case must have a parent directory.");
    std::filesystem::create_directories(parent, error);
    if (error) throw ThreeDCaseGenerationError("Cannot create case parent directory: " + error.message());
    if (std::filesystem::is_symlink(target)) {
        throw ThreeDCaseGenerationError("Refusing to generate a case through a symbolic-link target directory.");
    }

    const bool targetExists = std::filesystem::exists(target);
    if (targetExists && !std::filesystem::is_directory(target)) {
        throw ThreeDCaseGenerationError("The selected case target exists but is not a directory.");
    }
    if (targetExists) {
        const auto marker = target / markerName;
        if (std::filesystem::exists(marker)) {
            if (std::filesystem::is_symlink(marker) || !std::filesystem::is_regular_file(marker)
                || !recognizedMarker(readText(marker))
                || readText(marker).find("generationState=complete\n") == std::string::npos) {
                throw ThreeDCaseGenerationError("The target is not a complete, recognized CFD Workbench imported-mesh 3D Foundation 14 case. The existing case was not modified.");
            }
        } else if (!std::filesystem::is_empty(target)) {
            throw ThreeDCaseGenerationError("Target directory is not empty and is not an existing CFD Workbench M5 case. The existing directory was not modified.");
        }
    }

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto stage = std::filesystem::path(target.string() + ".cfdw-stage-" + std::to_string(stamp));
    const auto backup = std::filesystem::path(target.string() + ".cfdw-backup-" + std::to_string(stamp));
    if (std::filesystem::exists(stage) || std::filesystem::exists(backup)) {
        throw ThreeDCaseGenerationError("A temporary case-generation path already exists; choose another target directory.");
    }

    std::vector<std::filesystem::path> written;
    try {
        std::vector<std::filesystem::path> directories = {
            "0", "constant", "system", "system/functions"};
        directories.emplace_back(nativePolyMeshSource ? "constant/polyMesh" : "constant/geometry");
        for (const auto& relative : directories) {
            std::filesystem::create_directories(stage / relative, error);
            if (error) throw ThreeDCaseGenerationError("Cannot create staged case subdirectory: " + error.message());
        }

        writeAtomically(stage / markerName, markerContents(c, false, nativePolyMeshSource));
        if (nativePolyMeshSource) {
            copyPolyMeshDirectory(meshData.source_path, stage / "constant/polyMesh");
            written.emplace_back("constant/polyMesh");
        } else {
            copyAtomically(c.sourceMeshPath, stage / "constant/geometry/source.msh");
            written.emplace_back("constant/geometry/source.msh");
        }
        for (const auto& file : renderFiles(c, turbulence, nativePolyMeshSource)) {
            writeAtomically(stage / file.first, file.second);
            written.push_back(file.first);
        }
        writeAtomically(stage / markerName, markerContents(c, true, nativePolyMeshSource));
        written.emplace_back(markerName);

        if (targetExists) {
            const bool meshSourceUnchanged = nativePolyMeshSource
                ? sameDirectoryContents(target / "constant/polyMesh", stage / "constant/polyMesh")
                : sameFileContents(target / "constant/geometry/source.msh", stage / "constant/geometry/source.msh");
            const bool patchContractUnchanged = sameFileContents(
                target / "system/cfdw-patch-types.tsv", stage / "system/cfdw-patch-types.tsv");
            const bool cellZoneContractUnchanged = sameFileContents(
                target / "system/cfdw-cell-zones.tsv", stage / "system/cfdw-cell-zones.tsv");
            const bool preserveMeshOutputs = meshSourceUnchanged
                && patchContractUnchanged && cellZoneContractUnchanged;
            mergePreservedCaseEntries(target, stage, preserveMeshOutputs);
        }

        const auto generatedIssues = validateGeneratedCase(stage);
        if (!generatedIssues.empty()) {
            std::ostringstream message;
            message << "Staged 3D case failed structural validation:";
            for (const auto& issue : generatedIssues) message << "\n - " << issue;
            throw ThreeDCaseGenerationError(message.str());
        }

        bool targetBackedUp = false;
        if (targetExists) {
            std::filesystem::rename(target, backup, error);
            if (error) throw ThreeDCaseGenerationError("Cannot preserve the previous case before commit: " + error.message());
            targetBackedUp = true;
        }
        std::filesystem::rename(stage, target, error);
        if (error) {
            if (targetBackedUp) {
                std::error_code restoreError;
                std::filesystem::rename(backup, target, restoreError);
            }
            throw ThreeDCaseGenerationError("Cannot commit the staged 3D case: " + error.message());
        }
        const auto committedIssues = validateGeneratedCase(target);
        if (!committedIssues.empty()) {
            std::error_code removeError;
            std::filesystem::remove_all(target, removeError);
            if (targetBackedUp) {
                std::error_code restoreError;
                std::filesystem::rename(backup, target, restoreError);
            }
            std::ostringstream message;
            message << "Committed 3D case failed final validation:";
            for (const auto& issue : committedIssues) message << "\n - " << issue;
            throw ThreeDCaseGenerationError(message.str());
        }
        if (targetBackedUp) {
            std::filesystem::remove_all(backup, error);
            if (error) {
                // The replacement is complete and validated. A leftover backup
                // is safe to report, but must not invalidate the generated case.
                error.clear();
            }
        }
    } catch (...) {
        std::error_code cleanupError;
        std::filesystem::remove_all(stage, cleanupError);
        throw;
    }

    return {target, std::move(written), nu, turbulence};
}

std::vector<std::string> ThreeDCaseGenerator::validateGeneratedCase(
    const std::filesystem::path& caseDirectory)
{
    std::vector<std::string> errors;
    const auto root = std::filesystem::absolute(caseDirectory).lexically_normal();
    const auto marker = root / markerName;
    if (!std::filesystem::is_regular_file(marker) || !recognizedMarker(readText(marker))) {
        errors.emplace_back("The directory is not marked as a CFD Workbench imported-mesh 3D case.");
        return errors;
    }
    const auto markerText = readText(marker);
    if (markerText.find("generationState=complete\n") == std::string::npos) errors.emplace_back("The case generation marker does not indicate complete generation.");

    const bool nativePolyMeshSource = markerText.find("meshSource=OpenFOAMPolyMesh\n") != std::string::npos;
    std::vector<std::filesystem::path> required = {
        "constant/physicalProperties", "constant/momentumTransport",
        "system/controlDict", "system/fvSchemes", "system/fvSolution",
        "system/cfdw-patch-types.tsv", "system/cfdw-cell-zones.tsv",
        "system/cfdw-check-mesh.sh", "system/cfdw-model.properties", "0/U", "0/p"
    };
    if (nativePolyMeshSource) {
        for (const char* name : {"points", "faces", "owner", "neighbour", "boundary"})
            required.emplace_back(std::filesystem::path("constant/polyMesh") / name);
    } else {
        required.emplace_back("constant/geometry/source.msh");
        required.emplace_back("system/cfdw-convert-gmsh-to-foam.sh");
    }
    const auto model = readText(root / "system/cfdw-model.properties");
    if (model.find("turbulence_model=laminar\n") == std::string::npos) {
        required.emplace_back("0/nut");
        if (model.find("turbulence_model=SpalartAllmaras\n") != std::string::npos) {
            required.emplace_back("0/nuTilda");
        } else if (model.find("turbulence_model=kEpsilon\n") != std::string::npos
                   || model.find("turbulence_model=RNGkEpsilon\n") != std::string::npos
                   || model.find("turbulence_model=realizableKE\n") != std::string::npos) {
            required.emplace_back("0/k"); required.emplace_back("0/epsilon");
        } else if (model.find("turbulence_model=kOmegaSST\n") != std::string::npos
                   || model.find("turbulence_model=kOmega\n") != std::string::npos
                   || model.find("turbulence_model=kOmega2006\n") != std::string::npos
                   || model.find("turbulence_model=kOmegaSSTSAS\n") != std::string::npos) {
            required.emplace_back("0/k"); required.emplace_back("0/omega");
        } else if (model.find("turbulence_model=kEqn\n") != std::string::npos
                   || model.find("turbulence_model=dynamicKEqn\n") != std::string::npos) {
            required.emplace_back("0/k");
        } else if (model.find("turbulence_model=Smagorinsky\n") == std::string::npos
                   && model.find("turbulence_model=WALE\n") == std::string::npos) {
            errors.emplace_back("The saved M5 model metadata contains an unsupported turbulence model.");
        }
    }
    for (const auto& relative : required) {
        const auto path = root / relative;
        if (std::filesystem::is_symlink(path)) errors.emplace_back("Generated case contains a symbolic-link file: " + relative.string());
        else if (!std::filesystem::is_regular_file(path) || std::filesystem::file_size(path) == 0)
            errors.emplace_back("Required generated file is missing or empty: " + relative.string());
    }
    for (const auto& relative : {std::filesystem::path("0/U"), std::filesystem::path("0/p"),
                                 std::filesystem::path("system/controlDict"), std::filesystem::path("system/fvSchemes"),
                                 std::filesystem::path("system/fvSolution"), std::filesystem::path("constant/physicalProperties"),
                                 std::filesystem::path("constant/momentumTransport")}) {
        const auto text = readText(root / relative);
        if (!text.empty() && !hasBalancedDelimiters(text)) errors.emplace_back("OpenFOAM dictionary delimiters are unbalanced: " + relative.string());
    }
    const auto control = readText(root / "system/controlDict");
    if (control.find("application") != std::string::npos)
        errors.emplace_back("Foundation 14 selects the modular solver through the solver entry; do not write a legacy application key into this controlDict.");
    if (control.find("solver          incompressibleFluid;") == std::string::npos)
        errors.emplace_back("controlDict does not select the Foundation 14 incompressibleFluid module.");
    const auto properties = readText(root / "constant/physicalProperties");
    if (properties.find("viscosityModel  constant;") == std::string::npos
        || !std::regex_search(properties, std::regex("\\bnu\\s+[-+0-9.eE]+\\s*;"))
        || !std::regex_search(properties, std::regex("(^|\\n)[\\t ]*rho[\\t ]+[-+0-9.eE]+[\\t ]*;"))) {
        errors.emplace_back("physicalProperties must use the Foundation 14 constant viscosityModel and contain native kinematic nu and density rho entries.");
    }
    const auto modelMetadata = readText(root / "system/cfdw-model.properties");
    const auto momentum = readText(root / "constant/momentumTransport");
    if (modelMetadata.find("turbulence_model=laminar\n") != std::string::npos) {
        if (momentum.find("simulationType  laminar;") == std::string::npos) {
            errors.emplace_back("Laminar cases must select simulationType laminar in momentumTransport.");
        }
    } else if (modelMetadata.find("turbulence_model=Smagorinsky\n") != std::string::npos
               || modelMetadata.find("turbulence_model=WALE\n") != std::string::npos
               || modelMetadata.find("turbulence_model=kEqn\n") != std::string::npos
               || modelMetadata.find("turbulence_model=dynamicKEqn\n") != std::string::npos) {
        if (momentum.find("simulationType  LES;") == std::string::npos
            || momentum.find("\nLES\n{") == std::string::npos
            || momentum.find("model           ") == std::string::npos
            || momentum.find("turbulence      on;") == std::string::npos
            || momentum.find("delta           cubeRootVol;") == std::string::npos) {
            errors.emplace_back("LES cases must select the requested LES model, enable turbulence and select a Foundation 14 delta model.");
        }
    } else if (momentum.find("simulationType  RAS;") == std::string::npos
               || momentum.find("\nRAS\n{") == std::string::npos
               || momentum.find("model           ") == std::string::npos
               || momentum.find("turbulence      on;") == std::string::npos
               || momentum.find("viscosityModel  Newtonian;") == std::string::npos) {
        errors.emplace_back("RAS cases must select the requested RAS model, enable turbulence and declare the Foundation 14 Newtonian momentum-transport model.");
    }
    const auto schemes = readText(root / "system/fvSchemes");
    static const std::regex ddtEntry(R"(ddtSchemes\s*\{[^}]*\bdefault\s+([^;]+);[^}]*\})");
    static const std::regex d2dt2Entry(R"(d2dt2Schemes\s*\{[^}]*\bdefault\s+([^;]+);[^}]*\})");
    std::smatch ddtMatch;
    const bool hasDdt = std::regex_search(schemes, ddtMatch, ddtEntry);
    const std::string selectedDdt = hasDdt ? ddtMatch[1].str() : std::string{};
    const bool steady = selectedDdt == "steadyState" || selectedDdt == "localEuler";
    const bool transient = selectedDdt == "Euler" || selectedDdt == "backward"
        || selectedDdt.rfind("CrankNicolson", 0) == 0;
    const bool supportedTime = steady || transient;
    if (!supportedTime) errors.emplace_back("fvSchemes must select a supported Foundation 14 ddt scheme (steadyState, Euler, backward, CrankNicolson or localEuler).");
    std::smatch d2dt2Match;
    if (!std::regex_search(schemes, d2dt2Match, d2dt2Entry) || d2dt2Match[1].str() != "Euler")
        errors.emplace_back("fvSchemes must contain d2dt2Schemes/default Euler for OpenFOAM Foundation 14.");
    const auto solution = readText(root / "system/fvSolution");
    if (steady && solution.find("SIMPLE") == std::string::npos) errors.emplace_back("A steadyState case must contain the steady SIMPLE solution controls.");
    if (steady && solution.find("PIMPLE") != std::string::npos) errors.emplace_back("A steadyState case must not also contain the transient PIMPLE block.");
    if (transient && solution.find("PIMPLE") == std::string::npos) errors.emplace_back("A transient case must contain PIMPLE solution controls.");
    if (transient && solution.find("SIMPLE") != std::string::npos) errors.emplace_back("A transient case must not contain the steady SIMPLE block.");
    const auto velocity = readText(root / "0/U");
    const auto pressure = readText(root / "0/p");
    const bool extruded2D = readText(marker).find("template=importedMesh2DExtruded\n") != std::string::npos;
    if (extruded2D) {
        if (velocity.find("frontAndBack") == std::string::npos || pressure.find("frontAndBack") == std::string::npos
            || velocity.find("frontAndBack\n    {\n        type            empty;") == std::string::npos
            || pressure.find("frontAndBack\n    {\n        type            empty;") == std::string::npos) {
            errors.emplace_back("An extruded 2D case must apply empty to frontAndBack in both U and p field files.");
        }
    } else if (!nativePolyMeshSource && (velocity.find("frontAndBack") != std::string::npos || pressure.find("frontAndBack") != std::string::npos
        || velocity.find("type            empty;") != std::string::npos || pressure.find("type            empty;") != std::string::npos)) {
        errors.emplace_back("A true 3D imported-mesh case must not contain 2D empty/frontAndBack boundary conditions.");
    }
    const auto patchMap = readText(root / "system/cfdw-patch-types.tsv");
    if (patchMap.find("patchName") == std::string::npos) errors.emplace_back("The boundary patch-type manifest is malformed.");
    else {
        std::istringstream rows(patchMap);
        std::string line;
        std::size_t patchRows = 0;
        while (std::getline(rows, line)) {
            if (line.empty() || line.front() == '#') continue;
            const auto firstTab = line.find('\t');
            const auto secondTab = firstTab == std::string::npos ? firstTab : line.find('\t', firstTab + 1);
            if (firstTab == std::string::npos || secondTab == std::string::npos) {
                errors.emplace_back("The boundary patch-type manifest contains a malformed row.");
                continue;
            }
            const auto name = line.substr(0, firstTab);
            const auto type = line.substr(firstTab + 1, secondTab - firstTab - 1);
            if (type != "patch" && type != "wall" && type != "symmetryPlane" && type != "wedge"
                && !(extruded2D && name == "frontAndBack" && type == "empty")
                && !(nativePolyMeshSource && type == "empty"))
                errors.emplace_back("The patch manifest contains an unsupported polyPatch type for '" + name + "'.");
            if (velocity.find("    " + name + "\n") == std::string::npos || pressure.find("    " + name + "\n") == std::string::npos) {
                errors.emplace_back("Boundary patch '" + name + "' is not present in both initial U and p fields.");
            }
            ++patchRows;
        }
        if (patchRows == 0) errors.emplace_back("The boundary patch-type manifest contains no patch assignments.");
        if (extruded2D && patchMap.find("frontAndBack\tempty\t") == std::string::npos)
            errors.emplace_back("The 2D extrusion patch manifest must declare frontAndBack as an empty polyPatch.");
    }
    const auto zoneMap = readText(root / "system/cfdw-cell-zones.tsv");
    if (zoneMap.find("cellZoneName") == std::string::npos) errors.emplace_back("The cell-zone manifest is malformed.");
    const auto conversion = nativePolyMeshSource ? std::string{} : readText(root / "system/cfdw-convert-gmsh-to-foam.sh");
    if (!nativePolyMeshSource && (conversion.find("-format msh2 -setnumber Mesh.Binary 0 -o \"$converted_mesh\" -save") == std::string::npos
        || conversion.find("-setnumber Mesh.Binary 0") == std::string::npos
        || conversion.find("gmshToFoam \"$converted_mesh\"") == std::string::npos
        || conversion.find("foamDictionary") == std::string::npos
        || conversion.find("checkMesh -allTopology -allGeometry") == std::string::npos
        || conversion.find("mktemp -d /tmp/cfdw-m5-convert.XXXXXX") == std::string::npos
        || conversion.find("cd -- \"$stage_case\"") == std::string::npos
        || conversion.find("deployment_started=1") == std::string::npos)) {
        errors.emplace_back("The conversion helper must stage under a space-free WSL /tmp path, convert ASCII MSH 2.2, map patch types, run Foundation 14 gmshToFoam/checkMesh and transactionally deploy the validated polyMesh.");
    }
    const auto checkMeshHelper = readText(root / "system/cfdw-check-mesh.sh");
    if (checkMeshHelper.find("mktemp -d /tmp/cfdw-m5-checkmesh.XXXXXX") == std::string::npos
        || checkMeshHelper.find("checkMesh -allTopology -allGeometry") == std::string::npos
        || checkMeshHelper.find("__CFDW_CHECKMESH_BEGIN__") == std::string::npos
        || checkMeshHelper.find("__CFDW_CHECKMESH_END__") == std::string::npos) {
        errors.emplace_back("The standalone M5 checkMesh helper must stage an already-converted case under a space-free WSL /tmp path and delimit its assessment output.");
    }
    if (!nativePolyMeshSource) {
        const auto originalMesh = readText(root / "constant/geometry/source.msh");
        if (originalMesh.find("$MeshFormat") == std::string::npos) errors.emplace_back("The preserved source mesh is not a recognizable Gmsh file.");
    } else {
        try {
            (void)mesh::readOpenFoamPolyMesh(root / "constant/polyMesh");
        } catch (const std::exception& error) {
            errors.emplace_back(std::string("Generated native polyMesh failed parser validation: ") + error.what());
        }
    }
    return errors;
}

std::vector<std::string> ThreeDCaseGenerator::validateConvertedMesh(
    const std::filesystem::path& caseDirectory,
    const physics::EngineeringModelConfiguration& model,
    bool allowGeneratedEmptyFrontAndBack,
    bool requirePhysicalCellZones)
{
    std::vector<std::string> errors;
    const auto boundaryDirectory = caseDirectory / "constant/polyMesh";
    if (!std::filesystem::is_directory(boundaryDirectory)) {
        errors.emplace_back("The selected case does not contain constant/polyMesh. Complete the selected mesh-generation workflow (ShipMesher/snappyHexMesh or Gmsh conversion) first.");
        return errors;
    }
    try {
        const auto loaded = mesh::readOpenFoamPolyMesh(boundaryDirectory);
        std::map<std::string, mesh::BoundaryPatch> actual;
        for (const auto& patch : loaded.mesh.boundary_patches) actual[patch.name] = patch;
        for (const auto& expected : model.boundaryConditions) {
            const auto found = actual.find(expected.name);
            if (found == actual.end()) {
                errors.emplace_back("Converted OpenFOAM mesh is missing expected physical patch '" + expected.name + "'.");
                continue;
            }
            const auto expectedType = patchMeshType(expected);
            if (found->second.type != expectedType) {
                errors.emplace_back("Patch '" + expected.name + "' has polyMesh type '" + found->second.type
                    + "'; expected '" + expectedType + "'. Check that the Engineering Model patch mapping matches the selected mesh source.");
            }
            if (found->second.face_count != expected.faceCount) {
                errors.emplace_back("Patch '" + expected.name + "' contains " + std::to_string(found->second.face_count)
                    + " faces in the selected mesh; the saved Engineering Model expects " + std::to_string(expected.faceCount) + ".");
            }
        }
        for (const auto& actualPatch : actual) {
            const auto found = std::find_if(model.boundaryConditions.begin(), model.boundaryConditions.end(),
                [&](const auto& expected) { return expected.name == actualPatch.first; });
            if (found != model.boundaryConditions.end()) continue;

            // gmshToFoam's 2D one-cell extrusion necessarily creates a
            // frontAndBack empty patch. It is an OpenFOAM dimensionality
            // patch, not a Gmsh physical curve group, so it is validated
            // separately and must not be compared with the M4 physical-group
            // contract.
            if (allowGeneratedEmptyFrontAndBack && actualPatch.first == "frontAndBack") {
                if (actualPatch.second.type != "empty")
                    errors.emplace_back("Generated 2D frontAndBack patch has type '" + actualPatch.second.type + "'; expected 'empty'.");
                if (actualPatch.second.face_count == 0)
                    errors.emplace_back("Generated 2D frontAndBack empty patch contains no faces.");
                continue;
            }
            errors.emplace_back("Converted mesh contains unexpected boundary patch '" + actualPatch.first + "'.");
        }
    } catch (const std::exception& error) {
        errors.emplace_back(std::string("Cannot inspect the converted OpenFOAM polyMesh: ") + error.what());
        return errors;
    }

    const auto cellZonesPath = boundaryDirectory / "cellZones";
    // Gmsh conversion must reconstruct its physical volume groups as cellZones.
    // A native ShipMesher/snappyHexMesh single-fluid polyMesh has no Gmsh
    // physical-volume groups, so the absence of cellZones is valid when no
    // cell-zone assignments were saved in the Engineering Model.
    const bool cellZonesRequired = requirePhysicalCellZones || !model.cellZones.empty();
    if (cellZonesRequired && !std::filesystem::is_regular_file(cellZonesPath)) {
        errors.emplace_back("Converted OpenFOAM mesh has no constant/polyMesh/cellZones file; configured physical volume groups were not reconstructed.");
    } else if (std::filesystem::is_regular_file(cellZonesPath)) {
        const auto zones = readText(cellZonesPath);
        for (const auto& expected : model.cellZones) {
            const std::regex token("(^|[^A-Za-z0-9_.-])" + expected.name + "([^A-Za-z0-9_.-]|$)");
            if (!std::regex_search(zones, token)) errors.emplace_back("Converted OpenFOAM cellZones is missing physical volume region '" + expected.name + "'.");
        }
    }
    return errors;
}

} // namespace cfdworkbench::openfoam
