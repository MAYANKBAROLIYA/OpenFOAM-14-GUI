#pragma once

#include "backends/openfoam/three_d_case_generator.h"
#include "physics/multiphase_model.h"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace cfdworkbench::openfoam {

struct EulerianCaseConfiguration {
    ThreeDCaseConfiguration baseCase;
    physics::MultiphaseModelConfiguration multiphase;
    double referencePressure = 101325.0; // Pa
};

struct EulerianCaseGenerationResult {
    std::filesystem::path caseDirectory;
    std::filesystem::path retainedBackup;
    std::vector<std::filesystem::path> filesWritten;
};

class EulerianCaseGenerationError final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Foundation 14 multiphaseEuler generator. It remains independent of the
// incompressibleVoF and single-phase generators and emits an ordinary native
// foamRun case with phase-specific fields/properties and interfacial models.
class EulerianCaseGenerator final {
public:
    [[nodiscard]] static std::vector<std::string> validateConfiguration(
        const mesh::MeshData& mesh, const EulerianCaseConfiguration& configuration);
    [[nodiscard]] EulerianCaseGenerationResult generate(
        const mesh::MeshData& mesh, const EulerianCaseConfiguration& configuration) const;
    [[nodiscard]] static std::vector<std::string> validateGeneratedCase(
        const std::filesystem::path& caseDirectory);
};

} // namespace cfdworkbench::openfoam
