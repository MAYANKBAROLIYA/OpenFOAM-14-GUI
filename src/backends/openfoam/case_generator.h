#pragma once

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace cfdworkbench::openfoam {

enum class CaseTimeMode { Steady, Transient };
enum class ChannelBoundaryMode { VelocityInletPressureOutlet, PressureDriven };

struct ChannelMeshSettings {
    double length = 2.0;
    double height = 0.1;
    double thickness = 0.001;
    unsigned cellsX = 200;
    unsigned cellsY = 40;
};

struct OpenFoamCaseConfiguration {
    std::string caseName = "ChannelFlow";
    std::filesystem::path targetDirectory;
    ChannelMeshSettings mesh;
    double kinematicViscosity = 1.0e-5;
    double inletVelocity = 1.0;
    double inletKinematicPressure = 0.1;
    CaseTimeMode timeMode = CaseTimeMode::Steady;
    ChannelBoundaryMode boundaryMode = ChannelBoundaryMode::VelocityInletPressureOutlet;
    double endTime = 500.0;
    double deltaT = 1.0;
    unsigned writeInterval = 50;
};

struct CaseGenerationResult {
    std::filesystem::path caseDirectory;
    std::vector<std::filesystem::path> filesWritten;
};

class CaseGenerationError final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Generates OpenFOAM Foundation 14 incompressibleFluid cases. The generator
// is Qt-independent so dictionary rendering and validation are testable on
// every development host.
class OpenFoamCaseGenerator final {
public:
    [[nodiscard]] static std::vector<std::string> validateConfiguration(
        const OpenFoamCaseConfiguration& configuration);

    [[nodiscard]] CaseGenerationResult generate(
        const OpenFoamCaseConfiguration& configuration) const;

    // Performs local structural checks only. OpenFOAM's foamDictionary,
    // blockMesh and checkMesh remain the authoritative parser/mesh checks.
    [[nodiscard]] static std::vector<std::string> validateGeneratedCase(
        const std::filesystem::path& caseDirectory);

    [[nodiscard]] static double poiseuilleMeanVelocity(
        double deltaKinematicPressure, double channelHeight,
        double kinematicViscosity, double channelLength);
    [[nodiscard]] static double poiseuilleMaximumVelocity(
        double deltaKinematicPressure, double channelHeight,
        double kinematicViscosity, double channelLength);
};

} // namespace cfdworkbench::openfoam
