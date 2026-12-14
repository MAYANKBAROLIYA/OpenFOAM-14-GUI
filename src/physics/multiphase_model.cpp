#include "physics/multiphase_model.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <map>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <set>

namespace cfdworkbench::physics {
namespace {

std::string encode(const std::string& value)
{
    std::string out;
    for (char ch : value) {
        if (ch == '\\') out += "\\\\";
        else if (ch == '\n') out += "\\n";
        else if (ch == '\r') out += "\\r";
        else out += ch;
    }
    return out;
}

std::string decode(const std::string& value)
{
    std::string out;
    bool escape = false;
    for (char ch : value) {
        if (!escape) {
            if (ch == '\\') escape = true;
            else out += ch;
            continue;
        }
        if (ch == '\\') out += '\\';
        else if (ch == 'n') out += '\n';
        else if (ch == 'r') out += '\r';
        else throw std::runtime_error("Invalid escape in multiphase project data.");
        escape = false;
    }
    if (escape) throw std::runtime_error("Incomplete escape in multiphase project data.");
    return out;
}

std::string number(double value)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(17) << value;
    return out.str();
}

std::map<std::string, std::string> parse(const std::string& serialized)
{
    std::map<std::string, std::string> values;
    std::istringstream input(serialized);
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty() || line.front() == '#') continue;
        const auto split = line.find('=');
        if (split == std::string::npos || split == 0)
            throw std::runtime_error("Malformed multiphase project data.");
        if (!values.emplace(line.substr(0, split), decode(line.substr(split + 1))).second)
            throw std::runtime_error("Duplicate key in multiphase project data.");
    }
    return values;
}

template<class T>
T readNumber(const std::map<std::string, std::string>& values, const std::string& key, T fallback)
{
    const auto it = values.find(key);
    if (it == values.end()) return fallback;
    std::size_t used = 0;
    const double parsed = std::stod(it->second, &used);
    if (used != it->second.size() || !std::isfinite(parsed))
        throw std::runtime_error("Invalid numeric multiphase setting: " + key);
    return static_cast<T>(parsed);
}

std::string readString(const std::map<std::string, std::string>& values,
                       const std::string& key, const std::string& fallback = {})
{
    const auto it = values.find(key);
    return it == values.end() ? fallback : it->second;
}

bool validWord(const std::string& value)
{
    static const std::regex pattern("^[A-Za-z_][A-Za-z0-9_.-]*$");
    return std::regex_match(value, pattern);
}

bool inUnitInterval(double value) { return std::isfinite(value) && value >= 0.0 && value <= 1.0; }

} // namespace

const char* physicsModelName(PhysicsModelKind model) noexcept
{
    switch (model) {
    case PhysicsModelKind::SinglePhase: return "singlePhase";
    case PhysicsModelKind::VOF: return "vof";
    case PhysicsModelKind::Eulerian: return "eulerian";
    }
    return "singlePhase";
}

PhysicsModelKind physicsModelFromName(const std::string& name)
{
    if (name.empty() || name == "singlePhase" || name == "single-phase") return PhysicsModelKind::SinglePhase;
    if (name == "vof") return PhysicsModelKind::VOF;
    if (name == "eulerian") return PhysicsModelKind::Eulerian;
    throw std::runtime_error("Unsupported physics model selection: " + name);
}

const char* vofAlphaBoundaryName(VofAlphaBoundaryType type) noexcept
{
    switch (type) {
    case VofAlphaBoundaryType::Automatic: return "automatic";
    case VofAlphaBoundaryType::ZeroGradient: return "zeroGradient";
    case VofAlphaBoundaryType::FixedValue: return "fixedValue";
    case VofAlphaBoundaryType::InletOutlet: return "inletOutlet";
    case VofAlphaBoundaryType::Symmetry: return "symmetry";
    case VofAlphaBoundaryType::Wedge: return "wedge";
    case VofAlphaBoundaryType::Empty: return "empty";
    case VofAlphaBoundaryType::VariableHeightFlowRate: return "variableHeightFlowRate";
    case VofAlphaBoundaryType::Cyclic: return "cyclic";
    case VofAlphaBoundaryType::PlaneProfile: return "planeProfile";
    }
    return "automatic";
}

const char* vofAlphaPatchRoleName(VofAlphaPatchRole role) noexcept
{
    switch (role) {
    case VofAlphaPatchRole::Automatic: return "automatic";
    case VofAlphaPatchRole::WaterInlet: return "waterInlet";
    case VofAlphaPatchRole::AirInlet: return "airInlet";
    case VofAlphaPatchRole::MixedInlet: return "mixedInlet";
    case VofAlphaPatchRole::Outlet: return "outlet";
    case VofAlphaPatchRole::Atmosphere: return "atmosphere";
    case VofAlphaPatchRole::Wall: return "wall";
    case VofAlphaPatchRole::Symmetry: return "symmetry";
    case VofAlphaPatchRole::Wedge: return "wedge";
    case VofAlphaPatchRole::Empty: return "empty";
    case VofAlphaPatchRole::Cyclic: return "cyclic";
    case VofAlphaPatchRole::Generic: return "generic";
    }
    return "automatic";
}

VofAlphaPatchRole vofAlphaPatchRoleFromName(const std::string& name)
{
    if (name.empty() || name == "automatic") return VofAlphaPatchRole::Automatic;
    if (name == "waterInlet") return VofAlphaPatchRole::WaterInlet;
    if (name == "airInlet") return VofAlphaPatchRole::AirInlet;
    if (name == "mixedInlet") return VofAlphaPatchRole::MixedInlet;
    if (name == "outlet") return VofAlphaPatchRole::Outlet;
    if (name == "atmosphere") return VofAlphaPatchRole::Atmosphere;
    if (name == "wall") return VofAlphaPatchRole::Wall;
    if (name == "symmetry") return VofAlphaPatchRole::Symmetry;
    if (name == "wedge") return VofAlphaPatchRole::Wedge;
    if (name == "empty") return VofAlphaPatchRole::Empty;
    if (name == "cyclic") return VofAlphaPatchRole::Cyclic;
    if (name == "generic") return VofAlphaPatchRole::Generic;
    throw std::runtime_error("Unsupported VOF alpha patch role: " + name);
}

std::vector<std::string> validateMultiphaseModelConfiguration(
    const MultiphaseModelConfiguration& c)
{
    std::vector<std::string> errors;
    if (c.schemaVersion != 1 && c.schemaVersion != 2)
        errors.emplace_back("Unsupported multiphase model data schema version.");
    if (c.model == PhysicsModelKind::SinglePhase) {
        if (!c.phases.empty()) errors.emplace_back("Single-phase model metadata must not contain multiphase phases.");
        return errors;
    }
    const std::size_t minimum = c.model == PhysicsModelKind::VOF ? 2U : 2U;
    if (c.phases.size() < minimum) errors.emplace_back("A multiphase model requires at least two phase definitions.");
    if (c.model == PhysicsModelKind::VOF && c.phases.size() != 2U)
        errors.emplace_back("Foundation 14 incompressibleVoF currently supports exactly two incompressible phases. Use incompressibleMultiphaseVoF as a separately verified future model for more phases.");
    std::set<std::string> names;
    for (const auto& phase : c.phases) {
        if (!validWord(phase.name)) errors.emplace_back("Phase names must be valid OpenFOAM words (letters, digits, underscore, dot or hyphen; not starting with a digit).");
        if (!names.insert(phase.name).second) errors.emplace_back("Phase names must be unique.");
        if (!std::isfinite(phase.density) || phase.density <= 0.0)
            errors.emplace_back("Every phase density must be finite and greater than zero.");
        if (!std::isfinite(phase.dynamicViscosity) || phase.dynamicViscosity <= 0.0)
            errors.emplace_back("Every phase dynamic viscosity must be finite and greater than zero.");
        if (c.model == PhysicsModelKind::Eulerian) {
            if (!inUnitInterval(phase.initialVolumeFraction))
                errors.emplace_back("Eulerian initial phase volume fractions must lie in [0,1].");
            if (!std::isfinite(phase.diameter) || phase.diameter <= 0.0)
                errors.emplace_back("Eulerian phase diameters must be finite and positive.");
            if (!std::isfinite(phase.residualAlpha) || phase.residualAlpha <= 0.0 || phase.residualAlpha >= 1.0)
                errors.emplace_back("Eulerian residualAlpha must lie strictly between 0 and 1.");
            if (!std::isfinite(phase.alphaMax) || phase.alphaMax <= 0.0 || phase.alphaMax > 1.0
                || phase.alphaMax <= phase.residualAlpha)
                errors.emplace_back("Eulerian alphaMax must exceed residualAlpha and lie in (0,1].");
            if (!std::isfinite(phase.molecularWeight) || phase.molecularWeight <= 0.0
                || !std::isfinite(phase.specificHeat) || phase.specificHeat <= 0.0
                || !std::isfinite(phase.prandtl) || phase.prandtl <= 0.0)
                errors.emplace_back("Eulerian thermophysical molecular weight, specific heat and Prandtl number must be finite and positive.");
            if (!std::isfinite(phase.initialEnergy) || !std::isfinite(phase.formationEnthalpy))
                errors.emplace_back("Eulerian initial phase energy and formation enthalpy must be finite (J/kg).");
            if (!inUnitInterval(phase.minPartlyContinuousAlpha)
                || !inUnitInterval(phase.minFullyContinuousAlpha)
                || phase.minFullyContinuousAlpha <= phase.minPartlyContinuousAlpha)
                errors.emplace_back("Eulerian phase blending thresholds must satisfy 0 <= minPartlyContinuousAlpha < minFullyContinuousAlpha <= 1.");
            if (!inUnitInterval(phase.heatMinPartlyContinuousAlpha)
                || !inUnitInterval(phase.heatMinFullyContinuousAlpha)
                || phase.heatMinFullyContinuousAlpha <= phase.heatMinPartlyContinuousAlpha)
                errors.emplace_back("Eulerian heat-transfer blending thresholds must satisfy 0 <= minPartlyContinuousAlpha < minFullyContinuousAlpha <= 1.");
            if (phase.equationOfState != "rhoConst" && phase.equationOfState != "perfectGas")
                errors.emplace_back("Eulerian equation of state must be rhoConst or perfectGas in this milestone.");
        }
    }
    if (c.model == PhysicsModelKind::Eulerian) {
        double alphaSum = 0.0;
        for (const auto& phase : c.phases) alphaSum += phase.initialVolumeFraction;
        if (std::abs(alphaSum - 1.0) > 1.0e-8)
            errors.emplace_back("Eulerian initial phase volume fractions must sum to 1 within 1e-8.");
        if (c.dragModel != "SchillerNaumann")
            errors.emplace_back("The Eulerian milestone currently supports the Foundation 14 SchillerNaumann drag model only.");
        if (c.virtualMassModel != "constantCoefficient")
            errors.emplace_back("The Eulerian milestone currently supports the Foundation 14 constantCoefficient virtual-mass model only.");
        if (c.enableHeatTransfer && c.heatTransferModel != "RanzMarshall")
            errors.emplace_back("The Eulerian milestone currently supports the Foundation 14 RanzMarshall heat-transfer model only.");
        if (!std::isfinite(c.virtualMassCoefficient) || c.virtualMassCoefficient < 0.0 || c.virtualMassCoefficient > 10.0)
            errors.emplace_back("Eulerian virtual-mass coefficient must be finite and lie in [0,10].");
        if (!std::isfinite(c.segregatedDragM) || c.segregatedDragM <= 0.0
            || !std::isfinite(c.segregatedDragN) || c.segregatedDragN <= 0.0)
            errors.emplace_back("Eulerian segregated drag blending coefficients m and n must be finite and positive.");
        if (!std::isfinite(c.heatTransferResidualAlpha)
            || c.heatTransferResidualAlpha <= 0.0 || c.heatTransferResidualAlpha >= 1.0)
            errors.emplace_back("Eulerian heat-transfer residualAlpha must lie strictly between 0 and 1.");
        if (c.eulerianAlphaSubCycles == 0 || c.eulerianAlphaSubCycles > 100
            || c.eulerianAlphaCorrectors == 0 || c.eulerianAlphaCorrectors > 100
            || c.eulerianMulesIterations == 0 || c.eulerianMulesIterations > 1000
            || c.nEnergyCorrectors == 0 || c.nEnergyCorrectors > 100)
            errors.emplace_back("Eulerian alpha sub-cycles/correctors, MULES iterations and energy correctors must be within supported positive ranges.");
        if (!std::isfinite(c.eulerianMulesTolerance) || c.eulerianMulesTolerance < 0.0
            || !std::isfinite(c.eulerianMulesCorrRelax) || c.eulerianMulesCorrRelax < 0.0 || c.eulerianMulesCorrRelax > 1.0
            || !std::isfinite(c.eulerianVDotResidualAlpha) || c.eulerianVDotResidualAlpha < 0.0
            || !inUnitInterval(c.eulerianMulesExtremaCoeff)
            || !inUnitInterval(c.eulerianMulesBoundaryExtremaCoeff)
            || !inUnitInterval(c.eulerianMulesSmoothingCoeff))
            errors.emplace_back("Eulerian MULES controls must be finite; relaxation and limiter coefficients must lie in [0,1], and tolerances cannot be negative.");
        const auto validEnergySolver = c.energySolver == "smoothSolver" || c.energySolver == "PBiCGStab"
            || c.energySolver == "PBiCG" || c.energySolver == "PCG" || c.energySolver == "GAMG";
        if (!validEnergySolver) errors.emplace_back("Unsupported Eulerian energy linear solver selection.");
        if (c.energySolver == "smoothSolver" && c.energySmoother != "symGaussSeidel"
            && c.energySmoother != "GaussSeidel" && c.energySmoother != "Jacobi")
            errors.emplace_back("Unsupported smoother for the selected Eulerian smoothSolver energy equation.");
        if (c.energySolver == "GAMG" && c.energySmoother != "GaussSeidel"
            && c.energySmoother != "DIC" && c.energySmoother != "DICGaussSeidel"
            && c.energySmoother != "FDIC" && c.energySmoother != "symGaussSeidel")
            errors.emplace_back("Unsupported smoother for the selected Eulerian GAMG energy equation.");
        if (!std::isfinite(c.energyTolerance) || c.energyTolerance <= 0.0
            || !std::isfinite(c.energyRelTol) || c.energyRelTol < 0.0 || c.energyRelTol > 1.0)
            errors.emplace_back("Eulerian energy solver tolerance must be positive and relTol must lie in [0,1].");
        if (!std::isfinite(c.referencePressure) || c.referencePressure <= 0.0)
            errors.emplace_back("Eulerian reference p_rgh pressure must be finite and greater than zero (Pa).");
        if (c.enableSurfaceTension && (!std::isfinite(c.surfaceTension) || c.surfaceTension < 0.0))
            errors.emplace_back("Eulerian surface tension must be finite and non-negative.");
    }
    if (c.model == PhysicsModelKind::VOF) {
        if (!std::isfinite(c.vofInitialPressure))
            errors.emplace_back("VOF initial p_rgh pressure must be finite (Pa).");
        if (!std::isfinite(c.surfaceTension) || c.surfaceTension < 0.0)
            errors.emplace_back("VOF surface tension must be finite and non-negative.");
        if (!inUnitInterval(c.initialAlpha) || !inUnitInterval(c.backgroundAlpha) || !inUnitInterval(c.boxAlpha))
            errors.emplace_back("VOF initial volume fractions must lie in [0, 1].");
        if (c.initialFieldMode == VofInitialFieldMode::Box) {
            for (std::size_t i = 0; i < 3; ++i) {
                if (!std::isfinite(c.boxMinimum[i]) || !std::isfinite(c.boxMaximum[i])
                    || c.boxMaximum[i] <= c.boxMinimum[i])
                    errors.emplace_back("VOF box-region maximum coordinates must exceed minimum coordinates on every axis.");
            }
        }
        if (c.initialFieldMode == VofInitialFieldMode::HorizontalLevel
            && !std::isfinite(c.freeSurfaceLevel))
            errors.emplace_back("VOF horizontal free-surface level must be finite.");
        if (c.initialFieldMode == VofInitialFieldMode::Plane) {
            double normalMagnitudeSquared = 0.0;
            for (std::size_t i = 0; i < 3; ++i) {
                if (!std::isfinite(c.planePoint[i]) || !std::isfinite(c.planeNormal[i]))
                    errors.emplace_back("VOF arbitrary-plane point and normal components must be finite.");
                normalMagnitudeSquared += c.planeNormal[i]*c.planeNormal[i];
            }
            if (!std::isfinite(normalMagnitudeSquared) || normalMagnitudeSquared <= 1.0e-24)
                errors.emplace_back("VOF arbitrary-plane normal must be non-zero.");
        }
        std::set<std::string> alphaPatchNames;
        for (const auto& patch : c.alphaBoundaryConditions) {
            if (!validWord(patch.patchName)) errors.emplace_back("VOF alpha boundary patch names must be valid OpenFOAM words.");
            if (!alphaPatchNames.insert(patch.patchName).second)
                errors.emplace_back("VOF alpha boundary patches must not be configured more than once.");
            if (!inUnitInterval(patch.value) || !inUnitInterval(patch.inletValue))
                errors.emplace_back("VOF alpha patch values must lie in [0, 1].");
            if (!inUnitInterval(patch.lowerBound) || !inUnitInterval(patch.upperBound)
                || patch.lowerBound > patch.upperBound)
                errors.emplace_back("VOF variable-height flow-rate bounds must satisfy 0 <= lowerBound <= upperBound <= 1.");
            if (patch.type == VofAlphaBoundaryType::PlaneProfile
                && patch.role != VofAlphaPatchRole::MixedInlet)
                errors.emplace_back("The plane-profile alpha boundary condition is reserved for a mixed-height inlet role.");
            if (patch.role == VofAlphaPatchRole::MixedInlet
                && c.initialFieldMode != VofInitialFieldMode::HorizontalLevel
                && c.initialFieldMode != VofInitialFieldMode::Plane)
                errors.emplace_back("A mixed-height inlet requires horizontal-level or arbitrary-plane initialisation.");
            if ((patch.type == VofAlphaBoundaryType::Empty || patch.role == VofAlphaPatchRole::Empty)
                && patch.type != VofAlphaBoundaryType::Automatic && patch.type != VofAlphaBoundaryType::Empty)
                errors.emplace_back("An empty patch role must use the empty alpha constraint condition.");
        }
        if (c.alphaCorrectors == 0 || c.alphaCorrectors > 100 || c.alphaSubCycles == 0 || c.alphaSubCycles > 100
            || c.mulesIterations == 0 || c.mulesIterations > 1000)
            errors.emplace_back("VOF alpha/MULES corrector and iteration counts must be within supported positive ranges.");
        if (!std::isfinite(c.mulesTolerance) || c.mulesTolerance < 0.0
            || !inUnitInterval(c.mulesExtremaCoeff)
            || !inUnitInterval(c.mulesBoundaryExtremaCoeff)
            || !inUnitInterval(c.mulesSmoothingCoeff)
            || !std::isfinite(c.maxAlphaCo) || c.maxAlphaCo <= 0.0
            || !std::isfinite(c.interfaceCompressionCoefficient)
            || c.interfaceCompressionCoefficient < 0.0 || c.interfaceCompressionCoefficient > 10.0)
            errors.emplace_back("VOF MULES tolerance must be non-negative, limiter coefficients must lie in [0,1], maxAlphaCo must be positive and interface-compression coefficient must lie in [0,10].");
        if (c.vofAlphaSolver != "smoothSolver" && c.vofAlphaSolver != "PBiCGStab"
            && c.vofAlphaSolver != "PBiCG" && c.vofAlphaSolver != "PCG" && c.vofAlphaSolver != "GAMG")
            errors.emplace_back("Unsupported VOF alpha linear solver selection.");
        if (c.vofAlphaSolver == "smoothSolver" && c.vofAlphaSmoother != "symGaussSeidel"
            && c.vofAlphaSmoother != "GaussSeidel" && c.vofAlphaSmoother != "Jacobi")
            errors.emplace_back("Unsupported smoother for the selected VOF alpha smoothSolver.");
        if (!std::isfinite(c.vofAlphaTolerance) || c.vofAlphaTolerance <= 0.0
            || !std::isfinite(c.vofAlphaRelTol) || c.vofAlphaRelTol < 0.0 || c.vofAlphaRelTol > 1.0)
            errors.emplace_back("VOF alpha solver tolerance must be positive and relTol must lie in [0,1].");
    }
    return errors;
}

std::string serializeMultiphaseModelConfiguration(const MultiphaseModelConfiguration& c)
{
    const auto issues = validateMultiphaseModelConfiguration(c);
    if (!issues.empty()) throw std::runtime_error(issues.front());
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "schema=" << c.schemaVersion << '\n'
        << "model=" << physicsModelName(c.model) << '\n'
        << "phase_count=" << c.phases.size() << '\n';
    for (std::size_t i = 0; i < c.phases.size(); ++i) {
        out << "phase." << i << ".name=" << encode(c.phases[i].name) << '\n'
            << "phase." << i << ".rho=" << number(c.phases[i].density) << '\n'
            << "phase." << i << ".mu=" << number(c.phases[i].dynamicViscosity) << '\n'
            << "phase." << i << ".alpha=" << number(c.phases[i].initialVolumeFraction) << '\n'
            << "phase." << i << ".diameter=" << number(c.phases[i].diameter) << '\n'
            << "phase." << i << ".residualAlpha=" << number(c.phases[i].residualAlpha) << '\n'
            << "phase." << i << ".alphaMax=" << number(c.phases[i].alphaMax) << '\n'
            << "phase." << i << ".molecularWeight=" << number(c.phases[i].molecularWeight) << '\n'
            << "phase." << i << ".specificHeat=" << number(c.phases[i].specificHeat) << '\n'
            << "phase." << i << ".prandtl=" << number(c.phases[i].prandtl) << '\n'
            << "phase." << i << ".initialEnergy=" << number(c.phases[i].initialEnergy) << '\n'
            << "phase." << i << ".formationEnthalpy=" << number(c.phases[i].formationEnthalpy) << '\n'
            << "phase." << i << ".minFullyContinuousAlpha=" << number(c.phases[i].minFullyContinuousAlpha) << '\n'
            << "phase." << i << ".minPartlyContinuousAlpha=" << number(c.phases[i].minPartlyContinuousAlpha) << '\n'
            << "phase." << i << ".heatMinFullyContinuousAlpha=" << number(c.phases[i].heatMinFullyContinuousAlpha) << '\n'
            << "phase." << i << ".heatMinPartlyContinuousAlpha=" << number(c.phases[i].heatMinPartlyContinuousAlpha) << '\n'
            << "phase." << i << ".equationOfState=" << encode(c.phases[i].equationOfState) << '\n';
    }
    out << "sigma=" << number(c.surfaceTension) << '\n'
        << "vof.initialPressurePa=" << number(c.vofInitialPressure) << '\n'
        << "gravity.x=" << number(c.gravity[0]) << '\n'
        << "gravity.y=" << number(c.gravity[1]) << '\n'
        << "gravity.z=" << number(c.gravity[2]) << '\n'
        << "initial.mode="
        << (c.initialFieldMode == VofInitialFieldMode::Box ? "box" :
            c.initialFieldMode == VofInitialFieldMode::HorizontalLevel ? "horizontalLevel" :
            c.initialFieldMode == VofInitialFieldMode::Plane ? "plane" : "uniform") << '\n'
        << "initial.alpha=" << number(c.initialAlpha) << '\n'
        << "initial.background=" << number(c.backgroundAlpha) << '\n'
        << "initial.boxAlpha=" << number(c.boxAlpha) << '\n'
        << "initial.freeSurfaceLevel=" << number(c.freeSurfaceLevel) << '\n'
        << "initial.waterOnNegativeSide=" << (c.waterOnNegativePlaneSide ? "1" : "0") << '\n';
    for (std::size_t i = 0; i < 3; ++i) {
        out << "initial.planePoint." << i << '=' << number(c.planePoint[i]) << '\n'
            << "initial.planeNormal." << i << '=' << number(c.planeNormal[i]) << '\n';
    }
    for (std::size_t i = 0; i < 3; ++i) {
        out << "initial.boxMin." << i << '=' << number(c.boxMinimum[i]) << '\n'
            << "initial.boxMax." << i << '=' << number(c.boxMaximum[i]) << '\n';
    }
    out << "alpha.correctors=" << c.alphaCorrectors << '\n'
        << "alpha.subCycles=" << c.alphaSubCycles << '\n'
        << "mules.iterations=" << c.mulesIterations << '\n'
        << "mules.tolerance=" << number(c.mulesTolerance) << '\n'
        << "mules.correction=" << (c.mulesCorrection ? "1" : "0") << '\n'
        << "vof.alphaApplyPrevCorr=" << (c.alphaApplyPrevCorr ? "1" : "0") << '\n'
        << "mules.globalBounds=" << (c.mulesGlobalBounds ? "1" : "0") << '\n'
        << "mules.extremaCoeff=" << number(c.mulesExtremaCoeff) << '\n'
        << "mules.boundaryExtremaCoeff=" << number(c.mulesBoundaryExtremaCoeff) << '\n'
        << "mules.smoothingCoeff=" << number(c.mulesSmoothingCoeff) << '\n'
        << "vof.interfaceCompressionCoefficient=" << number(c.interfaceCompressionCoefficient) << '\n'
        << "vof.alphaSolver=" << encode(c.vofAlphaSolver) << '\n'
        << "vof.alphaSmoother=" << encode(c.vofAlphaSmoother) << '\n'
        << "vof.alphaTolerance=" << number(c.vofAlphaTolerance) << '\n'
        << "vof.alphaRelTol=" << number(c.vofAlphaRelTol) << '\n'
        << "maxAlphaCo=" << number(c.maxAlphaCo) << '\n'
        << "eulerian.dragModel=" << encode(c.dragModel) << '\n'
        << "eulerian.virtualMassModel=" << encode(c.virtualMassModel) << '\n'
        << "eulerian.heatTransferModel=" << encode(c.heatTransferModel) << '\n'
        << "eulerian.virtualMassCoefficient=" << number(c.virtualMassCoefficient) << '\n'
        << "eulerian.segregatedDragM=" << number(c.segregatedDragM) << '\n'
        << "eulerian.segregatedDragN=" << number(c.segregatedDragN) << '\n'
        << "eulerian.heatTransferResidualAlpha=" << number(c.heatTransferResidualAlpha) << '\n'
        << "eulerian.alphaCorrectors=" << c.eulerianAlphaCorrectors << '\n'
        << "eulerian.alphaSubCycles=" << c.eulerianAlphaSubCycles << '\n'
        << "eulerian.mulesCorrection=" << (c.eulerianMulesCorrection ? "1" : "0") << '\n'
        << "eulerian.mulesCorrRelax=" << number(c.eulerianMulesCorrRelax) << '\n'
        << "eulerian.vDotResidualAlpha=" << number(c.eulerianVDotResidualAlpha) << '\n'
        << "eulerian.mulesIterations=" << c.eulerianMulesIterations << '\n'
        << "eulerian.mulesTolerance=" << number(c.eulerianMulesTolerance) << '\n'
        << "eulerian.mulesGlobalBounds=" << (c.eulerianMulesGlobalBounds ? "1" : "0") << '\n'
        << "eulerian.mulesExtremaCoeff=" << number(c.eulerianMulesExtremaCoeff) << '\n'
        << "eulerian.mulesBoundaryExtremaCoeff=" << number(c.eulerianMulesBoundaryExtremaCoeff) << '\n'
        << "eulerian.mulesSmoothingCoeff=" << number(c.eulerianMulesSmoothingCoeff) << '\n'
        << "eulerian.clip=" << (c.eulerianClip ? "1" : "0") << '\n'
        << "eulerian.energySolver=" << encode(c.energySolver) << '\n'
        << "eulerian.energySmoother=" << encode(c.energySmoother) << '\n'
        << "eulerian.energyTolerance=" << number(c.energyTolerance) << '\n'
        << "eulerian.energyRelTol=" << number(c.energyRelTol) << '\n'
        << "eulerian.momentumPredictor=" << (c.predictMomentum ? "1" : "0") << '\n'
        << "eulerian.faceMomentum=" << (c.faceMomentum ? "1" : "0") << '\n'
        << "eulerian.dragCorrection=" << (c.dragCorrection ? "1" : "0") << '\n'
        << "eulerian.nEnergyCorrectors=" << c.nEnergyCorrectors << '\n'
        << "eulerian.virtualMassDdtCorrection.legacy=" << (c.virtualMassDdtCorrection ? "1" : "0") << '\n'
        << "eulerian.referencePressurePa=" << number(c.referencePressure) << '\n'
        << "eulerian.enableHeatTransfer=" << (c.enableHeatTransfer ? "1" : "0") << '\n'
        << "eulerian.enableSurfaceTension=" << (c.enableSurfaceTension ? "1" : "0") << '\n'
        << "alpha.patch.count=" << c.alphaBoundaryConditions.size() << '\n';
    for (std::size_t i = 0; i < c.alphaBoundaryConditions.size(); ++i) {
        const auto& patch = c.alphaBoundaryConditions[i];
        out << "alpha.patch." << i << ".name=" << encode(patch.patchName) << '\n'
            << "alpha.patch." << i << ".type=" << vofAlphaBoundaryName(patch.type) << '\n'
            << "alpha.patch." << i << ".role=" << vofAlphaPatchRoleName(patch.role) << '\n'
            << "alpha.patch." << i << ".value=" << number(patch.value) << '\n'
            << "alpha.patch." << i << ".inlet=" << number(patch.inletValue) << '\n'
            << "alpha.patch." << i << ".lowerBound=" << number(patch.lowerBound) << '\n'
            << "alpha.patch." << i << ".upperBound=" << number(patch.upperBound) << '\n';
    }
    return out.str();
}

MultiphaseModelConfiguration deserializeMultiphaseModelConfiguration(const std::string& serialized)
{
    const auto values = parse(serialized);
    MultiphaseModelConfiguration c;
    c.schemaVersion = readNumber<int>(values, "schema", 1);
    if (c.schemaVersion != 1 && c.schemaVersion != 2)
        throw std::runtime_error("Unsupported multiphase model data schema version.");
    // Migrate older serialized model settings on the next save.
    c.schemaVersion = 2;
    c.model = physicsModelFromName(readString(values, "model", "singlePhase"));
    const auto count = readNumber<unsigned>(values, "phase_count", 0U);
    if (count > 64U) throw std::runtime_error("Multiphase project data contains too many phases.");
    c.phases.clear();
    for (unsigned i = 0; i < count; ++i) {
        const auto prefix = "phase." + std::to_string(i) + ".";
        PhaseMaterialProperties phase;
        phase.name = readString(values, prefix + "name");
        phase.density = readNumber<double>(values, prefix + "rho", 1000.0);
        phase.dynamicViscosity = readNumber<double>(values, prefix + "mu", 1.0e-3);
        phase.initialVolumeFraction = readNumber<double>(values, prefix + "alpha", 0.5);
        phase.diameter = readNumber<double>(values, prefix + "diameter", 1.0e-3);
        phase.residualAlpha = readNumber<double>(values, prefix + "residualAlpha", 1.0e-6);
        phase.alphaMax = readNumber<double>(values, prefix + "alphaMax", 1.0);
        phase.molecularWeight = readNumber<double>(values, prefix + "molecularWeight", 28.97);
        phase.specificHeat = readNumber<double>(values, prefix + "specificHeat", 1007.0);
        phase.prandtl = readNumber<double>(values, prefix + "prandtl", 0.7);
        phase.initialEnergy = readNumber<double>(values, prefix + "initialEnergy", 0.0);
        phase.formationEnthalpy = readNumber<double>(values, prefix + "formationEnthalpy", 0.0);
        phase.minFullyContinuousAlpha = readNumber<double>(values, prefix + "minFullyContinuousAlpha", 0.7);
        phase.minPartlyContinuousAlpha = readNumber<double>(values, prefix + "minPartlyContinuousAlpha", 0.3);
        phase.heatMinFullyContinuousAlpha = readNumber<double>(values, prefix + "heatMinFullyContinuousAlpha", 1.0);
        phase.heatMinPartlyContinuousAlpha = readNumber<double>(values, prefix + "heatMinPartlyContinuousAlpha", 0.0);
        phase.equationOfState = readString(values, prefix + "equationOfState", "rhoConst");
        c.phases.push_back(std::move(phase));
    }
    c.surfaceTension = readNumber<double>(values, "sigma", 0.07);
    c.gravity = {readNumber<double>(values, "gravity.x", 0.0),
                 readNumber<double>(values, "gravity.y", 0.0),
                 readNumber<double>(values, "gravity.z", -9.81)};
    const auto initialMode = readString(values, "initial.mode", "uniform");
    if (initialMode == "box") c.initialFieldMode = VofInitialFieldMode::Box;
    else if (initialMode == "horizontalLevel") c.initialFieldMode = VofInitialFieldMode::HorizontalLevel;
    else if (initialMode == "plane") c.initialFieldMode = VofInitialFieldMode::Plane;
    else if (initialMode == "uniform") c.initialFieldMode = VofInitialFieldMode::Uniform;
    else throw std::runtime_error("Unsupported VOF initial-field mode: " + initialMode);
    c.initialAlpha = readNumber<double>(values, "initial.alpha", 1.0);
    c.backgroundAlpha = readNumber<double>(values, "initial.background", 0.0);
    c.boxAlpha = readNumber<double>(values, "initial.boxAlpha", 1.0);
    c.freeSurfaceLevel = readNumber<double>(values, "initial.freeSurfaceLevel", 0.0);
    c.waterOnNegativePlaneSide = readNumber<int>(values, "initial.waterOnNegativeSide", 1) != 0;
    for (std::size_t i = 0; i < 3; ++i) {
        c.planePoint[i] = readNumber<double>(values, "initial.planePoint." + std::to_string(i), 0.0);
        c.planeNormal[i] = readNumber<double>(values, "initial.planeNormal." + std::to_string(i), i == 2 ? 1.0 : 0.0);
    }
    const auto pressurePa = values.find("vof.initialPressurePa");
    if (pressurePa != values.end()) {
        c.vofInitialPressure = readNumber<double>(values, "vof.initialPressurePa", 0.0);
    } else {
        // Version-1 projects stored the VOF p_rgh input as kinematic pressure.
        // Foundation 14 incompressibleVoF constructs p_rgh with dimensions::pressure,
        // so migrate the legacy value to Pa using the initial mixture density.
        const double legacyKinematicPressure = readNumber<double>(values, "vof.initialKinematicPressure", 0.0);
        const double alphaForInitialDensity = c.initialFieldMode == VofInitialFieldMode::Box
            ? c.backgroundAlpha : c.initialAlpha;
        const double rho1 = c.phases.size() > 0 ? c.phases[0].density : 1.0;
        const double rho2 = c.phases.size() > 1 ? c.phases[1].density : 1.0;
        const double initialMixtureDensity = alphaForInitialDensity*rho1 + (1.0-alphaForInitialDensity)*rho2;
        c.vofInitialPressure = legacyKinematicPressure*initialMixtureDensity;
    }
    for (std::size_t i = 0; i < 3; ++i) {
        c.boxMinimum[i] = readNumber<double>(values, "initial.boxMin." + std::to_string(i), 0.0);
        c.boxMaximum[i] = readNumber<double>(values, "initial.boxMax." + std::to_string(i), 1.0);
    }
    c.alphaCorrectors = readNumber<unsigned>(values, "alpha.correctors", 2U);
    c.alphaSubCycles = readNumber<unsigned>(values, "alpha.subCycles", 1U);
    c.mulesIterations = readNumber<unsigned>(values, "mules.iterations", 10U);
    c.mulesTolerance = readNumber<double>(values, "mules.tolerance", 1.0e-2);
    c.mulesCorrection = readNumber<int>(values, "mules.correction", 1) != 0;
    c.alphaApplyPrevCorr = readNumber<int>(values, "vof.alphaApplyPrevCorr", 0) != 0;
    c.mulesGlobalBounds = readNumber<int>(values, "mules.globalBounds", 0) != 0;
    c.mulesExtremaCoeff = readNumber<double>(values, "mules.extremaCoeff", 0.0);
    c.mulesBoundaryExtremaCoeff = readNumber<double>(values, "mules.boundaryExtremaCoeff", 0.0);
    c.mulesSmoothingCoeff = readNumber<double>(values, "mules.smoothingCoeff", 0.0);
    c.interfaceCompressionCoefficient = readNumber<double>(values, "vof.interfaceCompressionCoefficient", 1.0);
    c.vofAlphaSolver = readString(values, "vof.alphaSolver", "smoothSolver");
    c.vofAlphaSmoother = readString(values, "vof.alphaSmoother", "symGaussSeidel");
    c.vofAlphaTolerance = readNumber<double>(values, "vof.alphaTolerance", 1.0e-8);
    c.vofAlphaRelTol = readNumber<double>(values, "vof.alphaRelTol", 0.0);
    c.maxAlphaCo = readNumber<double>(values, "maxAlphaCo", 1.0);
    c.dragModel = readString(values, "eulerian.dragModel", "SchillerNaumann");
    c.virtualMassModel = readString(values, "eulerian.virtualMassModel", "constantCoefficient");
    c.heatTransferModel = readString(values, "eulerian.heatTransferModel", "RanzMarshall");
    c.virtualMassCoefficient = readNumber<double>(values, "eulerian.virtualMassCoefficient", 0.5);
    c.segregatedDragM = readNumber<double>(values, "eulerian.segregatedDragM", 0.5);
    c.segregatedDragN = readNumber<double>(values, "eulerian.segregatedDragN", 8.0);
    c.heatTransferResidualAlpha = readNumber<double>(values, "eulerian.heatTransferResidualAlpha", 1.0e-4);
    c.eulerianAlphaCorrectors = readNumber<unsigned>(values, "eulerian.alphaCorrectors", 1U);
    c.eulerianAlphaSubCycles = readNumber<unsigned>(values, "eulerian.alphaSubCycles", 2U);
    c.eulerianMulesCorrection = readNumber<int>(values, "eulerian.mulesCorrection", 0) != 0;
    c.eulerianMulesCorrRelax = readNumber<double>(values, "eulerian.mulesCorrRelax", 0.5);
    c.eulerianVDotResidualAlpha = readNumber<double>(values, "eulerian.vDotResidualAlpha", 1.0e-4);
    c.eulerianMulesIterations = readNumber<unsigned>(values, "eulerian.mulesIterations", 3U);
    c.eulerianMulesTolerance = readNumber<double>(values, "eulerian.mulesTolerance", 0.0);
    c.eulerianMulesGlobalBounds = readNumber<int>(values, "eulerian.mulesGlobalBounds", 0) != 0;
    c.eulerianMulesExtremaCoeff = readNumber<double>(values, "eulerian.mulesExtremaCoeff", 0.0);
    c.eulerianMulesBoundaryExtremaCoeff = readNumber<double>(values, "eulerian.mulesBoundaryExtremaCoeff", 0.0);
    c.eulerianMulesSmoothingCoeff = readNumber<double>(values, "eulerian.mulesSmoothingCoeff", 0.0);
    c.eulerianClip = readNumber<int>(values, "eulerian.clip", 1) != 0;
    c.energySolver = readString(values, "eulerian.energySolver", "smoothSolver");
    c.energySmoother = readString(values, "eulerian.energySmoother", "symGaussSeidel");
    c.energyTolerance = readNumber<double>(values, "eulerian.energyTolerance", 1.0e-8);
    c.energyRelTol = readNumber<double>(values, "eulerian.energyRelTol", 0.1);
    c.predictMomentum = readNumber<int>(values, "eulerian.momentumPredictor", 0) != 0;
    c.faceMomentum = readNumber<int>(values, "eulerian.faceMomentum", 0) != 0;
    c.virtualMassDdtCorrection = readNumber<int>(values, "eulerian.virtualMassDdtCorrection.legacy", 1) != 0;
    c.dragCorrection = readNumber<int>(values, "eulerian.dragCorrection", 1) != 0;
    c.nEnergyCorrectors = readNumber<unsigned>(values, "eulerian.nEnergyCorrectors", 1U);
    c.referencePressure = readNumber<double>(values, "eulerian.referencePressurePa", 101325.0);
    c.enableHeatTransfer = readNumber<int>(values, "eulerian.enableHeatTransfer", 1) != 0;
    c.enableSurfaceTension = readNumber<int>(values, "eulerian.enableSurfaceTension", 0) != 0;
    const auto patchCount = readNumber<unsigned>(values, "alpha.patch.count", 0U);
    if (patchCount > 10000U) throw std::runtime_error("Multiphase project data contains too many alpha boundary definitions.");
    for (unsigned i = 0; i < patchCount; ++i) {
        const auto prefix = "alpha.patch." + std::to_string(i) + ".";
        VofPatchBoundaryCondition patch;
        patch.patchName = readString(values, prefix + "name");
        const auto type = readString(values, prefix + "type", "automatic");
        if (type == "automatic") patch.type = VofAlphaBoundaryType::Automatic;
        else if (type == "zeroGradient") patch.type = VofAlphaBoundaryType::ZeroGradient;
        else if (type == "fixedValue") patch.type = VofAlphaBoundaryType::FixedValue;
        else if (type == "inletOutlet") patch.type = VofAlphaBoundaryType::InletOutlet;
        else if (type == "symmetry") patch.type = VofAlphaBoundaryType::Symmetry;
        else if (type == "wedge") patch.type = VofAlphaBoundaryType::Wedge;
        else if (type == "empty") patch.type = VofAlphaBoundaryType::Empty;
        else if (type == "variableHeightFlowRate") patch.type = VofAlphaBoundaryType::VariableHeightFlowRate;
        else if (type == "cyclic") patch.type = VofAlphaBoundaryType::Cyclic;
        else if (type == "planeProfile") patch.type = VofAlphaBoundaryType::PlaneProfile;
        else throw std::runtime_error("Unsupported VOF alpha boundary type: " + type);
        patch.role = vofAlphaPatchRoleFromName(readString(values, prefix + "role", "automatic"));
        patch.value = readNumber<double>(values, prefix + "value", 1.0);
        patch.inletValue = readNumber<double>(values, prefix + "inlet", 1.0);
        patch.lowerBound = readNumber<double>(values, prefix + "lowerBound", 0.0);
        patch.upperBound = readNumber<double>(values, prefix + "upperBound", 1.0);
        c.alphaBoundaryConditions.push_back(std::move(patch));
    }
    const auto issues = validateMultiphaseModelConfiguration(c);
    if (!issues.empty()) throw std::runtime_error(issues.front());
    return c;
}

} // namespace cfdworkbench::physics
