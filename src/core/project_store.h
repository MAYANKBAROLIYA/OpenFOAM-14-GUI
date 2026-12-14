#pragma once

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace cfdworkbench::core {

inline constexpr int current_project_format_version = 1;

struct ProjectMetadata {
    std::string id;
    std::string name;
    std::string description;
    std::string created_utc;
    std::string modified_utc;

    // Optional project-relative workspace references. These keys were added
    // without changing format_version so older v1 projects remain readable.
    std::string geometry_asset;
    std::string geometry_kind;
    std::string mesh_asset;
    std::string mesh_kind;
    // Project-relative meshing-only workspace (blockMesh/snappyHexMesh). This is
    // intentionally distinct from active_case: it contains mesh-generation
    // dictionaries, not a configured CFD simulation case.
    std::string mesh_workspace;
    std::string physics_case;
    std::string active_case;
    std::string physics_summary;
    // Versioned serialized 3D engineering model state; optional for v1 compatibility.
    std::string engineering_model;
    // Versioned project-level Physics-adjacent Solution/Monitor intent. Optional for old v1 projects.
    std::string simulation_setup;
    // Optional, versioned physics-model selector and model-specific data.
    // Empty values preserve the historical single-phase project behaviour.
    std::string physics_model;
    // Keep one configuration per multiphase model. Switching the selected
    // physics model must not destroy the settings for the model not currently
    // active. multiphase_model_setup remains a compatibility mirror for older
    // project readers and older v1 project files.
    std::string vof_model_setup;
    std::string eulerian_model_setup;
    std::string multiphase_model_setup;
};

struct Project {
    std::filesystem::path directory;
    std::filesystem::path configuration_file;
    ProjectMetadata metadata;
    bool dirty = false;
};

struct ProjectOpenResult {
    Project project;
    bool recovery_available = false;
    std::vector<std::string> warnings;
};

class ProjectError final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Owns the on-disk project format and filesystem lifecycle. This class has no
// Qt dependency so its persistence and recovery behaviour can be tested on any
// supported development host.
class ProjectStore final {
public:
    [[nodiscard]] Project create(const std::filesystem::path& project_directory,
                                 std::string name,
                                 std::string description = {}) const;

    [[nodiscard]] ProjectOpenResult open(const std::filesystem::path& configuration_file) const;

    void save(Project& project) const;
    void saveAutosave(const Project& project) const;
    [[nodiscard]] bool hasRecoverableAutosave(const Project& project) const;
    [[nodiscard]] bool recoverAutosave(Project& project) const;
    void discardAutosave(const Project& project) const;

    [[nodiscard]] static std::filesystem::path configurationPath(
        const std::filesystem::path& project_directory);
    [[nodiscard]] static std::filesystem::path autosavePath(
        const std::filesystem::path& project_directory);

    [[nodiscard]] static bool isValidProjectName(const std::string& name,
                                                 std::string* reason = nullptr);
};

} // namespace cfdworkbench::core
