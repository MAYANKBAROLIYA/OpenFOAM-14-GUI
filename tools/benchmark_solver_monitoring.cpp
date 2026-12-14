#include "backends/openfoam/solver_monitoring.h"

#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>

int main()
{
    using Clock = std::chrono::steady_clock;
    std::string log;
    log.reserve(256U * 1024U);

    constexpr int timeSteps = 10000;
    constexpr int repetitions = 10;
    for (int step = 0; step < timeSteps; ++step) {
        log += "Time = " + std::to_string(step * 0.001) + "s\n";
        log += "smoothSolver: Solving for Ux, Initial residual = 2.5e-02, Final residual = 1.0e-07, No Iterations 3\n";
        log += "GAMG: Solving for p, Initial residual = 1e-1, Final residual = 4e-8, No Iterations 5\n";
        log += "time step continuity errors : sum local = 2e-6, global = -3e-7, cumulative = -3e-7\n";
    }

    const auto start = Clock::now();
    std::size_t retainedSamples = 0U;
    for (int repetition = 0; repetition < repetitions; ++repetition) {
        cfdworkbench::openfoam::SolverLogMonitor monitor;
        for (std::size_t position = 0U; position < log.size();) {
            const std::size_t length = std::min<std::size_t>(4096U, log.size() - position);
            monitor.consumeLogText(std::string_view(log.data() + position, length));
            position += length;
        }
        retainedSamples += monitor.data().residuals.size() + monitor.data().continuity.size();
    }
    const auto stop = Clock::now();

    const double seconds = std::chrono::duration<double>(stop - start).count();
    const std::size_t totalBytes = log.size() * static_cast<std::size_t>(repetitions);
    const std::size_t totalLines = static_cast<std::size_t>(timeSteps) * 4U
        * static_cast<std::size_t>(repetitions);

    constexpr std::size_t expectedRetainedSamples =
        static_cast<std::size_t>(repetitions) * 10000U;
    if (retainedSamples != expectedRetainedSamples) {
        std::cerr << "Benchmark validation failed: expected " << expectedRetainedSamples
                  << " retained samples, got " << retainedSamples << ".\n";
        return 1;
    }

    std::cout << "Synthetic solver log parser benchmark\n"
              << "Input: " << totalLines << " lines, " << totalBytes << " bytes\n"
              << "Elapsed: " << std::fixed << std::setprecision(3) << seconds << " s\n"
              << "Throughput: " << std::setprecision(2)
              << (static_cast<double>(totalLines) / seconds) << " lines/s, "
              << (static_cast<double>(totalBytes) / seconds / 1.0e6) << " MB/s\n"
              << "Retained samples across repetitions: " << retainedSamples << '\n'
              << "Observed Time updates: " << (static_cast<std::size_t>(timeSteps) * repetitions) << '\n'
              << "Note: synthetic parser throughput only; not a CFD solver benchmark.\n";
    return 0;
}
