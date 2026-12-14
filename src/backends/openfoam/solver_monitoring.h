#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cfdworkbench::openfoam {

enum class BoundaryFlowKind {
    Unknown,
    VolumetricFlux,
    MassFlowRate
};

struct ResidualSample {
    double time = 0.0;
    std::string field;
    double initial_residual = 0.0;
    double final_residual = 0.0;
    unsigned iterations = 0;
};

struct CourantSample {
    double time = 0.0;
    double mean = 0.0;
    double maximum = 0.0;
};

struct ContinuitySample {
    double time = 0.0;
    double sum_local = 0.0;
    double global = 0.0;
    double cumulative = 0.0;
};

struct ForceCoefficientSample {
    double time = 0.0;
    std::optional<double> cd;
    std::optional<double> cl;
    std::optional<double> cm;
    std::string function_object;
};

struct BoundaryFlowSample {
    double time = 0.0;
    std::string patch;
    double value = 0.0;
    BoundaryFlowKind kind = BoundaryFlowKind::Unknown;
};

struct SolverLogMonitoringData {
    std::optional<double> current_time;
    // Count of distinct Time records observed in this process session. This is
    // deliberately not presented as an absolute solver iteration number.
    std::size_t time_updates_observed = 0;
    // Difference between the two most recent monotonically increasing Time
    // records. It is unavailable until two distinct increasing values exist.
    std::optional<double> latest_time_increment;
    std::vector<ResidualSample> residuals;
    std::vector<ContinuitySample> continuity;
    std::vector<CourantSample> courant;
};

struct PostProcessingMonitoringData {
    std::vector<ForceCoefficientSample> force_coefficients;
    std::vector<BoundaryFlowSample> boundary_flows;
    std::vector<std::string> warnings;
    std::size_t files_scanned = 0;
    bool scan_limit_reached = false;
};

struct PostProcessingMonitoringReadLimits {
    std::size_t max_files = 128;
    std::size_t max_bytes_per_file = 8U * 1024U * 1024U;
    std::size_t max_total_bytes = 32U * 1024U * 1024U;
    std::size_t max_samples_per_file = 100000;
};

struct BoundaryFluxSummary {
    double time = 0.0;
    double net_flux = 0.0;
    double sum_absolute_flux = 0.0;
    double relative_imbalance = 0.0;
    std::size_t patch_count = 0;
    BoundaryFlowKind kind = BoundaryFlowKind::Unknown;
};

// Incremental, bounded parser for OpenFOAM solver output text. It only
// reports values actually present in the text; it does not estimate residuals.
class SolverLogMonitor final {
public:
    void consumeLogText(std::string_view chunk);
    void reset() noexcept;

    [[nodiscard]] const SolverLogMonitoringData& data() const noexcept;

private:
    void consumeLine(std::string_view line);
    void trimHistory();

    std::string pending_line_;
    SolverLogMonitoringData data_;
};

// Reads standard OpenFOAM postProcessing text tables. Force coefficients are
// discovered from coefficient.dat tables with Cd/Cl columns. Boundary fluxes
// are discovered only when a named inlet/outlet or an explicit flow column is
// present. No function objects or case files are created or modified.
[[nodiscard]] PostProcessingMonitoringData readOpenFoamPostProcessing(
    const std::filesystem::path& case_directory,
    const PostProcessingMonitoringReadLimits& limits = {});

// Computes a relative signed-flux imbalance only when at least one inlet and
// one outlet have samples at a common latest time. Absolute kg/s is not inferred
// from an incompressible volumetric phi field.
[[nodiscard]] std::optional<BoundaryFluxSummary> summarizeLatestBoundaryFlux(
    const std::vector<BoundaryFlowSample>& samples) noexcept;

} // namespace cfdworkbench::openfoam
