#include "backends/openfoam/solver_monitoring.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
int checks = 0;
int failures = 0;

void check(bool condition, const std::string& message)
{
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void write(const std::filesystem::path& path, const std::string& contents)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    output << contents;
    if (!output) throw std::runtime_error("Unable to create Phase 8 monitoring fixture.");
}

bool near(double left, double right, double tolerance = 1e-10)
{
    return std::abs(left - right) <= tolerance;
}
} // namespace

int main()
{
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "cfdworkbench_phase8_monitoring_tests";
    std::error_code error;
    fs::remove_all(root, error);

    try {
        using namespace cfdworkbench::openfoam;
        SolverLogMonitor monitor;
        check(!monitor.data().current_time && monitor.data().residuals.empty()
                  && monitor.data().continuity.empty(),
              "new log monitor starts without fabricated measurements");
        check(monitor.data().time_updates_observed == 0U
                  && !monitor.data().latest_time_increment,
              "new monitor starts without fabricated time-step counts or delta-t");

        const std::string firstChunk =
            "Time = 0.5\n"
            "smoothSolver:  Solving for Ux, Initial residual = 2.5e-02, Final residual = 1.0e-07, No Iterations 3\n"
            "GAMG: Solving for p, Initial residual = 1e-1, Final residual = 4e-8, No Iterations 5\n"
            "Courant Number mean: 0.012 max: 0.084\n"
            "time step continuity errors : sum local = 2e-6, global = -3e-7, cumulative = -3e-7\n";
        monitor.consumeLogText(firstChunk);
        check(monitor.data().current_time && near(*monitor.data().current_time, 0.5),
              "current simulation time is tracked from Time output");
        check(monitor.data().time_updates_observed == 1U
                  && !monitor.data().latest_time_increment,
              "first distinct simulation-time record is counted without inventing a time increment");
        check(monitor.data().residuals.size() == 2U,
              "Ux and pressure residual records are both captured");
        if (monitor.data().residuals.size() >= 2U) {
            const auto& velocity = monitor.data().residuals[0];
            const auto& pressure = monitor.data().residuals[1];
            check(velocity.field == "Ux" && near(velocity.initial_residual, 0.025)
                      && near(velocity.final_residual, 1e-7) && velocity.iterations == 3U,
                  "velocity residual initial/final values and iterations are captured");
            check(pressure.field == "p" && near(pressure.final_residual, 4e-8)
                      && pressure.iterations == 5U,
                  "pressure residual values and iteration count are captured");
        }
        check(monitor.data().courant.size() == 1U
                  && near(monitor.data().courant.front().mean, 0.012)
                  && near(monitor.data().courant.front().maximum, 0.084),
              "Courant Number mean/max are retained as actual solver-log measurements");
        check(monitor.data().continuity.size() == 1U,
              "continuity error line creates one continuity sample");
        if (!monitor.data().continuity.empty()) {
            const auto& continuity = monitor.data().continuity.front();
            check(near(continuity.sum_local, 2e-6) && near(continuity.global, -3e-7)
                      && near(continuity.cumulative, -3e-7),
                  "local, global and cumulative continuity values are preserved");
        }

        monitor.consumeLogText("Time = 1.0s\nsmoothSolver: Solving for Uy, Initial residual = 1e-2, Final residual = ");
        const std::size_t beforeCompletion = monitor.data().residuals.size();
        check(beforeCompletion == 2U, "partial log line is buffered until its newline arrives");
        check(monitor.data().time_updates_observed == 2U
                  && monitor.data().latest_time_increment
                  && near(*monitor.data().latest_time_increment, 0.5),
              "time updates count distinct Time records and calculate the observed delta-t");
        monitor.consumeLogText("2e-6, No Iterations 2\r\n");
        check(monitor.data().residuals.size() == 3U
                  && monitor.data().residuals.back().field == "Uy"
                  && near(monitor.data().residuals.back().time, 1.0)
                  && monitor.data().residuals.back().iterations == 2U,
              "a residual line split across process chunks is parsed correctly");
        monitor.consumeLogText("Time = 1.0s\n");
        check(monitor.data().time_updates_observed == 2U,
              "duplicate time records do not inflate the observed time-update count");
        monitor.consumeLogText("Time = 1.01s\n");
        check(monitor.data().time_updates_observed == 3U
                  && monitor.data().latest_time_increment
                  && near(*monitor.data().latest_time_increment, 0.01),
              "variable time-step changes are reflected in the latest observed delta-t");

        monitor.consumeLogText(
            "Time = NaN\n"
            "Solving for Ux, Initial residual = nan, Final residual = 0.1, No Iterations 1\n"
            "Solving for Ux, Initial residual = 1, Final residual = 0.1, No Iterations nope\n"
            "time step continuity errors : sum local = nan, global = 0, cumulative = 0\n"
            "ExecutionTime = 1 s\n");
        check(near(*monitor.data().current_time, 1.01),
              "non-finite and unrelated time lines do not corrupt current simulation time");
        check(monitor.data().residuals.size() == 3U && monitor.data().continuity.size() == 1U
                  && monitor.data().courant.size() == 1U,
              "malformed, non-finite and unrelated log records are ignored");
        monitor.consumeLogText(std::string(70U * 1024U, 'x') + "\nTime = 1.5\n"
            "Solving for p, Initial residual = 1e-3, Final residual = 2e-8, No Iterations 4\n");
        check(monitor.data().residuals.size() == 4U
                  && near(monitor.data().residuals.back().time, 1.5),
              "an oversized log line is discarded without losing following valid records in the same chunk");
        check(monitor.data().time_updates_observed == 4U
                  && monitor.data().latest_time_increment
                  && near(*monitor.data().latest_time_increment, 0.49),
              "valid time records after malformed output continue the observed step tracking");

        const fs::path caseDirectory = root / "case";
        write(caseDirectory / "postProcessing/forceCoeffs1/0/coefficient.dat",
              "# Force coefficients\n"
              "# Time Cd Cl Cl(f) Cl(r) CmRoll CmPitch CmYaw\n"
              "0.0 0.82 0.03 0.02 0.01 -0.002 -0.004 0.001\n"
              "0.5 0.91 0.04 0.025 0.015 -0.003 -0.006 0.002\n");
        write(caseDirectory / "postProcessing/inletFlowRate/0/surfaceFieldValue.dat",
              "# Time sum(phi)\n"
              "0.0 -0.250\n"
              "0.5 -0.250\n");
        write(caseDirectory / "postProcessing/outletFlowRate/0/surfaceFieldValue.dat",
              "# Time sum(phi)\n"
              "0.0 0.249\n"
              "0.5 0.249\n");
        write(caseDirectory / "postProcessing/ordinaryScalar/0/ordinary.dat",
              "# Time average(p)\n0.0 100\n0.5 101\n");

        const auto post = readOpenFoamPostProcessing(caseDirectory);
        check(post.files_scanned == 4U, "bounded scan counts the post-processing table files it inspects");
        check(post.force_coefficients.size() == 2U,
              "force coefficient history is read only from a table with Cd/Cl columns");
        if (post.force_coefficients.size() >= 2U) {
            check(near(*post.force_coefficients[1].cd, 0.91)
                      && near(*post.force_coefficients[1].cl, 0.04)
                      && near(*post.force_coefficients[1].cm, -0.006)
                      && post.force_coefficients[1].function_object == "forceCoeffs1",
                  "Cd, Cl, pitching moment and function-object provenance are mapped from columns");
        }
        // Simulate the Workbench rescanning a live .dat table after the WSL
        // staging wrapper publishes a newer atomic snapshot of the same file.
        write(caseDirectory / "postProcessing/forceCoeffs1/0/coefficient.dat",
              "# Force coefficients\n"
              "# Time Cd Cl Cl(f) Cl(r) CmRoll CmPitch CmYaw\n"
              "0.0 0.82 0.03 0.02 0.01 -0.002 -0.004 0.001\n"
              "0.5 0.91 0.04 0.025 0.015 -0.003 -0.006 0.002\n"
              "1.0 0.95 0.05 0.03 0.02 -0.004 -0.007 0.003\n");
        const auto liveRescan = readOpenFoamPostProcessing(caseDirectory);
        check(liveRescan.force_coefficients.size() == 3U
                  && near(liveRescan.force_coefficients.back().time, 1.0)
                  && near(*liveRescan.force_coefficients.back().cd, 0.95),
              "force coefficient reader discovers newly appended live Cd/Cl/Cm samples on the next scan");

        check(post.boundary_flows.size() == 4U,
              "inlet and outlet surfaceFieldValue histories are read");
        if (post.boundary_flows.size() >= 4U) {
            check(post.boundary_flows[0].patch == "inletFlowRate"
                      && post.boundary_flows[0].kind == BoundaryFlowKind::VolumetricFlux,
                  "inlet phi history is identified as volumetric flux, not mass flow rate");
        }
        const auto balance = summarizeLatestBoundaryFlux(post.boundary_flows);
        check(balance.has_value(), "latest common inlet/outlet data permits a relative flux-balance summary");
        if (balance) {
            check(near(balance->time, 0.5) && balance->patch_count == 2U
                      && near(balance->net_flux, -0.001)
                      && near(balance->sum_absolute_flux, 0.499)
                      && near(balance->relative_imbalance, 0.001 / 0.499),
                  "signed net and relative flux imbalance are calculated at the common latest time");
            check(balance->kind == BoundaryFlowKind::VolumetricFlux,
                  "flux summary retains its source quantity and does not claim kg/s");
        }

        check(!summarizeLatestBoundaryFlux({}),
              "missing boundary flow data produces no balance estimate");
        check(!summarizeLatestBoundaryFlux({{0.5, "inlet", -1.0, BoundaryFlowKind::VolumetricFlux}}),
              "one-sided flow data is insufficient for an inlet/outlet balance");
        check(!summarizeLatestBoundaryFlux({
                  {0.5, "inlet", -1.0, BoundaryFlowKind::VolumetricFlux},
                  {0.5, "outlet", 0.9, BoundaryFlowKind::MassFlowRate}}),
              "mixed dimensional flow quantities cannot be combined");
        check(!summarizeLatestBoundaryFlux({
                  {0.5, "inlet", -1.0, BoundaryFlowKind::VolumetricFlux},
                  {0.6, "outlet", 0.9, BoundaryFlowKind::VolumetricFlux}}),
              "non-synchronous inlet/outlet samples are not combined");

        PostProcessingMonitoringReadLimits tightLimits;
        tightLimits.max_files = 1U;
        const auto limited = readOpenFoamPostProcessing(caseDirectory, tightLimits);
        check(limited.scan_limit_reached,
              "post-processing file enumeration stops and reports when the file-count limit is reached");

        const auto missing = readOpenFoamPostProcessing(root / "missing-case");
        check(missing.files_scanned == 0U && missing.force_coefficients.empty()
                  && missing.boundary_flows.empty(),
              "missing postProcessing directories are treated as unavailable data, not fabricated zeroes");

        monitor.reset();
        check(!monitor.data().current_time && monitor.data().residuals.empty()
                  && monitor.data().continuity.empty() && monitor.data().courant.empty()
                  && monitor.data().time_updates_observed == 0U
                  && !monitor.data().latest_time_increment,
              "reset clears old-run log histories, time-step tracking and pending data");
    } catch (const std::exception& exception) {
        ++failures;
        std::cerr << "UNCAUGHT: " << exception.what() << '\n';
    }

    fs::remove_all(root, error);
    std::cout << checks << " solver monitoring checks; " << failures << " failures.\n";
    return failures == 0 ? 0 : 1;
}
