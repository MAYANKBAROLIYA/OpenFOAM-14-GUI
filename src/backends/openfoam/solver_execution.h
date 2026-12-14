#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cfdworkbench::openfoam {

enum class SolverStartMode {
    RespectControlDict,
    LatestTime
};

enum class CheckMeshOutcome {
    Failed,
    CompletedWithWarnings,
    Passed,
    Inconclusive
};

struct CheckMeshAssessment {
    CheckMeshOutcome outcome = CheckMeshOutcome::Inconclusive;
    std::string summary;
};

struct SolverCaseInfo {
    std::filesystem::path case_directory;
    std::filesystem::path control_dict;
    std::string solver;
    std::string start_from;
    std::string stop_at;
    std::optional<double> start_time;
    std::optional<double> end_time;
    // True only for the M5 imported-mesh 3D case format. Legacy 2D cases
    // continue to use the original lightweight preflight path.
    bool workbench_3d_case = false;
    bool workbench_vof_case = false;
    bool workbench_eulerian_case = false;
    bool workbench_lid_driven_cavity = false;
    std::size_t mesh_cell_count = 0;
};

// Reads the small set of controlDict entries needed before a safe foamRun.
// It deliberately does not attempt to parse the complete OpenFOAM dictionary
// grammar; foamDictionary remains the authoritative parser on the target host.
[[nodiscard]] SolverCaseInfo inspectSolverCase(const std::filesystem::path& case_directory);

// Returns argv tokens only. No shell command string is constructed from UI input.
[[nodiscard]] std::vector<std::string> buildFoamRunArguments(SolverStartMode mode);

// Classifies checkMesh from its output and process result. A zero exit code
// alone is deliberately insufficient: successful output must contain an
// explicit mesh-quality completion marker (or a recognized quality warning).
[[nodiscard]] CheckMeshAssessment assessCheckMeshOutput(
    std::string_view output, int exit_code, bool normal_exit);

// Parses a standard OpenFOAM log line, e.g. "Time = 0.025".
[[nodiscard]] std::optional<double> parseOpenFoamTime(std::string_view line) noexcept;

} // namespace cfdworkbench::openfoam
