#include "backends/openfoam/eulerian_case_generator.h"
#include "backends/openfoam/physics_configuration.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>

namespace cfdworkbench::openfoam {
namespace {

constexpr const char* markerName = ".cfdworkbench-eulerian-generated";

std::string number(double value)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(12) << std::defaultfloat << value;
    return out.str();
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
        << "FoamFile\n{\n    format      ascii;\n    class       " << fieldClass << ";\n"
        << "    location    \"" << location << "\";\n    object      " << object << ";\n}\n\n";
    return out.str();
}

std::string readText(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void writeText(const std::filesystem::path& path, const std::string& content)
{
    if (std::filesystem::is_symlink(path))
        throw EulerianCaseGenerationError("Refusing to replace a symbolic-link case file: " + path.string());
    std::filesystem::create_directories(path.parent_path());
    const auto temporary = path.string() + ".tmp." + std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) throw EulerianCaseGenerationError("Cannot write staged Eulerian dictionary: " + path.string());
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw EulerianCaseGenerationError("Failed writing staged Eulerian dictionary: " + path.string());
        }
    }
    std::error_code ec;
    std::filesystem::rename(temporary, path, ec);
    if (ec) {
        std::filesystem::remove(path, ec);
        ec.clear();
        std::filesystem::rename(temporary, path, ec);
    }
    if (ec) {
        std::filesystem::remove(temporary, ec);
        throw EulerianCaseGenerationError("Cannot commit Eulerian dictionary: " + path.string());
    }
}

bool balanced(const std::string& text)
{
    std::vector<char> stack;
    bool line = false, block = false, single = false, quoted = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i], n = i + 1 < text.size() ? text[i + 1] : '\0';
        if (line) { if (c == '\n') line = false; continue; }
        if (block) { if (c == '*' && n == '/') { block = false; ++i; } continue; }
        if (!single && !quoted && c == '/' && n == '/') { line = true; ++i; continue; }
        if (!single && !quoted && c == '/' && n == '*') { block = true; ++i; continue; }
        if (c == '\\' && (single || quoted)) { ++i; continue; }
        if (c == '\'' && !quoted) { single = !single; continue; }
        if (c == '"' && !single) { quoted = !quoted; continue; }
        if (single || quoted) continue;
        if (c == '{' || c == '(' || c == '[') stack.push_back(c);
        else if (c == '}' || c == ')' || c == ']') {
            if (stack.empty()) return false;
            const char o = stack.back(); stack.pop_back();
            if ((c == '}' && o != '{') || (c == ')' && o != '(') || (c == ']' && o != '[')) return false;
        }
    }
    return stack.empty() && !single && !quoted && !block;
}

std::string markerText(bool complete, bool nativePolyMeshSource)
{
    // Mesh origin is metadata only; model generation remains the same after
    // the common prepared-mesh boundary.
    return "format=1\napplication=CFDWorkbench\nphysicsModel=Eulerian\n"
           "template=importedMesh3DEulerian\nmeshSource="
           + std::string(nativePolyMeshSource ? "OpenFOAMPolyMesh\n" : "Gmsh\n")
           + "openfoamDistribution=Foundation\nopenfoamVersion=14\n"
           "solver=multiphaseEuler\ngenerationState=" + std::string(complete ? "complete\n" : "staging\n");
}

void preserveUnownedEntries(const std::filesystem::path& oldCase,
                            const std::filesystem::path& newCase)
{
    if (!std::filesystem::is_directory(oldCase)) return;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(oldCase, ec), end; it != end && !ec; it.increment(ec)) {
        if (it->is_symlink(ec)) continue;
        const auto relative = std::filesystem::relative(it->path(), oldCase, ec);
        if (ec) break;
        const auto destination = newCase / relative;
        if (it->is_directory(ec)) {
            if (!std::filesystem::exists(destination, ec)) std::filesystem::create_directories(destination, ec);
        } else if (it->is_regular_file(ec) && !std::filesystem::exists(destination, ec)) {
            std::filesystem::create_directories(destination.parent_path(), ec);
            std::filesystem::copy_file(it->path(), destination, std::filesystem::copy_options::none, ec);
        }
        if (ec) throw EulerianCaseGenerationError("Unable to preserve a user case entry: " + ec.message());
    }
    if (ec) throw EulerianCaseGenerationError("Unable to inspect the previous Eulerian case: " + ec.message());
}

bool validCaseWord(const std::string& value)
{
    static const std::regex pattern("^[A-Za-z0-9_-]{1,64}$");
    return std::regex_match(value, pattern);
}

std::string renderPhaseProperties(const physics::MultiphaseModelConfiguration& setup)
{
    std::ostringstream out;
    out << foamHeader("constant", "phaseProperties") << "phases          (";
    for (const auto& phase : setup.phases) out << phase.name << ' ';
    out << ");\n\n";
    for (const auto& phase : setup.phases) {
        out << phase.name << "\n{\n"
            << "    type            purePhaseModel;\n"
            << "    diameterModel\n    {\n        type            constant;\n"
            << "        d               " << number(phase.diameter) << ";\n    }\n"
            << "    residualAlpha   " << number(phase.residualAlpha) << ";\n"
            << "    alphaMax        " << number(phase.alphaMax) << ";\n"
            << "}\n\n";
    }
    out << "blending\n{\n    default\n    {\n        type linear;\n";
    for (const auto& phase : setup.phases) {
        out << "        minFullyContinuousAlpha." << phase.name << " " << number(phase.minFullyContinuousAlpha) << ";\n"
            << "        minPartlyContinuousAlpha." << phase.name << " " << number(phase.minPartlyContinuousAlpha) << ";\n";
    }
    out << "    }\n    segregated\n    {\n        type linear;\n";
    for (const auto& phase : setup.phases) {
        out << "        minFullyContinuousAlpha." << phase.name << " " << number(phase.minFullyContinuousAlpha) << ";\n"
            << "        minPartlyContinuousAlpha." << phase.name << " " << number(phase.minPartlyContinuousAlpha) << ";\n";
    }
    out << "    }\n}\n";
    if (setup.enableSurfaceTension) {
        out << "\nsurfaceTension\n{\n";
        for (std::size_t i = 0; i < setup.phases.size(); ++i) {
            for (std::size_t j = i + 1; j < setup.phases.size(); ++j) {
                out << "    " << setup.phases[i].name << '_' << setup.phases[j].name
                    << "\n    {\n        type constant;\n        sigma "
                    << number(setup.surfaceTension) << ";\n    }\n";
            }
        }
        out << "}\n";
    }
    out << "\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderPhysicalProperties(const physics::PhaseMaterialProperties& phase)
{
    std::ostringstream out;
    out << foamHeader("constant", "physicalProperties." + phase.name)
        << "thermoType\n{\n"
        << "    type            heRhoThermo;\n"
        << "    mixture         pureMixture;\n"
        << "    transport       const;\n"
        << "    thermo          hConst;\n"
        << "    equationOfState " << phase.equationOfState << ";\n"
        << "    specie          specie;\n"
        << "    energy          sensibleInternalEnergy;\n"
        << "}\n\nmixture\n{\n"
        << "    specie\n    {\n        molWeight       " << number(phase.molecularWeight) << ";\n    }\n";
    if (phase.equationOfState == "rhoConst")
        out << "    equationOfState\n    {\n        rho             " << number(phase.density) << ";\n    }\n";
    out << "    thermodynamics\n    {\n        Cp              " << number(phase.specificHeat) << ";\n        hf              " << number(phase.formationEnthalpy) << ";\n    }\n"
        << "    transport\n    {\n        mu              " << number(phase.dynamicViscosity) << ";\n"
        << "        Pr              " << number(phase.prandtl) << ";\n    }\n"
        << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderMomentumTransfer(const physics::MultiphaseModelConfiguration& setup)
{
    std::ostringstream out;
    out << foamHeader("constant", "momentumTransfer")
        << "drag\n{\n    blending segregated;\n";
    for (std::size_t i = 0; i < setup.phases.size(); ++i) {
        for (std::size_t j = 0; j < setup.phases.size(); ++j) {
            if (i == j) continue;
            const auto& dispersed = setup.phases[i].name;
            const auto& continuous = setup.phases[j].name;
            out << "    " << dispersed << "_dispersedIn_" << continuous
                << "\n    {\n        type " << setup.dragModel << ";\n    }\n";
        }
    }
    for (std::size_t i = 0; i < setup.phases.size(); ++i) {
        for (std::size_t j = i + 1; j < setup.phases.size(); ++j) {
            out << "    " << setup.phases[i].name << "_segregatedWith_" << setup.phases[j].name
                << "\n    {\n        type segregated;\n        m " << number(setup.segregatedDragM) << ";\n        n " << number(setup.segregatedDragN) << ";\n    }\n";
        }
    }
    out << "}\n\nvirtualMass\n{\n";
    for (std::size_t i = 0; i < setup.phases.size(); ++i) {
        for (std::size_t j = 0; j < setup.phases.size(); ++j) {
            if (i == j) continue;
            out << "    " << setup.phases[i].name << "_dispersedIn_" << setup.phases[j].name
                << "\n    {\n        type " << setup.virtualMassModel << ";\n        Cvm "
                << number(setup.virtualMassCoefficient) << ";\n    }\n";
        }
    }
    out << "}\n\nlift {}\n\nwallLubrication {}\n\nturbulentDispersion {}\n"
        << "\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderHeatTransfer(const physics::MultiphaseModelConfiguration& setup)
{
    std::ostringstream out;
    out << foamHeader("constant", "heatTransfer")
        << "blending\n{\n    type linear;\n";
    for (const auto& phase : setup.phases) {
        out << "    minPartlyContinuousAlpha." << phase.name << " " << number(phase.heatMinPartlyContinuousAlpha) << ";\n"
            << "    minFullyContinuousAlpha." << phase.name << " " << number(phase.heatMinFullyContinuousAlpha) << ";\n";
    }
    out << "}\n\n";
    if (setup.enableHeatTransfer) {
        for (std::size_t i = 0; i < setup.phases.size(); ++i) {
            for (std::size_t j = 0; j < setup.phases.size(); ++j) {
                if (i == j) continue;
                out << setup.phases[i].name << "_dispersedIn_" << setup.phases[j].name
                    << "\n{\n    type " << setup.heatTransferModel
                    << ";\n    residualAlpha " << number(setup.heatTransferResidualAlpha) << ";\n}\n\n";
            }
        }
    }
    out << "// ************************************************************************* //\n";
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

std::string renderPhaseMomentumTransport(TurbulenceModel model, const std::string& phaseName)
{
    std::ostringstream out;
    out << foamHeader("constant", "momentumTransport." + phaseName);
    if (model == TurbulenceModel::Laminar) {
        out << "simulationType laminar;\n";
    } else if (isLesTurbulenceModel(model)) {
        out << "simulationType LES;\n\nLES\n{\n"
            << "    model " << turbulenceModelToken(model) << ";\n"
            << "    turbulence on;\n    delta cubeRootVol;\n}\n";
    } else {
        out << "simulationType RAS;\n\nRAS\n{\n"
            << "    model " << turbulenceModelToken(model) << ";\n"
            << "    turbulence on;\n}\n";
    }
    out << "\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderPhaseTurbulenceField(const std::string& field,
                                      const std::string& phaseName,
                                      const std::string& dimensions,
                                      double internalValue,
                                      double kValue,
                                      double epsilonValue,
                                      double omegaValue,
                                      double nuTildaValue,
                                      const physics::EngineeringModelConfiguration& model)
{
    std::ostringstream out;
    const std::string object = field + "." + phaseName;
    out << foamHeader("0", object, "volScalarField")
        << "dimensions " << dimensions << ";\n"
        << "internalField uniform " << number(internalValue) << ";\n\nboundaryField\n{\n";
    for (const auto& patch : model.boundaryConditions) {
        const std::string meshType = patch.meshPatchType;
        std::string uCondition = patch.velocityCondition;
        if (meshType == "symmetryPlane" || patch.type == physics::BoundaryConditionType::Symmetry)
            uCondition = "symmetryPlane";
        if (uCondition.empty()) {
            switch (patch.type) {
            case physics::BoundaryConditionType::VelocityInlet: uCondition = "fixedValue"; break;
            case physics::BoundaryConditionType::PressureOutlet: uCondition = "pressureInletOutletVelocity"; break;
            case physics::BoundaryConditionType::NoSlipWall: uCondition = "noSlip"; break;
            case physics::BoundaryConditionType::SlipWall: uCondition = "slip"; break;
            case physics::BoundaryConditionType::Symmetry: uCondition = "symmetryPlane"; break;
            case physics::BoundaryConditionType::ZeroGradient: uCondition = "zeroGradient"; break;
            case physics::BoundaryConditionType::Unassigned: break;
            }
        }
        const double value = field == "k" ? kValue : field == "epsilon" ? epsilonValue
            : field == "omega" ? omegaValue : field == "nuTilda" ? nuTildaValue : 0.0;
        auto simplePatch = [&out, &patch, &internalValue](const std::string& type, double valueToWrite, bool writeValue) {
            out << "    " << patch.name << "\n    {\n        type " << type << ";\n";
            if (writeValue) out << "        value uniform " << number(valueToWrite) << ";\n";
            out << "    }\n";
        };

        if (meshType == "empty") {
            simplePatch("empty", internalValue, false);
        } else if (meshType == "symmetryPlane" || uCondition == "symmetryPlane") {
            simplePatch("symmetryPlane", internalValue, false);
        } else if (meshType == "wedge" || uCondition == "wedge") {
            simplePatch("wedge", internalValue, false);
        } else if (meshType == "wall" && (uCondition == "noSlip" || uCondition == "fixedValue" || uCondition == "movingWallVelocity")) {
            if (field == "nuTilda") simplePatch("fixedValue", 0.0, true);
            else if (field == "nut" && isSpalartAllmaras(model.turbulenceModel)) simplePatch("calculated", 0.0, true);
            else {
                const char* wallFunction = field == "k" ? "kqRWallFunction"
                    : field == "epsilon" ? "epsilonWallFunction"
                    : field == "omega" ? "omegaWallFunction" : "nutkWallFunction";
                simplePatch(wallFunction, field == "nut" ? 0.0 : internalValue, true);
            }
        } else if (uCondition == "slip") {
            simplePatch(field == "nut" ? "calculated" : "zeroGradient", field == "nut" ? 0.0 : internalValue, true);
        } else if (uCondition == "fixedValue") {
            simplePatch(field == "nut" ? "calculated" : "fixedValue", field == "nut" ? 0.0 : value, true);
        } else if (uCondition == "inletOutlet" || uCondition == "pressureInletOutletVelocity") {
            if (field == "nut") simplePatch("calculated", 0.0, true);
            else {
                out << "    " << patch.name << "\n    {\n"
                    << "        type inletOutlet;\n"
                    << "        inletValue uniform " << number(value) << ";\n"
                    << "        value uniform " << number(internalValue) << ";\n"
                    << "    }\n";
            }
        } else if (field == "nut") {
            simplePatch("calculated", 0.0, true);
        } else {
            simplePatch("zeroGradient", internalValue, true);
        }
    }
    out << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderAlpha(const physics::PhaseMaterialProperties& phase,
                        const physics::EngineeringModelConfiguration& model)
{
    std::ostringstream out;
    const auto field = "alpha." + phase.name;
    out << foamHeader("0", field, "volScalarField")
        << "dimensions      [];\n"
        << "internalField   uniform " << number(phase.initialVolumeFraction) << ";\n\n"
        << "boundaryField\n{\n";
    for (const auto& patch : model.boundaryConditions) {
        std::string type = "zeroGradient";
        if (patch.meshPatchType == "empty") type = "empty";
        else if (patch.meshPatchType == "symmetryPlane" || patch.type == physics::BoundaryConditionType::Symmetry)
            type = "symmetryPlane";
        else if (patch.meshPatchType == "wedge") type = "wedge";
        else if (patch.type == physics::BoundaryConditionType::VelocityInlet
                 || patch.velocityCondition == "fixedValue") type = "fixedValue";
        out << "    " << patch.name << "\n    {\n        type " << type << ";\n";
        if (type == "fixedValue")
            out << "        value uniform " << number(phase.initialVolumeFraction) << ";\n";
        else if (type != "empty" && type != "symmetryPlane" && type != "symmetry" && type != "wedge")
            out << "        value uniform " << number(phase.initialVolumeFraction) << ";\n";
        out << "    }\n";
    }
    out << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderPrgh(const EulerianCaseConfiguration& cfg)
{
    std::ostringstream out;
    out << foamHeader("0", "p_rgh", "volScalarField")
        << "dimensions      [1 -1 -2 0 0 0 0];\n"
        << "internalField   uniform " << number(cfg.referencePressure) << ";\n\n"
        << "boundaryField\n{\n";
    for (const auto& patch : cfg.baseCase.engineeringModel.boundaryConditions) {
        std::string type;
        const auto& meshType = patch.meshPatchType;
        if (meshType == "empty") type = "empty";
        else if (meshType == "symmetryPlane") type = "symmetryPlane";
        else if (meshType == "wedge") type = "wedge";
        else if (patch.type == physics::BoundaryConditionType::PressureOutlet) type = "fixedValue";
        else if (meshType == "wall" || patch.type == physics::BoundaryConditionType::NoSlipWall) type = "fixedFluxPressure";
        else type = "zeroGradient";
        out << "    " << patch.name << "\n    {\n        type " << type << ";\n";
        if (type == "fixedValue" || type == "fixedFluxPressure")
            out << "        value uniform " << number(cfg.referencePressure) << ";\n";
        out << "    }\n";
    }
    out << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderEnergy(const physics::PhaseMaterialProperties& phase,
                         const physics::EngineeringModelConfiguration& model)
{
    std::ostringstream out;
    out << foamHeader("0", "e." + phase.name, "volScalarField")
        << "dimensions      [0 2 -2 0 0 0 0];\n"
        << "internalField   uniform " << number(phase.initialEnergy) << ";\n\n"
        << "boundaryField\n{\n";
    for (const auto& patch : model.boundaryConditions) {
        std::string type = "zeroGradient";
        if (patch.meshPatchType == "empty") type = "empty";
        else if (patch.meshPatchType == "symmetryPlane" || patch.type == physics::BoundaryConditionType::Symmetry)
            type = "symmetryPlane";
        else if (patch.meshPatchType == "wedge") type = "wedge";
        out << "    " << patch.name << "\n    {\n        type " << type << ";\n";
        if (type == "zeroGradient") out << "        value uniform 0;\n";
        out << "    }\n";
    }
    out << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderFvSchemes(const ThreeDCaseConfiguration& base,
                            const physics::MultiphaseModelConfiguration& setup)
{
    const auto ddt = base.ddtScheme.empty() ? "Euler" : base.ddtScheme;
    const auto gradient = base.gradientScheme.empty() ? "Gauss linear" : base.gradientScheme;
    const auto momentumConvection = base.convectionScheme.empty() ? "Gauss limitedLinearV 1" : base.convectionScheme;
    const auto scalarConvection = base.turbulenceConvectionScheme.empty() ? "Gauss limitedLinear 1" : base.turbulenceConvectionScheme;
    const auto laplacian = base.laplacianScheme.empty() ? "Gauss linear uncorrected" : base.laplacianScheme;
    const auto interpolation = base.interpolationScheme.empty() ? "linear" : base.interpolationScheme;
    const auto snGrad = base.surfaceNormalGradientScheme.empty() ? "uncorrected" : base.surfaceNormalGradientScheme;
    const auto wallDistance = base.wallDistanceMethod.empty() ? "meshWave" : base.wallDistanceMethod;
    std::ostringstream out;
    out << foamHeader("system", "fvSchemes")
        << "ddtSchemes\n{\n    default " << ddt << ";\n}\n\n"
        << "d2dt2Schemes\n{\n    default Euler;\n}\n\n"
        << "gradSchemes\n{\n    default " << gradient << ";\n}\n\n"
        << "divSchemes\n{\n    default none;\n";
    for (const auto& phase : setup.phases)
        out << "    div(phi,alpha." << phase.name << ") Gauss vanLeer;\n";
    for (std::size_t i = 0; i < setup.phases.size(); ++i) {
        for (std::size_t j = 0; j < setup.phases.size(); ++j) {
            if (i == j) continue;
            out << "    div(phir,alpha." << setup.phases[i].name << ",alpha." << setup.phases[j].name
                << ") Gauss vanLeer;\n";
        }
    }
    out << "    div(alphaRhoPhi,U) " << momentumConvection << ";\n"
        << "    div(phi,U) " << momentumConvection << ";\n"
        << "    \"div\\(alphaRhoPhi,(h|e)\\)\" " << scalarConvection << ";\n"
        << "    div(alphaRhoPhi,K) " << scalarConvection << ";\n"
        << "    div(alphaRhoPhi,(p|rho)) " << scalarConvection << ";\n"
        ;
    const auto turbulenceModel = base.engineeringModel.turbulenceModel;
    if (isTwoEquationRasModel(turbulenceModel) || isLESKEqnModel(turbulenceModel)) {
        out << "    \"div\\(alphaRhoPhi,k.*\\)\" " << scalarConvection << ";\n";
        if (isKEpsilonFamily(turbulenceModel))
            out << "    \"div\\(alphaRhoPhi,epsilon.*\\)\" " << scalarConvection << ";\n";
        else if (isKOmegaFamily(turbulenceModel))
            out << "    \"div\\(alphaRhoPhi,omega.*\\)\" " << scalarConvection << ";\n";
    } else if (isSpalartAllmaras(turbulenceModel)) {
        out << "    \"div\\(alphaRhoPhi,nuTilda.*\\)\" " << scalarConvection << ";\n";
    }
    out << "    div((((alpha*rho)*nuEff)*dev2(T(grad(U))))) Gauss linear;\n"
        << "}\n\nlaplacianSchemes\n{\n    default " << laplacian << ";\n}\n\n"
        << "interpolationSchemes\n{\n    default " << interpolation << ";\n}\n\nsnGradSchemes\n{\n    default " << snGrad << ";\n}\n\n"
        << "wallDist\n{\n    method " << wallDistance << ";\n}\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderFvSolution(const EulerianCaseConfiguration& cfg)
{
    const auto& base = cfg.baseCase;
    std::ostringstream out;
    out << foamHeader("system", "fvSolution") << "solvers\n{\n"
        << "    alpha\n    {\n"
        << "        nAlphaSubCycles " << cfg.multiphase.eulerianAlphaSubCycles << ";\n"
        << "        nCorrectors " << cfg.multiphase.eulerianAlphaCorrectors << ";\n"
        << "        MULESCorr " << (cfg.multiphase.eulerianMulesCorrection ? "yes" : "no") << ";\n"
        << "        MULESCorrRelax " << number(cfg.multiphase.eulerianMulesCorrRelax) << ";\n"
        << "        vDotResidualAlpha " << number(cfg.multiphase.eulerianVDotResidualAlpha) << ";\n"
        << "        MULES\n        {\n"
        << "            nIter " << cfg.multiphase.eulerianMulesIterations << ";\n"
        << "            tol " << number(cfg.multiphase.eulerianMulesTolerance) << ";\n"
        << "            globalBounds " << (cfg.multiphase.eulerianMulesGlobalBounds ? "yes" : "no") << ";\n"
        << "            extremaCoeff " << number(cfg.multiphase.eulerianMulesExtremaCoeff) << ";\n"
        << "            boundaryExtremaCoeff " << number(cfg.multiphase.eulerianMulesBoundaryExtremaCoeff) << ";\n"
        << "            smoothingCoeff " << number(cfg.multiphase.eulerianMulesSmoothingCoeff) << ";\n"
        << "        }\n"
        << "        clip " << (cfg.multiphase.eulerianClip ? "yes" : "no") << ";\n"
        << "    }\n\n"
        << "    p_rgh\n    {\n        solver " << base.pSolver << ";\n";
    if (base.pSolver == "GAMG") out << "        smoother " << base.pSmoother << ";\n";
    out << "        tolerance " << number(base.pTolerance) << ";\n        relTol " << number(base.pRelTol) << ";\n    }\n\n"
        << "    p_rghFinal\n    {\n        $p_rgh;\n        relTol 0;\n    }\n\n"
        << "    \"U.*\"\n    {\n        solver " << base.uSolver << ";\n";
    if (base.uSolver == "smoothSolver") out << "        smoother " << base.uSmoother << ";\n";
    out << "        tolerance " << number(base.uTolerance) << ";\n        relTol " << number(base.uRelTol) << ";\n    }\n\n"
        << "    \"U.*Final\"\n    {\n        solver " << base.uSolver << ";\n";
    if (base.uSolver == "smoothSolver") out << "        smoother " << base.uSmoother << ";\n";
    out << "        tolerance " << number(base.uFinalTolerance) << ";\n        relTol " << number(base.uFinalRelTol) << ";\n    }\n\n"
        << "    \"e.*\"\n    {\n        solver " << cfg.multiphase.energySolver << ";\n"
        << ((cfg.multiphase.energySolver == "smoothSolver" || cfg.multiphase.energySolver == "GAMG")
            ? "        smoother " + cfg.multiphase.energySmoother + ";\n" : "")
        << "        tolerance " << number(cfg.multiphase.energyTolerance) << ";\n"
        << "        relTol " << number(cfg.multiphase.energyRelTol) << ";\n    }\n\n"
        << "    \"e.*Final\"\n    {\n"
        << "        solver " << cfg.multiphase.energySolver << ";\n"
        << ((cfg.multiphase.energySolver == "smoothSolver" || cfg.multiphase.energySolver == "GAMG")
            ? "        smoother " + cfg.multiphase.energySmoother + ";\n" : "")
        << "        tolerance " << number(cfg.multiphase.energyTolerance) << ";\n"
        << "        relTol 0;\n    }\n";
    const auto turbulenceModel = base.engineeringModel.turbulenceModel;
    if (turbulenceModel != TurbulenceModel::Laminar) {
        std::string transported;
        if (isKEpsilonFamily(turbulenceModel)) transported = "k|epsilon";
        else if (isKOmegaFamily(turbulenceModel)) transported = "k|omega";
        else if (isSpalartAllmaras(turbulenceModel)) transported = "nuTilda";
        else if (isLESKEqnModel(turbulenceModel)) transported = "k";
        if (!transported.empty()) {
            out << "\n    \"(" << transported << ").*\"\n    {\n"
                << "        solver " << base.uSolver << ";\n";
            if (base.uSolver == "smoothSolver") out << "        smoother " << base.uSmoother << ";\n";
            out << "        tolerance " << number(base.uTolerance) << ";\n"
                << "        relTol " << number(base.uRelTol) << ";\n    }\n\n"
                << "    \"(" << transported << ").*Final\"\n    {\n"
                << "        solver " << base.uSolver << ";\n";
            if (base.uSolver == "smoothSolver") out << "        smoother " << base.uSmoother << ";\n";
            out << "        tolerance " << number(base.uFinalTolerance) << ";\n"
                << "        relTol " << number(base.uFinalRelTol) << ";\n    }\n";
        }
    }
    out << "}\n\nPIMPLE\n{\n"
        << "    nOuterCorrectors " << std::max(1U, base.nOuterCorrectors) << ";\n"
        << "    nCorrectors " << std::max(1U, base.nCorrectors) << ";\n"
        << "    nNonOrthogonalCorrectors " << base.nNonOrthogonalCorrectors << ";\n"
        << "    momentumPredictor " << (cfg.multiphase.predictMomentum ? "yes" : "no") << ";\n"
        << "    faceMomentum " << (cfg.multiphase.faceMomentum ? "yes" : "no") << ";\n"
        << "    dragCorrection " << (cfg.multiphase.dragCorrection ? "yes" : "no") << ";\n"
        << "    nEnergyCorrectors " << cfg.multiphase.nEnergyCorrectors << ";\n"
        << "}\n\nrelaxationFactors\n{\n    equations\n    {\n        \".*\" 1;\n    }\n}\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderDiagnostics(const physics::MultiphaseModelConfiguration& setup)
{
    std::ostringstream out;
    out << foamHeader("system", "cfdworkbenchEulerianDiagnostics");
    for (const auto& phase : setup.phases) {
        out << "alphaVolume_" << phase.name << "\n{\n"
            << "    type volFieldValue;\n    libs (\"libfieldFunctionObjects.so\");\n"
            << "    log yes;\n    writeControl writeTime;\n    writeFields no;\n"
            << "    cellZone all;\n    operation volIntegrate;\n"
            << "    fields (alpha." << phase.name << ");\n}\n\n";
    }
    out << "// ************************************************************************* //\n";
    return out.str();
}

std::string renameVelocityObject(std::string content, const std::string& phaseName)
{
    const auto object = content.find("object      U;");
    if (object == std::string::npos)
        throw EulerianCaseGenerationError("The shared 3D scaffold did not produce a standard U field header.");
    content.replace(object, std::string("object      U;").size(), "object      U." + phaseName + ";");
    return content;
}

} // namespace

std::vector<std::string> EulerianCaseGenerator::validateConfiguration(
    const mesh::MeshData& meshData, const EulerianCaseConfiguration& c)
{
    std::vector<std::string> errors;
    const auto modelIssues = physics::validateMultiphaseModelConfiguration(c.multiphase);
    errors.insert(errors.end(), modelIssues.begin(), modelIssues.end());
    if (c.multiphase.model != physics::PhysicsModelKind::Eulerian)
        errors.emplace_back("The selected physics model is not Eulerian multiphase.");
    if (c.baseCase.timeMode != CaseTimeMode::Transient)
        errors.emplace_back("The first Foundation 14 multiphaseEuler generator requires transient PIMPLE time controls.");
    if (!validCaseWord(c.baseCase.caseName))
        errors.emplace_back("The Eulerian case name must contain only letters, digits, underscore or hyphen.");
    if (!std::isfinite(c.referencePressure) || c.referencePressure <= 0.0)
        errors.emplace_back("Eulerian reference pressure must be finite and greater than zero (Pa).");
    if (!isEulerianSupportedTurbulenceModel(c.baseCase.engineeringModel.turbulenceModel)) {
        errors.emplace_back("The selected turbulence model is not registered for Foundation 14 multiphaseEuler phase-compressible momentum transport.");
    }
    auto sharedScaffoldConfiguration = c.baseCase;
    // The shared 3D generator creates a temporary single-phase scaffold. Its
    // turbulence selection is intentionally laminar; Eulerian phase-specific
    // momentumTransport.<phase> and fields are installed by this generator.
    sharedScaffoldConfiguration.engineeringModel.turbulenceModel = TurbulenceModel::Laminar;
    const auto baseIssues = ThreeDCaseGenerator::validateConfiguration(meshData, sharedScaffoldConfiguration);
    errors.insert(errors.end(), baseIssues.begin(), baseIssues.end());
    if (meshData.topological_dimension != 3)
        errors.emplace_back("The first Eulerian generator requires an imported 3D volume mesh or an explicitly extruded 2D mesh.");
    return errors;
}

EulerianCaseGenerationResult EulerianCaseGenerator::generate(
    const mesh::MeshData& meshData, const EulerianCaseConfiguration& configuration) const
{
    const auto issues = validateConfiguration(meshData, configuration);
    if (!issues.empty()) {
        std::ostringstream message;
        message << "Eulerian case configuration is invalid:";
        for (const auto& issue : issues) message << "\n - " << issue;
        throw EulerianCaseGenerationError(message.str());
    }

    const auto target = std::filesystem::absolute(configuration.baseCase.targetDirectory).lexically_normal();
    if (target.empty() || target == target.root_path() || target.filename().empty())
        throw EulerianCaseGenerationError("The Eulerian target must be a safe case directory.");
    std::filesystem::create_directories(target.parent_path());
    if (std::filesystem::is_symlink(target))
        throw EulerianCaseGenerationError("Refusing to generate through a symbolic-link Eulerian target.");
    const bool targetExists = std::filesystem::exists(target);
    if (targetExists && !std::filesystem::is_directory(target))
        throw EulerianCaseGenerationError("The Eulerian target exists but is not a directory.");
    if (targetExists) {
        const auto marker = target / markerName;
        if (std::filesystem::exists(marker)) {
            const auto contents = readText(marker);
            if (std::filesystem::is_symlink(marker) || !std::filesystem::is_regular_file(marker)
                || contents.find("template=importedMesh3DEulerian\n") == std::string::npos
                || contents.find("generationState=complete\n") == std::string::npos)
                throw EulerianCaseGenerationError("The existing target is not a complete CFD Workbench Eulerian case. It was not modified.");
        } else if (!std::filesystem::is_empty(target)) {
            throw EulerianCaseGenerationError("The Eulerian target is non-empty and is not a recognised Workbench Eulerian case. Existing files were not modified.");
        }
    }

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto stage = std::filesystem::path(target.string() + ".cfdw-eulerian-stage-" + std::to_string(stamp));
    const auto backup = std::filesystem::path(target.string() + ".cfdw-eulerian-backup-" + std::to_string(stamp));
    auto baseConfig = configuration.baseCase;
    baseConfig.engineeringModel.turbulenceModel = TurbulenceModel::Laminar;
    baseConfig.targetDirectory = stage;
    baseConfig.timeMode = CaseTimeMode::Transient;
    const auto baseResult = ThreeDCaseGenerator{}.generate(meshData, baseConfig);
    try {
        std::string control = readText(stage / "system/controlDict");
        const auto oldSolver = control.find("solver          incompressibleFluid;");
        if (oldSolver == std::string::npos)
            throw EulerianCaseGenerationError("The shared 3D scaffold did not contain the Foundation 14 modular solver selector.");
        control.replace(oldSolver, std::string("solver          incompressibleFluid;").size(), "solver          multiphaseEuler;");
        const auto footer = control.rfind("// ************************************************************************* //");
        const std::string functions = "\nfunctions\n{\n    #include \"cfdworkbenchEulerianDiagnostics\"\n}\n";
        if (footer == std::string::npos) control += functions;
        else control.insert(footer, functions + "\n");
        writeText(stage / "system/controlDict", control);

        const auto sharedVelocity = readText(stage / "0/U");
        std::vector<std::filesystem::path> written;
        written.reserve(baseResult.filesWritten.size() + configuration.multiphase.phases.size() * 5 + 12);
        for (const auto& relative : baseResult.filesWritten) {
            const auto value = relative.generic_string();
            if (value == "0/p" || value == "0/U" || value == "0/k" || value == "0/epsilon"
                || value == "0/omega" || value == "constant/physicalProperties"
                || value == "constant/momentumTransport") continue;
            written.push_back(relative);
        }

        std::error_code ec;
        for (const auto& relative : {std::filesystem::path("0/p"), std::filesystem::path("0/U"),
                                     std::filesystem::path("0/k"), std::filesystem::path("0/epsilon"),
                                     std::filesystem::path("0/omega"), std::filesystem::path("0/nut"),
                                     std::filesystem::path("0/nuTilda"), std::filesystem::path("constant/physicalProperties"),
                                     std::filesystem::path("constant/momentumTransport")}) {
            ec.clear(); std::filesystem::remove(stage / relative, ec);
            if (ec) throw EulerianCaseGenerationError("Unable to remove a single-phase field from staged Eulerian case: " + relative.string());
        }

        writeText(stage / "0/p_rgh", renderPrgh(configuration));
        writeText(stage / "constant/phaseProperties", renderPhaseProperties(configuration.multiphase));
        writeText(stage / "constant/momentumTransfer", renderMomentumTransfer(configuration.multiphase));
        writeText(stage / "constant/heatTransfer", renderHeatTransfer(configuration.multiphase));
        for (const auto& phase : configuration.multiphase.phases) {
            writeText(stage / ("constant/physicalProperties." + phase.name), renderPhysicalProperties(phase));
            writeText(stage / ("constant/momentumTransport." + phase.name),
                renderPhaseMomentumTransport(configuration.baseCase.engineeringModel.turbulenceModel, phase.name));
            writeText(stage / ("0/alpha." + phase.name), renderAlpha(phase, configuration.baseCase.engineeringModel));
            writeText(stage / ("0/U." + phase.name), renameVelocityObject(sharedVelocity, phase.name));
            writeText(stage / ("0/e." + phase.name), renderEnergy(phase, configuration.baseCase.engineeringModel));
            const auto turbulenceModel = configuration.baseCase.engineeringModel.turbulenceModel;
            if (turbulenceModel != TurbulenceModel::Laminar) {
                double maxInletSpeed = 0.0;
                for (const auto& patch : configuration.baseCase.engineeringModel.boundaryConditions) {
                    if (patch.type == physics::BoundaryConditionType::VelocityInlet) {
                        const double speed = std::sqrt(patch.velocity[0] * patch.velocity[0]
                            + patch.velocity[1] * patch.velocity[1] + patch.velocity[2] * patch.velocity[2]);
                        maxInletSpeed = std::max(maxInletSpeed, speed);
                    }
                }
                TurbulenceInitialValues values;
                if (requiresTurbulenceIntensityInitialization(turbulenceModel)) {
                    values = PhysicsConfigurationService::calculateTurbulenceValues(
                        maxInletSpeed, configuration.baseCase.engineeringModel.turbulenceIntensity,
                        configuration.baseCase.engineeringModel.turbulenceLengthScale);
                }
                values.nuTilda = 3.0 * phase.dynamicViscosity / phase.density;
                const auto addTurbulenceField = [&](const std::string& field, const std::string& dims, double value) {
                    writeText(stage / ("0/" + field + "." + phase.name),
                        renderPhaseTurbulenceField(field, phase.name, dims, value,
                            values.k, values.epsilon, values.omega, values.nuTilda,
                            configuration.baseCase.engineeringModel));
                };
                if (isSpalartAllmaras(turbulenceModel)) {
                    addTurbulenceField("nuTilda", "[0 2 -1 0 0 0 0]", values.nuTilda);
                    addTurbulenceField("nut", "[0 2 -1 0 0 0 0]", 0.0);
                } else if (isTwoEquationRasModel(turbulenceModel)) {
                    addTurbulenceField("k", "[0 2 -2 0 0 0 0]", values.k);
                    addTurbulenceField("nut", "[0 2 -1 0 0 0 0]", 0.0);
                    if (isKEpsilonFamily(turbulenceModel))
                        addTurbulenceField("epsilon", "[0 2 -3 0 0 0 0]", values.epsilon);
                    else
                        addTurbulenceField("omega", "[0 0 -1 0 0 0 0]", values.omega);
                } else if (isLesTurbulenceModel(turbulenceModel)) {
                    addTurbulenceField("nut", "[0 2 -1 0 0 0 0]", 0.0);
                    if (isLESKEqnModel(turbulenceModel))
                        addTurbulenceField("k", "[0 2 -2 0 0 0 0]", values.k);
                }
            }
        }
        writeText(stage / "constant/g", foamHeader("constant", "g", "uniformDimensionedVectorField")
            + "dimensions [0 1 -2 0 0 0 0];\nvalue ("
            + number(configuration.multiphase.gravity[0]) + " "
            + number(configuration.multiphase.gravity[1]) + " "
            + number(configuration.multiphase.gravity[2]) + ");\n\n// ************************************************************************* //\n");
        writeText(stage / "system/fvSchemes", renderFvSchemes(baseConfig, configuration.multiphase));
        writeText(stage / "system/fvSolution", renderFvSolution(configuration));
        writeText(stage / "system/cfdworkbenchEulerianDiagnostics", renderDiagnostics(configuration.multiphase));
        writeText(stage / "system/cfdw-engineering-model.cfg",
                  physics::serializeEngineeringModelConfiguration(configuration.baseCase.engineeringModel));
        std::ostringstream metadata;
        metadata << "schema=1\nphysics_model=eulerian\nsolver=multiphaseEuler\nphase_count="
                 << configuration.multiphase.phases.size() << "\nreference_pressure_Pa="
                 << number(configuration.referencePressure) << "\nheat_transfer="
                 << (configuration.multiphase.enableHeatTransfer ? "on" : "off") << "\n";
        for (std::size_t i = 0; i < configuration.multiphase.phases.size(); ++i) {
            const auto& phase = configuration.multiphase.phases[i];
            metadata << "phase." << i << '=' << phase.name << "\nalpha." << phase.name << '='
                     << number(phase.initialVolumeFraction) << "\n";
        }
        writeText(stage / "system/cfdw-eulerian.properties", metadata.str());
        std::filesystem::remove(stage / ".cfdworkbench-generated", ec);
        writeText(stage / markerName, markerText(true,
            meshData.format == mesh::MeshFormat::OpenFoamPolyMesh));
        preserveUnownedEntries(targetExists ? target : std::filesystem::path{}, stage);
        // Remove stale phase-indexed files retained from an older generated case
        // when the user changes phase names/count. The backup above preserves
        // the exact previous case, while the new case contains only active phases.
        std::set<std::string> activePhases;
        for (const auto& phase : configuration.multiphase.phases) activePhases.insert(phase.name);
        for (const auto& directory : {std::filesystem::path("0"), std::filesystem::path("constant")}) {
            if (!std::filesystem::is_directory(stage / directory)) continue;
            for (const auto& entry : std::filesystem::directory_iterator(stage / directory)) {
                if (!entry.is_regular_file() || entry.is_symlink()) continue;
                const auto filename = entry.path().filename().string();
                const std::vector<std::string> prefixes = directory == std::filesystem::path("0")
                    ? std::vector<std::string>{"alpha.", "U.", "e.", "k.", "epsilon.", "omega.", "nut.", "nuTilda."}
                    : std::vector<std::string>{"physicalProperties.", "momentumTransport."};
                for (const auto& prefix : prefixes) {
                    if (filename.rfind(prefix, 0) == 0) {
                        const auto phaseName = filename.substr(prefix.size());
                        if (!activePhases.count(phaseName)) {
                            std::filesystem::remove(entry.path(), ec);
                            if (ec) throw EulerianCaseGenerationError("Unable to remove stale generated phase field/property " + entry.path().string());
                        }
                        break;
                    }
                }
            }
        }
        // Do not let the shared 3D scaffold's single-phase files or a user's
        // stale single-phase entries reappear in the committed Eulerian case.
        for (const auto& relative : {std::filesystem::path("0/p"), std::filesystem::path("0/U"),
                                     std::filesystem::path("0/k"), std::filesystem::path("0/epsilon"),
                                     std::filesystem::path("0/omega"), std::filesystem::path("0/nut"),
                                     std::filesystem::path("0/nuTilda"),
                                     std::filesystem::path("constant/physicalProperties"),
                                     std::filesystem::path("constant/momentumTransport")}) {
            ec.clear(); std::filesystem::remove(stage / relative, ec);
            if (ec) throw EulerianCaseGenerationError("Unable to remove incompatible single-phase entry from Eulerian case: " + relative.string());
        }
        const auto stagedIssues = validateGeneratedCase(stage);
        if (!stagedIssues.empty()) {
            std::ostringstream message;
            message << "Staged Eulerian case failed structural validation:";
            for (const auto& issue : stagedIssues) message << "\n - " << issue;
            throw EulerianCaseGenerationError(message.str());
        }
        bool backedUp = false;
        if (targetExists) {
            std::filesystem::rename(target, backup, ec);
            if (ec) throw EulerianCaseGenerationError("Cannot preserve the previous Eulerian case: " + ec.message());
            backedUp = true;
        }
        std::filesystem::rename(stage, target, ec);
        if (ec) {
            if (backedUp) { std::error_code restore; std::filesystem::rename(backup, target, restore); }
            throw EulerianCaseGenerationError("Cannot commit the generated Eulerian case: " + ec.message());
        }
        const auto committedIssues = validateGeneratedCase(target);
        if (!committedIssues.empty()) {
            std::filesystem::remove_all(target, ec);
            if (backedUp) { std::error_code restore; std::filesystem::rename(backup, target, restore); }
            std::ostringstream message;
            message << "Committed Eulerian case failed final structural validation:";
            for (const auto& issue : committedIssues) message << "\n - " << issue;
            throw EulerianCaseGenerationError(message.str());
        }
        written.emplace_back(markerName);
        written.emplace_back("constant/phaseProperties");
        written.emplace_back("constant/momentumTransfer");
        written.emplace_back("constant/heatTransfer");
        written.emplace_back("constant/g");
        written.emplace_back("0/p_rgh");
        written.emplace_back("system/cfdw-eulerian.properties");
        written.emplace_back("system/cfdworkbenchEulerianDiagnostics");
        for (const auto& phase : configuration.multiphase.phases) {
            written.emplace_back("0/alpha." + phase.name);
            written.emplace_back("0/U." + phase.name);
            written.emplace_back("0/e." + phase.name);
            written.emplace_back("constant/physicalProperties." + phase.name);
            written.emplace_back("constant/momentumTransport." + phase.name);
            if (configuration.baseCase.engineeringModel.turbulenceModel != TurbulenceModel::Laminar) {
                const auto model = configuration.baseCase.engineeringModel.turbulenceModel;
                if (isSpalartAllmaras(model)) {
                    written.emplace_back("0/nuTilda." + phase.name);
                    written.emplace_back("0/nut." + phase.name);
                } else if (isTwoEquationRasModel(model)) {
                    written.emplace_back("0/k." + phase.name);
                    written.emplace_back("0/nut." + phase.name);
                    written.emplace_back(isKEpsilonFamily(model)
                        ? "0/epsilon." + phase.name : "0/omega." + phase.name);
                } else if (isLesTurbulenceModel(model)) {
                    written.emplace_back("0/nut." + phase.name);
                    if (isLESKEqnModel(model)) written.emplace_back("0/k." + phase.name);
                }
            }
        }
        return {target, backedUp ? backup : std::filesystem::path{}, std::move(written)};
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove_all(stage, ignored);
        throw;
    }
}

std::vector<std::string> EulerianCaseGenerator::validateGeneratedCase(
    const std::filesystem::path& caseDirectory)
{
    std::vector<std::string> errors;
    const auto root = std::filesystem::absolute(caseDirectory).lexically_normal();
    const auto marker = root / markerName;
    const auto markerTextValue = readText(marker);
    if (!std::filesystem::is_regular_file(marker)
        || markerTextValue.find("template=importedMesh3DEulerian\n") == std::string::npos) {
        errors.emplace_back("The directory is not a CFD Workbench Foundation 14 Eulerian case.");
        return errors;
    }
    if (markerTextValue.find("generationState=complete\n") == std::string::npos)
        errors.emplace_back("The Eulerian generation marker does not indicate complete generation.");
    const auto metadata = readText(root / "system/cfdw-eulerian.properties");
    const std::regex countPattern(R"((?:^|\n)phase_count=([0-9]+)(?:\n|$))");
    std::smatch countMatch;
    std::size_t count = 0;
    if (std::regex_search(metadata, countMatch, countPattern)) count = static_cast<std::size_t>(std::stoul(countMatch[1].str()));
    if (count < 2 || count > 64) errors.emplace_back("Eulerian metadata does not contain a valid phase count.");
    const bool nativePolyMeshSource = markerTextValue.find("meshSource=OpenFOAMPolyMesh\n") != std::string::npos;
    std::vector<std::string> required = {
        "constant/phaseProperties", "constant/momentumTransfer", "constant/heatTransfer",
        "constant/g", "system/controlDict", "system/fvSchemes", "system/fvSolution",
        "system/cfdworkbenchEulerianDiagnostics", "system/cfdw-eulerian.properties",
        "system/cfdw-engineering-model.cfg", "system/cfdw-patch-types.tsv", "system/cfdw-cell-zones.tsv",
        "system/cfdw-check-mesh.sh", "system/cfdw-model.properties", "0/p_rgh"
    };
    if (nativePolyMeshSource) {
        for (const char* name : {"points", "faces", "owner", "neighbour", "boundary"})
            // Store OpenFOAM-relative paths as generic strings so they use '/' on every host OS.
            required.emplace_back((std::filesystem::path("constant/polyMesh") / name).generic_string());
    } else {
        required.emplace_back("constant/geometry/source.msh");
        required.emplace_back("system/cfdw-convert-gmsh-to-foam.sh");
    }
    for (const auto& relative : required) {
        const auto path = root / relative;
        std::error_code ec;
        if (std::filesystem::is_symlink(path) || !std::filesystem::is_regular_file(path, ec)
            || ec || std::filesystem::file_size(path, ec) == 0 || ec)
            errors.emplace_back("Required Eulerian case file is missing, empty or unsafe: " + relative);
    }
    const auto control = readText(root / "system/controlDict");
    if (control.find("solver          multiphaseEuler;") == std::string::npos
        || control.find("application") != std::string::npos)
        errors.emplace_back("Foundation 14 controlDict must select solver multiphaseEuler without a legacy application entry.");
    if (control.find("#include \"cfdworkbenchEulerianDiagnostics\"") == std::string::npos)
        errors.emplace_back("controlDict does not include the Eulerian phase diagnostics.");
    const auto diagnostics = readText(root / "system/cfdworkbenchEulerianDiagnostics");
    if (diagnostics.find("fieldMinMax") != std::string::npos
        || diagnostics.find("type volFieldValue;") == std::string::npos
        || diagnostics.find("operation volIntegrate;") == std::string::npos)
        errors.emplace_back("Eulerian diagnostics must use supported volFieldValue phase-volume integration without fieldMinMax.");
    const auto fvSchemes = readText(root / "system/fvSchemes");
    const std::regex d2dt2Euler(R"(d2dt2Schemes\s*\{\s*default\s+Euler\s*;\s*\})");
    if (!std::regex_search(fvSchemes, d2dt2Euler))
        errors.emplace_back("Eulerian fvSchemes must contain d2dt2Schemes/default Euler for OpenFOAM Foundation 14.");
    const std::regex wallDistance(R"(wallDist\s*\{\s*method\s+(meshWave|Poisson|advectionDiffusion)\s*;\s*\})");
    if (!std::regex_search(fvSchemes, wallDistance))
        errors.emplace_back("Eulerian fvSchemes is missing a valid Foundation 14 wallDist method for RAS/LES turbulence models.");
    const auto pressureField = readText(root / "0/p_rgh");
    if (pressureField.find("dimensions      [1 -1 -2 0 0 0 0];") == std::string::npos
        || pressureField.find("dimensions      [0 2 -2 0 0 0 0];") != std::string::npos)
        errors.emplace_back("Eulerian 0/p_rgh must use Foundation 14 multiphaseEuler pressure dimensions [1 -1 -2 0 0 0 0] (Pa).");
    const auto turbulenceMarker = metadata.find("turbulence_model=");
    std::string selectedTurbulence = "laminar";
    if (turbulenceMarker != std::string::npos) {
        const auto start = turbulenceMarker + std::string("turbulence_model=").size();
        const auto end = metadata.find_first_of("\r\n", start);
        selectedTurbulence = metadata.substr(start, end == std::string::npos ? std::string::npos : end - start);
    }
    if (selectedTurbulence != "laminar") {
        const auto solution = readText(root / "system/fvSolution");
        std::string transported;
        if (selectedTurbulence == "kEpsilon" || selectedTurbulence == "RNGkEpsilon"
            || selectedTurbulence == "LaheyKEpsilon" || selectedTurbulence == "continuousGasKEpsilon"
            || selectedTurbulence == "mixtureKEpsilon") transported = "k|epsilon";
        else if (selectedTurbulence == "kOmegaSST" || selectedTurbulence == "kOmegaSSTSato") transported = "k|omega";
        else if (selectedTurbulence == "Smagorinsky" || selectedTurbulence == "SmagorinskyZhang") transported.clear();
        else if (selectedTurbulence == "kEqn" || selectedTurbulence == "NicenoKEqn"
            || selectedTurbulence == "continuousGasKEqn") transported = "k";
        const auto requiredFinalPattern = transported.empty()
            ? std::string{} : std::string("(\"") + transported + ").*Final\"";
        if (!requiredFinalPattern.empty() && solution.find(requiredFinalPattern) == std::string::npos)
            errors.emplace_back("Eulerian fvSolution is missing the selected model's phase-qualified final-iteration solver pattern (for example omega.waterFinal).");
    }
    const auto phaseProperties = readText(root / "constant/phaseProperties");
    const auto momentum = readText(root / "constant/momentumTransfer");
    const auto heat = readText(root / "constant/heatTransfer");
    if (phaseProperties.find("purePhaseModel") == std::string::npos
        || phaseProperties.find("diameterModel") == std::string::npos
        || phaseProperties.find("residualAlpha") == std::string::npos
        || phaseProperties.find("alphaMax") == std::string::npos)
        errors.emplace_back("phaseProperties is missing the native purePhaseModel, diameter, residualAlpha or alphaMax entries.");
    if (momentum.find("SchillerNaumann") == std::string::npos
        || momentum.find("constantCoefficient") == std::string::npos)
        errors.emplace_back("momentumTransfer is missing the selected drag or virtualMass model.");
    if (heat.find("RanzMarshall") == std::string::npos && metadata.find("heat_transfer=off") == std::string::npos)
        errors.emplace_back("heatTransfer is missing RanzMarshall for the enabled Eulerian energy model.");
    if (count >= 2 && count <= 64) {
        for (std::size_t i = 0; i < count; ++i) {
            const std::regex phasePattern("(?:^|\\n)phase\\." + std::to_string(i) + "=([A-Za-z_][A-Za-z0-9_.-]*)(?:\\n|$)");
            std::smatch phaseMatch;
            if (!std::regex_search(metadata, phaseMatch, phasePattern)) {
                errors.emplace_back("Eulerian metadata is missing a phase name at index " + std::to_string(i) + ".");
                continue;
            }
            const auto name = phaseMatch[1].str();
            std::vector<std::filesystem::path> phaseFiles = {
                "0/alpha." + name, "0/U." + name, "0/e." + name,
                "constant/physicalProperties." + name, "constant/momentumTransport." + name
            };
            if (selectedTurbulence == "kEpsilon" || selectedTurbulence == "RNGkEpsilon"
                || selectedTurbulence == "realizableKE" || selectedTurbulence == "LaheyKEpsilon"
                || selectedTurbulence == "continuousGasKEpsilon" || selectedTurbulence == "mixtureKEpsilon") {
                phaseFiles.emplace_back("0/k." + name); phaseFiles.emplace_back("0/epsilon." + name); phaseFiles.emplace_back("0/nut." + name);
            } else if (selectedTurbulence == "kOmega" || selectedTurbulence == "kOmega2006"
                || selectedTurbulence == "kOmegaSST" || selectedTurbulence == "kOmegaSSTSAS"
                || selectedTurbulence == "kOmegaSSTSato") {
                phaseFiles.emplace_back("0/k." + name); phaseFiles.emplace_back("0/omega." + name); phaseFiles.emplace_back("0/nut." + name);
            } else if (selectedTurbulence == "SpalartAllmaras") {
                phaseFiles.emplace_back("0/nuTilda." + name); phaseFiles.emplace_back("0/nut." + name);
            } else if (selectedTurbulence == "kEqn" || selectedTurbulence == "dynamicKEqn"
                || selectedTurbulence == "NicenoKEqn" || selectedTurbulence == "continuousGasKEqn") {
                phaseFiles.emplace_back("0/k." + name); phaseFiles.emplace_back("0/nut." + name);
            } else if (selectedTurbulence == "Smagorinsky" || selectedTurbulence == "WALE"
                || selectedTurbulence == "SmagorinskyZhang") {
                phaseFiles.emplace_back("0/nut." + name);
            }
            for (const auto& relative : phaseFiles) {
                const auto path = root / relative;
                if (!std::filesystem::is_regular_file(path) || std::filesystem::file_size(path) == 0)
                    errors.emplace_back("Required Eulerian per-phase file is missing: " + relative.generic_string());
            }
        }
    }
    for (const auto& relative : {std::filesystem::path("constant/phaseProperties"),
                                 std::filesystem::path("constant/momentumTransfer"),
                                 std::filesystem::path("constant/heatTransfer"),
                                 std::filesystem::path("system/controlDict"),
                                 std::filesystem::path("system/fvSchemes"),
                                 std::filesystem::path("system/fvSolution"),
                                 std::filesystem::path("0/p_rgh")}) {
        const auto content = readText(root / relative);
        if (!content.empty() && !balanced(content))
            errors.emplace_back("OpenFOAM dictionary delimiters are unbalanced: " + relative.generic_string());
    }
    return errors;
}

} // namespace cfdworkbench::openfoam
