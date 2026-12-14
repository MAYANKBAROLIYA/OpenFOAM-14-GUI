#pragma once

#include <array>
#include <string>
#include <vector>

namespace cfdworkbench::physics {

enum class PhysicsModelKind { SinglePhase, VOF, Eulerian };

struct PhaseMaterialProperties {
    std::string name;
    double density = 1000.0;          // kg/m3
    double dynamicViscosity = 1.0e-3; // Pa.s
    // Foundation 14 multiphaseEuler phase-model and thermophysical inputs.
    double initialVolumeFraction = 0.5;
    double diameter = 1.0e-3;       // m, constant diameterModel default
    double residualAlpha = 1.0e-6;
    double alphaMax = 1.0;          // native phaseModel alphaMax (packing limit)
    double molecularWeight = 28.97; // kg/kmol
    double specificHeat = 1007.0;   // J/(kg.K)
    double prandtl = 0.7;
    double initialEnergy = 0.0;          // J/kg (OpenFOAM e.<phase> internal field)
    double formationEnthalpy = 0.0;      // J/kg (thermodynamics hf)
    double minFullyContinuousAlpha = 0.7; // multiphaseEuler phase blending threshold
    double minPartlyContinuousAlpha = 0.3; // multiphaseEuler phase blending threshold
    double heatMinFullyContinuousAlpha = 1.0; // heat-transfer blending threshold
    double heatMinPartlyContinuousAlpha = 0.0; // heat-transfer blending threshold
    std::string equationOfState = "rhoConst"; // rhoConst or perfectGas
};

enum class VofInitialFieldMode { Uniform, Box, HorizontalLevel, Plane };
enum class VofAlphaBoundaryType {
    Automatic, ZeroGradient, FixedValue, InletOutlet, Symmetry, Wedge, Empty,
    VariableHeightFlowRate, Cyclic, PlaneProfile
};
enum class VofAlphaPatchRole {
    Automatic, WaterInlet, AirInlet, MixedInlet, Outlet, Atmosphere,
    Wall, Symmetry, Wedge, Empty, Cyclic, Generic
};

struct VofPatchBoundaryCondition {
    std::string patchName;
    VofAlphaBoundaryType type = VofAlphaBoundaryType::Automatic;
    double value = 1.0;
    double inletValue = 1.0;
    // Semantic patch role is independent of the mesh patch name. An explicit
    // alpha BC type overrides the role's suggested Foundation 14 condition.
    VofAlphaPatchRole role = VofAlphaPatchRole::Automatic;
    double lowerBound = 0.0;
    double upperBound = 1.0;
};

// Versioned project-level model data. The model selector is independent of
// engineering_model (mesh-bound U/turbulence/patch intent) to preserve M17
// single-phase project serialization and generator behaviour.
struct MultiphaseModelConfiguration {
    int schemaVersion = 2;
    PhysicsModelKind model = PhysicsModelKind::SinglePhase;
    std::vector<PhaseMaterialProperties> phases;

    // incompressibleVoF-specific data. Foundation 14's incompressibleVoF
    // solves two immiscible incompressible phases and alpha for phases[0].
    double surfaceTension = 0.07; // N/m
    double vofInitialPressure = 0.0; // Pa, internalField of 0/p_rgh (Foundation 14 dimensions::pressure)
    std::array<double, 3> gravity{{0.0, 0.0, -9.81}}; // m/s2
    VofInitialFieldMode initialFieldMode = VofInitialFieldMode::Uniform;
    double initialAlpha = 1.0;
    double backgroundAlpha = 0.0;
    std::array<double, 3> boxMinimum{{0.0, 0.0, 0.0}};
    std::array<double, 3> boxMaximum{{1.0, 1.0, 1.0}};
    double boxAlpha = 1.0;
    // Mesh-independent still-water/free-surface initialisation. Horizontal
    // mode uses (0,0,freeSurfaceLevel) with a +Z normal. Arbitrary-plane mode
    // uses planePoint and planeNormal. Water is on the negative signed-distance
    // side by default; the normal is normalised by the case generator.
    double freeSurfaceLevel = 0.0; // m
    std::array<double, 3> planePoint{{0.0, 0.0, 0.0}}; // m
    std::array<double, 3> planeNormal{{0.0, 0.0, 1.0}}; // dimensionless
    bool waterOnNegativePlaneSide = true;
    std::vector<VofPatchBoundaryCondition> alphaBoundaryConditions;

    // Foundation 14 VOF numerical controls used in system/fvSolution.
    unsigned alphaCorrectors = 2;
    unsigned alphaSubCycles = 1;
    unsigned mulesIterations = 10;
    double mulesTolerance = 1.0e-2;
    bool mulesCorrection = true;
    bool alphaApplyPrevCorr = false;
    bool mulesGlobalBounds = false;
    double mulesExtremaCoeff = 0.0;
    double mulesBoundaryExtremaCoeff = 0.0;
    double mulesSmoothingCoeff = 0.0;
    double interfaceCompressionCoefficient = 1.0; // cAlpha in div(phi,alpha) interfaceCompression
    std::string vofAlphaSolver = "smoothSolver";
    std::string vofAlphaSmoother = "symGaussSeidel";
    double vofAlphaTolerance = 1.0e-8;
    double vofAlphaRelTol = 0.0;
    double maxAlphaCo = 1.0;

    // Foundation 14 multiphaseEuler inter-phase model selections. The
    // generator currently exposes only models verified against v14 tutorials.
    std::string dragModel = "SchillerNaumann";
    std::string virtualMassModel = "constantCoefficient";
    std::string heatTransferModel = "RanzMarshall";
    double virtualMassCoefficient = 0.5;
    double segregatedDragM = 0.5;
    double segregatedDragN = 8.0;
    double heatTransferResidualAlpha = 1.0e-4;
    unsigned eulerianAlphaCorrectors = 1;
    unsigned eulerianAlphaSubCycles = 2;
    bool eulerianMulesCorrection = false;
    double eulerianMulesCorrRelax = 0.5;
    double eulerianVDotResidualAlpha = 1.0e-4;
    unsigned eulerianMulesIterations = 3;
    double eulerianMulesTolerance = 0.0;
    bool eulerianMulesGlobalBounds = false;
    double eulerianMulesExtremaCoeff = 0.0;
    double eulerianMulesBoundaryExtremaCoeff = 0.0;
    double eulerianMulesSmoothingCoeff = 0.0;
    bool eulerianClip = true;
    std::string energySolver = "smoothSolver";
    std::string energySmoother = "symGaussSeidel";
    double energyTolerance = 1.0e-8;
    double energyRelTol = 0.1;
    bool predictMomentum = false;
    bool faceMomentum = false;
    bool dragCorrection = true;
    unsigned nEnergyCorrectors = 1;
    // Retained only to read older project files; Foundation 14 multiphaseEuler
    // does not read a VmDdtCorrection PIMPLE entry.
    bool virtualMassDdtCorrection = true;
    double referencePressure = 101325.0; // Pa, Eulerian common p_rgh initial/reference value
    bool enableHeatTransfer = true;
    bool enableSurfaceTension = false;
};

[[nodiscard]] const char* physicsModelName(PhysicsModelKind model) noexcept;
[[nodiscard]] PhysicsModelKind physicsModelFromName(const std::string& name);
[[nodiscard]] const char* vofAlphaBoundaryName(VofAlphaBoundaryType type) noexcept;
[[nodiscard]] const char* vofAlphaPatchRoleName(VofAlphaPatchRole role) noexcept;
[[nodiscard]] VofAlphaPatchRole vofAlphaPatchRoleFromName(const std::string& name);
[[nodiscard]] std::vector<std::string> validateMultiphaseModelConfiguration(
    const MultiphaseModelConfiguration& configuration);
[[nodiscard]] std::string serializeMultiphaseModelConfiguration(
    const MultiphaseModelConfiguration& configuration);
[[nodiscard]] MultiphaseModelConfiguration deserializeMultiphaseModelConfiguration(
    const std::string& serialized);

} // namespace cfdworkbench::physics
