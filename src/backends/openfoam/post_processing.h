#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace cfdworkbench::openfoam {

enum class PostProcessingDataKind {
    Unknown,
    PointProbe,
    LineProbe,
    SurfaceIntegral,
    VolumeIntegral,
    Force,
    BoundaryFlow,
    FlowBalance,
    ResidualHistory,
    ContinuityHistory,
    PressureDrop,
    TimeHistory
};

struct PostProcessingTable {
    std::string name;
    std::string relative_path;
    std::string x_axis_label = "Time / position";
    PostProcessingDataKind kind = PostProcessingDataKind::Unknown;
    std::vector<std::string> columns;
    std::vector<std::vector<double>> rows;
};

struct PostProcessingTableReadLimits {
    std::size_t max_files = 512;
    std::size_t max_bytes_per_file = 8U * 1024U * 1024U;
    std::size_t max_total_bytes = 64U * 1024U * 1024U;
    std::size_t max_rows_per_file = 200000;
    std::size_t max_depth = 12;
};

struct PostProcessingDataset {
    std::filesystem::path case_directory;
    std::vector<PostProcessingTable> tables;
    std::vector<std::string> warnings;
    std::size_t files_scanned = 0;
    std::size_t bytes_read = 0;
    bool scan_limit_reached = false;
};

struct ColumnStatistics {
    std::size_t count = 0;
    double minimum = 0.0;
    double maximum = 0.0;
    double mean = 0.0;
    double root_mean_square = 0.0;
    std::optional<double> integral;
};

struct PostProcessingTimeComparison {
    double time_a = 0.0;
    double value_a = 0.0;
    double time_b = 0.0;
    double value_b = 0.0;
    double difference_b_minus_a = 0.0;
};

// A dimensional resultant reconstructed from the actual `forces` function-
// object vectors. The total is pressure + viscous + porous (when present).
// These are force values, not force coefficients or coefficient-based estimates.
struct ResultantForceSample {
    std::string force_object;
    double time = 0.0;
    std::array<double, 3> pressure{};
    std::array<double, 3> viscous{};
    std::array<double, 3> porous{};
    std::array<double, 3> total{};
    double magnitude = 0.0;
};


struct OpenFoamPostProcessingSetup {
    std::vector<std::string> fields{"p", "U"};
    std::vector<std::array<double, 3>> probe_locations;
    bool line_sampling_enabled = false;
    std::array<double, 3> line_start{0.0, 0.0, 0.0};
    std::array<double, 3> line_end{1.0, 0.0, 0.0};
    std::size_t line_points = 100;
    bool volume_statistics_enabled = true;
    std::string surface_patch;
    std::string flow_patch;
    std::string flow_inlet_patch;
    std::string flow_outlet_patch;
    std::string flow_field = "phi";
    std::string pressure_field = "p";
    std::string pressure_inlet_patch;
    std::string pressure_outlet_patch;
    std::vector<std::string> force_patches;
    // Native Foundation 14 forces/forceCoeffs field selection. Defaults retain
    // the historical single-phase incompressible configuration.
    std::string force_pressure_field = "p";
    std::string force_velocity_field = "U";
    std::string force_density_field = "rhoInf";
    std::string force_phase;
    double reference_density = 1.0;
    double reference_velocity = 1.0;
    double reference_length = 1.0;
    double reference_area = 1.0;
    std::array<double, 3> drag_direction{1.0, 0.0, 0.0};
    std::array<double, 3> lift_direction{0.0, 1.0, 0.0};
    std::array<double, 3> pitch_axis{0.0, 0.0, 1.0};
    std::array<double, 3> centre_of_rotation{0.0, 0.0, 0.0};
    // Optional Foundation 14 function-object dictionary entries, without a functions{} wrapper.
    std::string user_function_objects;
    // When true, install the generated function objects into controlDict for live solver output.
    bool install_live_function_objects = false;
    // Permit a deliberate, backed-up refresh of a previously generated Workbench setup.
    bool replace_existing_setup = false;
};

struct OpenFoamPostProcessingSetupResult {
    bool valid = false;
    std::filesystem::path dictionary_file;
    std::filesystem::path runner_script;
    std::string error;
};

// Writes Foundation 14 function-object configuration and a Linux /tmp staging runner.
// Optional live installation adds an include inside controlDict/functions; the original
// controlDict is backed up before modification and unrelated entries are preserved.
[[nodiscard]] OpenFoamPostProcessingSetupResult writeOpenFoamPostProcessingSetup(
    const std::filesystem::path& case_directory,
    const OpenFoamPostProcessingSetup& setup);

// Loads actual residual/continuity samples from the case-local M6 solver log.
[[nodiscard]] bool appendOpenFoamSolverLogTables(
    PostProcessingDataset& dataset,
    const std::filesystem::path& solver_log,
    std::string* warning = nullptr);

// Derives inlet-minus-outlet pressure drop from paired actual function-object
// area-average pressure histories. Only matching time samples are retained.
void appendPressureDropTable(PostProcessingDataset& dataset);

// Derives inlet/outlet net flux and relative imbalance from actual orientedSum
// histories on both patches. Samples are paired by exact time (within tolerance).
void appendFlowBalanceTable(PostProcessingDataset& dataset);

struct PostProcessingReadResult {
    bool valid = false;
    PostProcessingDataset data;
    std::string error;
};

// Reads actual OpenFOAM function-object tables below <case>/postProcessing.
// Symlinks, unreadable files, non-finite rows and oversized inputs are skipped.
[[nodiscard]] PostProcessingReadResult readOpenFoamPostProcessingTables(
    const std::filesystem::path& case_directory,
    const PostProcessingTableReadLimits& limits = {});

// Calculates total force from actual pressure/viscous and optional porous
// vectors in `forces.dat` tables. Tables without complete pressure and viscous
// XYZ components are ignored; forceCoeffs-only tables are never substituted.
[[nodiscard]] std::vector<ResultantForceSample> calculateResultantForces(
    const PostProcessingDataset& dataset);

// Computes statistics from an actual numeric table column. The integral is
// trapezoidal with respect to the selected independent (x-axis) column.
[[nodiscard]] std::optional<ColumnStatistics> calculateColumnStatistics(
    const PostProcessingTable& table, std::size_t column_index,
    std::size_t independent_column_index = 0) noexcept;

// Compares one actual field/quantity at two matching simulation times. The
// table must contain a column named Time; no interpolation is fabricated.
[[nodiscard]] std::optional<PostProcessingTimeComparison> comparePostProcessingTimeSamples(
    const PostProcessingTable& table, std::size_t value_column_index,
    double time_a, double time_b, double relative_tolerance = 1e-8) noexcept;

// Exports one selected table or a complete dataset without inventing values.
[[nodiscard]] bool writePostProcessingTableCsv(
    const PostProcessingTable& table,
    const std::filesystem::path& output_file,
    std::string* error = nullptr);

[[nodiscard]] bool writePostProcessingDatasetCsv(
    const PostProcessingDataset& dataset,
    const std::filesystem::path& output_directory,
    std::string* error = nullptr);

[[nodiscard]] bool writePostProcessingHtmlReport(
    const PostProcessingDataset& dataset,
    const std::filesystem::path& output_file,
    std::string* error = nullptr);

[[nodiscard]] std::string postProcessingDataKindName(PostProcessingDataKind kind);

} // namespace cfdworkbench::openfoam
