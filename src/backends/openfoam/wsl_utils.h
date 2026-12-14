#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace cfdworkbench::openfoam {

struct WslDistribution {
    std::string name;
    std::string state;
    int version = 0;

    [[nodiscard]] bool isUbuntu() const;
    [[nodiscard]] bool isWsl2() const noexcept { return version == 2; }
};

struct OpenFoamProbeResult {
    std::string os_id;
    std::string os_pretty_name;
    std::string openfoam_version;
    std::string foam_run_path;

    [[nodiscard]] bool isUbuntu() const noexcept { return os_id == "ubuntu"; }
    [[nodiscard]] bool hasOpenFoam() const noexcept
    {
        return !openfoam_version.empty() && !foam_run_path.empty();
    }
};

struct WslLaunchParameters {
    std::string distribution;
    std::string bashrc_path;
    std::string working_directory;
    std::string program;
    std::vector<std::string> arguments;
};

// Launches a case-scoped OpenFOAM utility. Unlike the generic command builder,
// this wrapper can stage a case whose Windows-mounted path contains whitespace
// into WSL's Linux filesystem and transactionally copy utility outputs back.
struct WslCaseUtilityLaunchParameters {
    std::string distribution;
    std::string bashrc_path;
    std::string case_directory;
    std::string program;
    std::vector<std::string> arguments;
};

struct WslSolverLaunchParameters {
    std::string distribution;
    std::string bashrc_path;
    std::string working_directory;
    std::string pid_file;
    std::string program = "foamRun";
    std::vector<std::string> arguments;
};

enum class WslSolverStopSignal { Terminate, Kill };

// Converts the UTF-16LE output commonly emitted by `wsl.exe --list --verbose`
// to UTF-8. UTF-8/ASCII input is returned as UTF-8 with CRLF normalized.
[[nodiscard]] std::string normalizeWslOutput(std::string_view bytes);
[[nodiscard]] std::vector<WslDistribution> parseWslDistributionList(std::string_view output);
[[nodiscard]] OpenFoamProbeResult parseOpenFoamProbe(std::string_view output);

// Windows drive paths map to /mnt/<drive>/... . WSL UNC paths map to Linux
// paths only when their distribution matches `distribution`.
[[nodiscard]] std::string windowsPathToWsl(std::string_view windows_path,
                                           std::string_view distribution);
// /mnt/<drive>/... maps to a drive path; other absolute Linux paths map to
// \\wsl.localhost\<distribution>\... .
[[nodiscard]] std::string wslPathToWindows(std::string_view wsl_path,
                                           std::string_view distribution);

// Builds an argument vector for wsl.exe without interpolating user-controlled
// arguments into a shell command. Each command argument is passed separately
// to bash and ultimately exec'd as an argv element.
[[nodiscard]] std::vector<std::string> buildWslLaunchArguments(
    const WslLaunchParameters& parameters);
[[nodiscard]] std::vector<std::string> buildWslCaseUtilityLaunchArguments(
    const WslCaseUtilityLaunchParameters& parameters);
[[nodiscard]] std::vector<std::string> buildWslSolverLaunchArguments(
    const WslSolverLaunchParameters& parameters);
[[nodiscard]] std::vector<std::string> buildWslSolverStopArguments(
    std::string_view distribution, std::string_view pid_file, WslSolverStopSignal signal);
[[nodiscard]] bool isSafeWslToken(std::string_view value) noexcept;

} // namespace cfdworkbench::openfoam
