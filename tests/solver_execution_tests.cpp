#include "backends/openfoam/solver_execution.h"
#include "backends/openfoam/lid_driven_cavity_case_generator.h"
#include "backends/openfoam/wsl_utils.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <cstdlib>
#ifndef _WIN32
#include <sys/wait.h>
#endif

namespace {
int checks = 0;
int failures = 0;
void check(bool condition, const std::string& message)
{
    ++checks;
    if (!condition) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}

void write(const std::filesystem::path& path, const std::string& contents)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    output << contents;
    if (!output) throw std::runtime_error("Unable to create solver test fixture.");
}

std::string readFile(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Unable to read solver test fixture: " + path.string());
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

std::string shellQuote(const std::string& value)
{
    std::string result = "'";
    for (const char ch : value) {
        if (ch == '\'') result += "'\\''";
        else result += ch;
    }
    result += "'";
    return result;
}
}

int main()
{
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "cfdworkbench_phase7_solver_tests";
    std::error_code ec;
    fs::remove_all(root, ec);
    try {
        const fs::path caseDir = root / "case with spaces";
        write(caseDir / "system/controlDict",
              "FoamFile { version 2.0; format ascii; class dictionary; object controlDict; }\n"
              "// solver fakeSolver; this commented line must not be parsed\n"
              "solver incompressibleFluid;\n"
              "startFrom startTime;\nstartTime 0;\nstopAt endTime;\nendTime 10;\n");
        const auto info = cfdworkbench::openfoam::inspectSolverCase(caseDir);
        check(info.solver == "incompressibleFluid", "controlDict solver entry is read after comments are removed");
        check(info.start_from == "startTime", "configured startFrom is retained");
        check(info.stop_at == "endTime", "stopAt is read");
        check(info.start_time && std::abs(*info.start_time) < 1e-12, "startTime numerical value is parsed");
        check(info.end_time && std::abs(*info.end_time - 10.0) < 1e-12, "endTime numerical value is parsed");
        check(info.case_directory == fs::weakly_canonical(caseDir), "canonical case directory is returned");
        check(!info.workbench_3d_case && info.mesh_cell_count == 0,
              "legacy OpenFOAM cases retain the original non-M5 preflight path");

        // The new cavity marker must not be misidentified as the M5 3D case.
        cfdworkbench::openfoam::LidDrivenCavityConfiguration cavityConfig;
        cavityConfig.caseName = "SolverCavityFixture";
        cavityConfig.targetDirectory = root / "cavity";
        (void)cfdworkbench::openfoam::LidDrivenCavityCaseGenerator{}.generate(cavityConfig);
        const auto cavityCase = cavityConfig.targetDirectory;
        write(cavityCase / "constant/polyMesh/points", "FoamFile {}\n");
        write(cavityCase / "constant/polyMesh/faces", "FoamFile {}\n");
        write(cavityCase / "constant/polyMesh/owner", "FoamFile {}\n");
        write(cavityCase / "constant/polyMesh/neighbour", "FoamFile {}\n");
        write(cavityCase / "constant/polyMesh/boundary",
              "FoamFile { class polyBoundaryMesh; object boundary; }\n"
              "1\n(\nfrontAndBack { type empty; nFaces 2; startFace 0; }\n)\n");
        const auto cavityInfo = cfdworkbench::openfoam::inspectSolverCase(cavityCase);
        check(cavityInfo.workbench_lid_driven_cavity && !cavityInfo.workbench_3d_case,
              "recognize cavity marker separately from imported-mesh 3D marker");
        write(cavityCase / "constant/polyMesh/boundary",
              "FoamFile { class polyBoundaryMesh; object boundary; }\n"
              "1\n(\nfrontAndBack { type patch; nFaces 2; startFace 0; }\n)\n");
        bool missingEmptyPatchRejected = false;
        try { (void)cfdworkbench::openfoam::inspectSolverCase(cavityCase); }
        catch (const std::exception&) { missingEmptyPatchRejected = true; }
        check(missingEmptyPatchRejected, "reject a generated cavity whose converted mesh lost the front/back empty patch");

        const auto configured = cfdworkbench::openfoam::buildFoamRunArguments(
            cfdworkbench::openfoam::SolverStartMode::RespectControlDict);
        check(configured.empty(), "respect-controlDict launch does not override user controls");
        const auto latest = cfdworkbench::openfoam::buildFoamRunArguments(
            cfdworkbench::openfoam::SolverStartMode::LatestTime);
        check(latest.size() == 1 && latest.front() == "-latestTime", "latest-time launch uses the OpenFOAM time selector argument");

        cfdworkbench::openfoam::WslCaseUtilityLaunchParameters utilityLaunch;
        utilityLaunch.distribution = "Ubuntu-24.04";
        utilityLaunch.bashrc_path = "/opt/openfoam14/etc/bashrc";
        utilityLaunch.case_directory = "/tmp/Mesh Case With Spaces";
        utilityLaunch.program = "snappyHexMesh";
        utilityLaunch.arguments = {"-checkGeometry"};
        const auto utilityArguments = cfdworkbench::openfoam::buildWslCaseUtilityLaunchArguments(utilityLaunch);
        check(utilityArguments.size() >= 10 && utilityArguments[0] == "-d"
                  && utilityArguments[2] == "--exec" && utilityArguments[3] == "bash"
                  && utilityArguments[4] == "-c" && utilityArguments[5].find("cfdw-mesh-utility") != std::string::npos
                  && utilityArguments[utilityArguments.size() - 1] == "-checkGeometry",
              "snappyHexMesh supported options are passed as argv data through the whitespace-safe staging wrapper");

#ifndef _WIN32
        // Exercise the actual case-utility wrapper against a fake Foundation
        // utility and a whitespace-containing case path. This verifies ext4
        // staging, argv preservation, transactional polyMesh copy-back, and
        // failure rollback without requiring a live OpenFOAM installation.
        const fs::path utilityCase = root / "Mesh Case With Spaces";
        const fs::path fakeBin = root / "fake-bin";
        const fs::path bashrc = root / "openfoam-bashrc";
        write(utilityCase / "system/snappyHexMeshDict", "geometry { body {}; }\n");
        write(utilityCase / "constant/triSurface/body.stl", "solid fixture\n");
        write(utilityCase / "constant/polyMesh/points", "original background mesh\n");
        write(utilityCase / "constant/polyMesh/boundary", "original boundary\n");
        write(utilityCase / "constant/geometry/original.msh", "original MSH stays in place\n");
        write(utilityCase / ".cfdworkbench/keep.txt", "Workbench state stays in place\n");
        write(fakeBin / "snappyHexMesh",
              "#!/usr/bin/env bash\n"
              "set -euo pipefail\n"
              "printf 'arguments=%s\\n' \"$*\"\n"
              "mkdir -p constant/polyMesh\n"
              "if [[ ${SNAPPY_FAIL:-0} == 1 ]]; then\n"
              "  printf 'partial failed mesh\\n' > constant/polyMesh/points\n"
              "  exit 42\n"
              "fi\n"
              "printf 'snappy mesh committed\\n' > constant/polyMesh/points\n"
              "printf 'snappy boundary\\n' > constant/polyMesh/boundary\n");
        fs::permissions(fakeBin / "snappyHexMesh",
                        fs::perms::owner_exec | fs::perms::owner_read | fs::perms::owner_write,
                        fs::perm_options::add);
        write(bashrc, "export PATH=" + shellQuote(fakeBin.string()) + ":$PATH\n");

        utilityLaunch.bashrc_path = bashrc.string();
        utilityLaunch.case_directory = utilityCase.string();
        const auto executableUtilityArguments = cfdworkbench::openfoam::buildWslCaseUtilityLaunchArguments(utilityLaunch);

        std::string command = "/bin/bash -c " + shellQuote(executableUtilityArguments[5])
            + " cfdworkbench " + shellQuote(utilityLaunch.bashrc_path)
            + " " + shellQuote(utilityLaunch.case_directory)
            + " " + shellQuote(utilityLaunch.program)
            + " " + shellQuote("-checkGeometry");
        const int utilityStatus = std::system(command.c_str());
        check(utilityStatus == 0, "staged snappyHexMesh mock completes successfully for a case path containing spaces");
        check(readFile(utilityCase / "constant/polyMesh/points") == "snappy mesh committed\n"
                  && readFile(utilityCase / "constant/polyMesh/boundary") == "snappy boundary\n",
              "successful snappyHexMesh staged polyMesh is transactionally committed to the Windows-side case");
        check(readFile(utilityCase / "constant/geometry/original.msh") == "original MSH stays in place\n"
                  && readFile(utilityCase / ".cfdworkbench/keep.txt") == "Workbench state stays in place\n"
                  && fs::is_regular_file(utilityCase / "log.snappyHexMesh"),
              "snappyHexMesh staging preserves source geometry and Workbench state and copies its log back");

        write(bashrc, "export PATH=" + shellQuote(fakeBin.string()) + ":$PATH\nexport SNAPPY_FAIL=1\n");
        const int failedUtilityStatus = std::system(command.c_str());
        bool failedMeshLogFound = false;
        const fs::path failuresDirectory = utilityCase / ".cfdworkbench/failed-runs";
        if (fs::is_directory(failuresDirectory)) {
            for (const auto& entry : fs::directory_iterator(failuresDirectory)) {
                failedMeshLogFound = failedMeshLogFound
                    || fs::is_regular_file(entry.path() / "log.snappyHexMesh");
            }
        }
        check(WIFEXITED(failedUtilityStatus) && WEXITSTATUS(failedUtilityStatus) == 42,
              "failed snappyHexMesh status is propagated instead of reported as success");
        check(readFile(utilityCase / "constant/polyMesh/points") == "snappy mesh committed\n"
                  && failedMeshLogFound,
              "failed snappyHexMesh preserves the previously committed mesh and retains diagnostic output");
#endif

        check(cfdworkbench::openfoam::parseOpenFoamTime("Time = 0.025").value_or(-1.0) == 0.025,
              "plain solver Time line is parsed");
        check(std::abs(cfdworkbench::openfoam::parseOpenFoamTime("  Time = 1.2e-03 ").value_or(-1.0) - 0.0012) < 1e-15,
              "scientific notation and whitespace are parsed");
        check(std::abs(cfdworkbench::openfoam::parseOpenFoamTime("Time = 0.001s").value_or(-1.0) - 0.001) < 1e-15,
              "Foundation 14 Time records with the trailing seconds suffix are parsed");
        check(std::abs(cfdworkbench::openfoam::parseOpenFoamTime("Time = 2.5 s").value_or(-1.0) - 2.5) < 1e-15,
              "a separated seconds suffix is parsed without accepting arbitrary trailing tokens");
        check(!cfdworkbench::openfoam::parseOpenFoamTime("ExecutionTime = 1.2 s"),
              "execution time is not mistaken for simulation time");
        check(!cfdworkbench::openfoam::parseOpenFoamTime("Time = NaN"), "non-finite simulation time is rejected");
        check(!cfdworkbench::openfoam::parseOpenFoamTime("Time = 0.2 extra"), "malformed time lines are rejected");

        using cfdworkbench::openfoam::CheckMeshOutcome;
        using cfdworkbench::openfoam::assessCheckMeshOutput;
        const auto cleanMesh = assessCheckMeshOutput(
            "Checking topology...\nChecking geometry...\nMesh OK.\nEnd\n", 0, true);
        check(cleanMesh.outcome == CheckMeshOutcome::Passed,
              "checkMesh passes only when a normal zero exit contains an explicit Mesh OK marker");

        const auto warningMesh = assessCheckMeshOutput(
            "__CFDW_CHECKMESH_BEGIN__\nCells with small determinant (< 0.001) found, number of cells: 72\n"
            "Failed 1 mesh checks.\n__CFDW_CHECKMESH_END__\n", 0, true);
        check(warningMesh.outcome == CheckMeshOutcome::CompletedWithWarnings,
              "completed mesh-quality failures are distinguished from fatal process failures");

        const auto determinantWarning = assessCheckMeshOutput(
            "Cells with small determinant (< 0.001) found, number of cells: 72\n", 0, true);
        check(determinantWarning.outcome == CheckMeshOutcome::CompletedWithWarnings,
              "small-determinant diagnostics remain visible as mesh-quality warnings");

        const auto usageOnly = assessCheckMeshOutput("Usage: foamRun [OPTIONS]\n", 0, true);
        check(usageOnly.outcome == CheckMeshOutcome::Inconclusive,
              "zero exit with usage text is not mistaken for a successful mesh check");

        const auto fatalMesh = assessCheckMeshOutput("FOAM FATAL IO ERROR: missing points\n", 0, true);
        check(fatalMesh.outcome == CheckMeshOutcome::Failed,
              "OpenFOAM fatal errors are rejected despite a zero process exit code");

        const auto nonzeroMesh = assessCheckMeshOutput("Mesh OK.\n", 19, true);
        check(nonzeroMesh.outcome == CheckMeshOutcome::Failed,
              "a non-zero checkMesh process exit is always classified as failure");

        write(caseDir / "system/controlDict",
              "solver incompressibleFluid;\nstartFrom latestTime;\nstopAt endTime;\nstartTime 5;\nendTime 4;\n");
        bool invalidTimeRejected = false;
        try { (void)cfdworkbench::openfoam::inspectSolverCase(caseDir); }
        catch (const std::exception&) { invalidTimeRejected = true; }
        check(invalidTimeRejected, "endTime earlier than startTime is rejected for stopAt endTime");

        write(caseDir / "system/controlDict", "application foamRun;\nstartFrom latestTime;\n");
        bool missingSolverRejected = false;
        try { (void)cfdworkbench::openfoam::inspectSolverCase(caseDir); }
        catch (const std::exception&) { missingSolverRejected = true; }
        check(missingSolverRejected, "case without Foundation14 solver entry is rejected before launch");

        write(caseDir / "system/controlDict", "solver invalid-name;\n");
        bool unsafeSolverRejected = false;
        try { (void)cfdworkbench::openfoam::inspectSolverCase(caseDir); }
        catch (const std::exception&) { unsafeSolverRejected = true; }
        check(unsafeSolverRejected, "solver names with shell metacharacters are rejected");

        bool missingControlRejected = false;
        try { (void)cfdworkbench::openfoam::inspectSolverCase(root / "missing"); }
        catch (const std::exception&) { missingControlRejected = true; }
        check(missingControlRejected, "missing case/controlDict is rejected");

        cfdworkbench::openfoam::WslSolverLaunchParameters launch;
        launch.distribution = "Ubuntu-24.04";
        launch.bashrc_path = "/opt/openfoam14/etc/bashrc";
        launch.working_directory = "/mnt/c/Case With Spaces";
        launch.pid_file = "/mnt/c/Case With Spaces/.cfdworkbench/foamRun.pid";
        launch.arguments = {"-latestTime", "-time", "2:4"};
        const auto launchArgs = cfdworkbench::openfoam::buildWslSolverLaunchArguments(launch);
        check(launchArgs.size() == 14, "solver launch creates a complete WSL argv vector");
        check(launchArgs[2] == "--exec" && launchArgs[3] == "bash", "solver launch starts the supervised wrapper directly in WSL");
        check(launchArgs.back() == "2:4", "solver option arguments stay as distinct argv values");
        check(launchArgs[5].find("foamRun") == std::string::npos,
              "wrapper does not interpolate solver names into shell source");
        check(launchArgs[5].find("trap") != std::string::npos,
              "solver wrapper removes its marker on exit");
        check(launchArgs[5].find("wait") != std::string::npos,
              "solver wrapper waits for foamRun and propagates its exit status");
        check(launchArgs[5].find("solver_pid=$!") != std::string::npos,
              "solver wrapper records the child PID rather than its own WSL wrapper PID");
        check(launchArgs[5].find("forward_solver_signal") != std::string::npos,
              "wrapper signals are forwarded to the foamRun child on shell termination");
        check(launchArgs[5].find("if ! printf") != std::string::npos
                  && launchArgs[5].find("wait \"$solver_pid\" 2>/dev/null || true") != std::string::npos,
              "solver child is terminated and reaped if writing its PID marker fails");
        check(launchArgs[5].find("cfdw-m6-run.") != std::string::npos
                  && launchArgs[5].find("tar --exclude='./.cfdworkbench'") != std::string::npos,
              "space-containing cases are staged under Linux /tmp without copying Workbench state");
        check(launchArgs[5].find("./constant/geometry") != std::string::npos
                  && launchArgs[5].find("postProcessing") != std::string::npos,
              "staging excludes source geometry and copies solver results back to the original case");
        check(launchArgs[5].find("sync_live_solver_outputs") != std::string::npos
                  && launchArgs[5].find("cfdw-live-${BASHPID}.tmp") != std::string::npos,
              "space-containing solver cases publish atomically copied live function-object tables before foamRun exits");
        check(launchArgs[5].find("stable_time_signatures") != std::string::npos
                  && launchArgs[5].find("initial_time_signatures") != std::string::npos,
              "live field directories are published only after stability checks and only when changed this run");

        const auto stopArgs = cfdworkbench::openfoam::buildWslSolverStopArguments(
            "Ubuntu-24.04", launch.pid_file,
            cfdworkbench::openfoam::WslSolverStopSignal::Terminate);
        check(stopArgs.size() == 9, "stop helper creates a separate WSL command");
        check(stopArgs.back() == "TERM", "normal Stop requests SIGTERM");
        const auto killArgs = cfdworkbench::openfoam::buildWslSolverStopArguments(
            "Ubuntu-24.04", launch.pid_file,
            cfdworkbench::openfoam::WslSolverStopSignal::Kill);
        check(killArgs.back() == "KILL", "escalation requests SIGKILL only after timeout");
        check(stopArgs[5].find("ps -p \"$solver_pid\" -o args=") != std::string::npos,
              "stop helper inspects the recorded process command before signalling it");
        check(stopArgs[5].find("case \"$solver_args\" in foamRun|") != std::string::npos
                  && stopArgs[5].find("*foamRun*") == std::string::npos,
              "stop helper requires foamRun as the command prefix, not an incidental argument");

        bool invalidPidPathRejected = false;
        try {
            (void)cfdworkbench::openfoam::buildWslSolverStopArguments(
                "Ubuntu-24.04", "relative/pid", cfdworkbench::openfoam::WslSolverStopSignal::Terminate);
        } catch (const std::exception&) { invalidPidPathRejected = true; }
        check(invalidPidPathRejected, "relative process marker paths are rejected");
        bool invalidDistributionRejected = false;
        try {
            (void)cfdworkbench::openfoam::buildWslSolverStopArguments(
                "Ubuntu;touch /tmp/x", launch.pid_file,
                cfdworkbench::openfoam::WslSolverStopSignal::Terminate);
        } catch (const std::exception&) { invalidDistributionRejected = true; }
        check(invalidDistributionRejected, "unsafe distribution values are rejected");
        bool invalidSignalRejected = false;
        try {
            (void)cfdworkbench::openfoam::buildWslSolverStopArguments(
                "Ubuntu-24.04", launch.pid_file,
                static_cast<cfdworkbench::openfoam::WslSolverStopSignal>(99));
        } catch (const std::exception&) { invalidSignalRejected = true; }
        check(invalidSignalRejected, "unknown process-stop signal enum values are rejected");
        bool nulPathRejected = false;
        try {
            auto invalidLaunch = launch;
            invalidLaunch.working_directory = std::string("/mnt/c/case\0hidden", 19);
            (void)cfdworkbench::openfoam::buildWslSolverLaunchArguments(invalidLaunch);
        } catch (const std::exception&) { nulPathRejected = true; }
        check(nulPathRejected, "NUL bytes in WSL working directories are rejected");
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "UNCAUGHT: " << error.what() << '\n';
    }
    fs::remove_all(root, ec);
    std::cout << checks << " solver execution checks; " << failures << " failures.\n";
    return failures == 0 ? 0 : 1;
}
