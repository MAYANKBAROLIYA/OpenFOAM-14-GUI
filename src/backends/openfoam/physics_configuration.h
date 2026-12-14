#pragma once

#include "core/project_simulation_setup.h"

#include <array>
#include <cstddef>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace cfdworkbench::openfoam {

enum class TurbulenceModel {
    Laminar,
    KEpsilon,
    RNGkEpsilon,
    RealizableKE,
    KOmegaSST,
    KOmega,
    KOmega2006,
    KOmegaSSTSAS,
    SpalartAllmaras,
    LESSmagorinsky,
    LESWALE,
    LESkEqn,
    LESdynamicKEqn,
    // Foundation 14 phase-compressible / multiphaseEuler momentum-transport models.
    LaheyKEpsilon,
    KOmegaSSTSato,
    ContinuousGasKEpsilon,
    MixtureKEpsilon,
    LESSmagorinskyZhang,
    LESNicenoKEqn,
    LESContinuousGasKEqn
};

// Near-wall treatment for two-equation RANS models. The default intentionally
// preserves the existing Foundation 14 k/epsilon/omega and nut wall functions.
enum class TurbulenceWallTreatment {
    StandardWallFunctions,
    ContinuousSpalding
};

constexpr bool isKEpsilonFamily(TurbulenceModel model) noexcept
{
    return model == TurbulenceModel::KEpsilon || model == TurbulenceModel::RNGkEpsilon
        || model == TurbulenceModel::RealizableKE || model == TurbulenceModel::LaheyKEpsilon
        || model == TurbulenceModel::ContinuousGasKEpsilon || model == TurbulenceModel::MixtureKEpsilon;
}

constexpr bool isKOmegaFamily(TurbulenceModel model) noexcept
{
    return model == TurbulenceModel::KOmega || model == TurbulenceModel::KOmega2006
        || model == TurbulenceModel::KOmegaSST || model == TurbulenceModel::KOmegaSSTSAS
        || model == TurbulenceModel::KOmegaSSTSato;
}

constexpr bool isLESKEqnModel(TurbulenceModel model) noexcept
{
    return model == TurbulenceModel::LESkEqn || model == TurbulenceModel::LESdynamicKEqn
        || model == TurbulenceModel::LESNicenoKEqn
        || model == TurbulenceModel::LESContinuousGasKEqn;
}

constexpr bool isLesTurbulenceModel(TurbulenceModel model) noexcept
{
    return model == TurbulenceModel::LESSmagorinsky || model == TurbulenceModel::LESWALE
        || model == TurbulenceModel::LESSmagorinskyZhang || isLESKEqnModel(model);
}

constexpr bool isSpalartAllmaras(TurbulenceModel model) noexcept
{
    return model == TurbulenceModel::SpalartAllmaras;
}

constexpr bool isTwoEquationRasModel(TurbulenceModel model) noexcept
{
    return isKEpsilonFamily(model) || isKOmegaFamily(model);
}

constexpr bool isRasTurbulenceModel(TurbulenceModel model) noexcept
{
    return isTwoEquationRasModel(model) || isSpalartAllmaras(model);
}

constexpr bool requiresTurbulenceInitialization(TurbulenceModel model) noexcept
{
    return isRasTurbulenceModel(model) || isLESKEqnModel(model);
}

constexpr bool requiresTurbulenceIntensityInitialization(TurbulenceModel model) noexcept
{
    return requiresTurbulenceInitialization(model) && !isSpalartAllmaras(model);
}

// These additional selections are compiled by the Foundation 14 multiphaseEuler
// momentum-transport module; they are not interchangeable with generic
// incompressibleFluid/VOF model names.
constexpr bool isEulerianOnlyTurbulenceModel(TurbulenceModel model) noexcept
{
    return model == TurbulenceModel::LaheyKEpsilon || model == TurbulenceModel::KOmegaSSTSato
        || model == TurbulenceModel::ContinuousGasKEpsilon || model == TurbulenceModel::MixtureKEpsilon
        || model == TurbulenceModel::LESSmagorinskyZhang || model == TurbulenceModel::LESNicenoKEqn
        || model == TurbulenceModel::LESContinuousGasKEqn;
}

constexpr bool isEulerianSupportedTurbulenceModel(TurbulenceModel model) noexcept
{
    return model == TurbulenceModel::Laminar
        || model == TurbulenceModel::KEpsilon || model == TurbulenceModel::RNGkEpsilon
        || model == TurbulenceModel::KOmegaSST || model == TurbulenceModel::LESSmagorinsky
        || model == TurbulenceModel::LESkEqn || isEulerianOnlyTurbulenceModel(model);
}

// Scope is the ownership boundary for each Simulation Tree task. A scoped
// apply must never rewrite dictionaries owned by another task.
enum class PhysicsConfigurationScope {
    All,
    Materials,
    FluidModels,
    NumericalSchemes,
    BoundaryConditions,
    Initialization
};

enum class BoundaryRole {
    Unassigned,
    Inlet,
    Outlet,
    Wall,
    MovingWall,
    Symmetry,
    Empty,
    Open
};

struct CasePatchDefinition {
    std::string name;
    std::string meshType;
    std::size_t faceCount = 0;
    BoundaryRole suggestedRole = BoundaryRole::Unassigned;
};

struct PatchBoundaryConfiguration {
    std::string name;
    std::string meshType;
    BoundaryRole role = BoundaryRole::Unassigned; // retained for backward compatibility and turbulence defaults
    // When non-empty these field-specific conditions take precedence over the legacy role mapping.
    // This mirrors the Foundation 14 boundaryField dictionaries: U and p are selected independently.
    std::string velocityCondition;
    std::string pressureCondition;
    std::array<double, 3> velocityValue{{0.0, 0.0, 0.0}};
    double pressureValue = 0.0;
    std::string velocityAdditionalEntries;
    std::string pressureAdditionalEntries;
};

struct PhysicsConfiguration {
    std::filesystem::path caseDirectory;

    // Newtonian incompressible fluid properties in SI units.
    double density = 1000.0;             // kg/m^3
    double dynamicViscosity = 1.0e-3;    // Pa s; nu = mu/rho is written to OpenFOAM

    TurbulenceModel turbulenceModel = TurbulenceModel::Laminar;
    TurbulenceWallTreatment turbulenceWallTreatment = TurbulenceWallTreatment::StandardWallFunctions;

    std::array<double, 3> inletVelocity{{1.0, 0.0, 0.0}}; // m/s
    std::array<double, 3> movingWallVelocity{{1.0, 0.0, 0.0}}; // m/s
    double outletKinematicPressure = 0.0; // m^2/s^2
    std::array<double, 3> initialVelocity{{0.0, 0.0, 0.0}}; // m/s
    double initialKinematicPressure = 0.0; // m^2/s^2
    int pressureReferenceCell = 0;
    double pressureReferenceValue = 0.0; // m^2/s^2

    // Foundation 14 finite-volume schemes. Empty values preserve the scheme already
    // present in system/fvSchemes; explicit selections replace only the named entry.
    std::string ddtScheme;
    std::string d2dt2Scheme = "Euler";
    std::string gradientScheme;
    std::string convectionScheme;       // div(phi,U), vector momentum convection
    std::string turbulenceConvectionScheme; // div(phi,k/epsilon/omega), scalar transport
    std::string laplacianScheme;
    std::string interpolationScheme;
    std::string surfaceNormalGradientScheme;
    std::string wallDistanceMethod;

    // Turbulence inlet/initial values are derived from I and the length scale.
    double turbulenceIntensity = 0.05; // fraction, e.g. 0.05 = 5%
    double turbulenceLengthScale = 0.01; // m

    std::vector<PatchBoundaryConfiguration> patches;
};

struct TurbulenceInitialValues {
    double k = 0.0;       // m^2/s^2
    double epsilon = 0.0; // m^2/s^3
    double omega = 0.0;   // 1/s
    double nuTilda = 0.0; // m^2/s; Spalart-Allmaras working viscosity
};

struct PhysicsConfigurationResult {
    std::filesystem::path caseDirectory;
    std::filesystem::path backupDirectory;
    std::vector<std::filesystem::path> filesWritten;
    double kinematicViscosity = 0.0;
    TurbulenceInitialValues turbulenceValues;
};

class PhysicsConfigurationError final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct ProjectSimulationSetupWriteResult {
    std::filesystem::path caseDirectory;
    std::filesystem::path backupDirectory;
    std::vector<std::filesystem::path> filesWritten;
};

// Applies the project-level Workbench settings to the native dictionaries of
// the active case. Existing unrelated OpenFOAM entries are preserved. Writes
// are backed up and committed transactionally.
class OpenFoamProjectSettingsService final {
public:
    [[nodiscard]] static cfdworkbench::core::ProjectSimulationSetup readFromCase(
        const std::filesystem::path& caseDirectory,
        cfdworkbench::core::ProjectSimulationSetup fallback = {});

    [[nodiscard]] ProjectSimulationSetupWriteResult apply(
        const std::filesystem::path& caseDirectory,
        const cfdworkbench::core::ProjectSimulationSetup& setup,
        bool writeControlDict = true,
        bool writeFvSchemes = true,
        bool writeFvSolution = true,
        bool writeDecomposeParDict = true) const;
};

// Phase 6 service for OpenFOAM Foundation 14 incompressibleFluid cases.
// It is deliberately Qt-independent so its validation and dictionary output
// can be tested without Windows, Qt or a local OpenFOAM installation.
class PhysicsConfigurationService final {
public:
    [[nodiscard]] static std::vector<CasePatchDefinition> discoverPatches(
        const std::filesystem::path& caseDirectory);

    [[nodiscard]] static std::vector<std::string> validateConfiguration(
        const PhysicsConfiguration& configuration);

    [[nodiscard]] static TurbulenceInitialValues calculateTurbulenceValues(
        double inletSpeed, double intensity, double lengthScale);

    [[nodiscard]] PhysicsConfigurationResult apply(
        const PhysicsConfiguration& configuration,
        PhysicsConfigurationScope scope = PhysicsConfigurationScope::All) const;
};

[[nodiscard]] const char* turbulenceModelName(TurbulenceModel model) noexcept;
[[nodiscard]] const char* boundaryRoleName(BoundaryRole role) noexcept;

} // namespace cfdworkbench::openfoam
