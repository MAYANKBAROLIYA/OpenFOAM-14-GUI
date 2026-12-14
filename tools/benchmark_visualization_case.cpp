#include "backends/openfoam/visualization_case.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

class TemporaryCase {
public:
    TemporaryCase()
    {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path()
            / ("cfdworkbench_viz_bench_" + std::to_string(nonce));
        std::filesystem::create_directories(path_);
    }

    ~TemporaryCase()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

void writeFile(const std::filesystem::path& path, const char* text)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("Unable to write benchmark fixture: " + path.string());
    stream << text;
    if (!stream) throw std::runtime_error("Unable to finish benchmark fixture: " + path.string());
}

} // namespace

int main(int argc, char** argv)
{
    try {
        const std::size_t timeDirectories = argc > 1
            ? static_cast<std::size_t>(std::stoull(argv[1])) : 1000U;
        const std::size_t iterations = argc > 2
            ? static_cast<std::size_t>(std::stoull(argv[2])) : 40U;
        if (timeDirectories < 2 || iterations == 0) {
            throw std::invalid_argument("Usage: benchmark_visualization_case [time-directories>=2] [iterations>=1]");
        }

        TemporaryCase fixture;
        const auto root = fixture.path() / "benchmarkCase";
        writeFile(root / "system" / "controlDict", "application foamRun;\n");
        for (const char* file : {"points", "faces", "owner", "neighbour", "boundary"}) {
            writeFile(root / "constant" / "polyMesh" / file, "fixture\n");
        }
        for (std::size_t index = 0; index < timeDirectories; ++index) {
            std::filesystem::create_directories(root / std::to_string(index));
        }
        const auto latest = root / std::to_string(timeDirectories - 1U);
        writeFile(latest / "p", "0\n");
        writeFile(latest / "U", "(0 0 0)\n");

        std::size_t discovered = 0;
        const auto start = std::chrono::steady_clock::now();
        for (std::size_t iteration = 0; iteration < iterations; ++iteration) {
            const auto inspection = cfdworkbench::openfoam::inspectVisualizationCase(root);
            if (!inspection.valid) throw std::runtime_error(inspection.error);
            if (inspection.info.latest_time_name != std::to_string(timeDirectories - 1U)
                || inspection.info.time_directory_count != timeDirectories) {
                throw std::runtime_error("Inspector returned an incorrect latest time or directory count.");
            }
            discovered += inspection.info.time_directory_count;
        }
        const auto elapsed = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - start).count();
        const double scansPerSecond = static_cast<double>(iterations) / elapsed;

        std::cout << "Visualization case-inspection benchmark\n"
                  << "Fixture time directories: " << timeDirectories << '\n'
                  << "Inspector iterations: " << iterations << '\n'
                  << "Discovered directory entries: " << discovered << '\n'
                  << "Elapsed seconds: " << elapsed << '\n'
                  << "Scans per second: " << scansPerSecond << '\n'
                  << "Latest time: " << (timeDirectories - 1U) << '\n'
                  << "Fields: p, U\n"
                  << "Scope: filesystem metadata/time-directory discovery only; not VTK rendering or CFD solver performance.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Visualization benchmark failed: " << error.what() << '\n';
        return 1;
    }
}
