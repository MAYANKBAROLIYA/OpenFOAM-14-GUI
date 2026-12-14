#pragma once

#include "backends/openfoam/three_d_case_generator.h"
#include "physics/multiphase_model.h"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace cfdworkbench::openfoam {

struct VofCaseConfiguration {
    ThreeDCaseConfiguration baseCase;
    physics::MultiphaseModelConfiguration multiphase;
};

struct VofCaseGenerationResult {
    std::filesystem::path caseDirectory;
    std::filesystem::path retainedBackup;
    std::vector<std::filesystem::path> filesWritten;
};

struct VofCaseUpdateResult {
    std::filesystem::path caseDirectory;
    std::filesystem::path backupDirectory;
    std::vector<std::filesystem::path> filesWritten;
};

class VofCaseGenerationError final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Foundation 14 incompressibleVoF case generator. It composes the existing
// imported-mesh preparation/manifest workflow but writes a separate VOF case
// contract and never changes the single-phase generator's implementation.
class VofCaseGenerator final {
public:
    [[nodiscard]] static std::vector<std::string> validateConfiguration(
        const mesh::MeshData& mesh, const VofCaseConfiguration& configuration);
    [[nodiscard]] VofCaseGenerationResult generate(
        const mesh::MeshData& mesh, const VofCaseConfiguration& configuration) const;

    // Incrementally applies edits from the Physics Model Selection dialog to
    // an existing VOF case. Unlike generate(), this does not rebuild the case:
    // it updates only VOF-owned entries and preserves unrelated native edits.
    [[nodiscard]] static VofCaseUpdateResult updateExistingCase(
        const std::filesystem::path& caseDirectory,
        const physics::MultiphaseModelConfiguration& configuration);

    [[nodiscard]] static std::vector<std::string> validateGeneratedCase(
        const std::filesystem::path& caseDirectory);
};

} // namespace cfdworkbench::openfoam
