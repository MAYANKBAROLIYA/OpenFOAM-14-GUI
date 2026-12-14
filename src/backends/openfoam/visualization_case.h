#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace cfdworkbench::openfoam {

struct VisualizationCaseInfo {
    std::filesystem::path case_directory;
    std::filesystem::path foam_marker;
    std::filesystem::path latest_time_directory;
    std::string latest_time_name;
    double latest_time = 0.0;
    std::size_t time_directory_count = 0;
    // OpenFOAM 2D cases use an empty front/back patch in a one-cell-thick mesh.
    bool is_two_dimensional = false;
    // True when the selected time contains the model-required fields: U plus
    // p/p_rgh for single-phase, U+p_rgh+declared alpha for VOF, or common
    // p_rgh plus every phase alpha/U/e field for Workbench Eulerian cases.
    // Live-follow only advances on these complete model-specific snapshots.
    bool complete_velocity_pressure_fields = false;
    std::vector<std::string> available_fields;
};

struct VisualizationCaseInspection {
    bool valid = false;
    VisualizationCaseInfo info;
    std::string error;
};

// Inspect an OpenFOAM case for data that VTK's vtkOpenFOAMReader can display.
// This is deliberately read-only: it never creates the conventional .foam marker,
// changes dictionaries, or modifies result directories.
[[nodiscard]] VisualizationCaseInspection inspectVisualizationCase(
    const std::filesystem::path& caseDirectory);

} // namespace cfdworkbench::openfoam
