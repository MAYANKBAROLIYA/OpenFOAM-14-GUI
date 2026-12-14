#pragma once

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace cfdworkbench::openfoam {

struct LidDrivenCavityConfiguration {
    std::string caseName = "LidDrivenCavity";
    std::filesystem::path targetDirectory;
    double length = 1.0;
    double height = 1.0;
    double thickness = 0.001;
    unsigned cellsX = 128;
    unsigned cellsY = 128;
    double kinematicViscosity = 0.01;
    double lidVelocity = 1.0;
    unsigned maximumIterations = 8000;
    unsigned writeInterval = 500;
    bool transient = false;
    double endTime = 10.0;
    double deltaT = 0.001;
    unsigned nCorrectors = 2;
    std::string ddtScheme = "Euler";
};

struct LidDrivenCavityGenerationResult {
    std::filesystem::path caseDirectory;
    std::vector<std::filesystem::path> filesWritten;
    double reynoldsNumber = 0.0;
};

class LidDrivenCavityCaseGenerationError final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Generates a true 2D OpenFOAM case: one-cell extrusion with front/back
// empty patches, fixed-value moving lid and no-slip stationary walls. The
// case may use steady SIMPLE or transient PIMPLE time integration.
// This module is separate from the existing channel generator to avoid
// changing or destabilising the established Poiseuille/channel workflow.
class LidDrivenCavityCaseGenerator final {
public:
    [[nodiscard]] static std::vector<std::string> validateConfiguration(
        const LidDrivenCavityConfiguration& configuration);

    [[nodiscard]] LidDrivenCavityGenerationResult generate(
        const LidDrivenCavityConfiguration& configuration) const;

    [[nodiscard]] static std::vector<std::string> validateGeneratedCase(
        const std::filesystem::path& caseDirectory);
};

} // namespace cfdworkbench::openfoam
