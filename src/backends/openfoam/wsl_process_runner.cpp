#include "backends/openfoam/wsl_process_runner.h"
#include "backends/openfoam/solver_execution.h"

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace cfdworkbench::openfoam {
namespace {

QString decodeUtf8(const QByteArray& bytes)
{
    return QString::fromUtf8(bytes.constData(), bytes.size());
}

QString wslProbeScript()
{
    // The paths and command are fixed by the integration contract. No UI text is
    // inserted into this shell script; all later command arguments are argv data.
    return QStringLiteral(
        ". /etc/os-release 2>/dev/null || true; "
        "printf '__CFDW_OS_ID__=%s\\n' \"${ID:-unknown}\"; "
        "printf '__CFDW_OS_NAME__=%s\\n' \"${PRETTY_NAME:-unknown}\"; "
        "if [ -r /opt/openfoam14/etc/bashrc ]; then "
        ". /opt/openfoam14/etc/bashrc >/dev/null 2>&1 || printf 'OpenFOAM bashrc failed to load\\n' >&2; "
        "else printf 'OpenFOAM bashrc is missing or unreadable\\n' >&2; fi; "
        "printf '__CFDW_OF_VERSION__=%s\\n' \"${WM_PROJECT_VERSION:-}\"; "
        "printf '__CFDW_FOAMRUN__=%s\\n' \"$(command -v foamRun 2>/dev/null || true)\""
    );
}

QStringList toQStringList(const std::vector<std::string>& values)
{
    QStringList result;
    result.reserve(static_cast<qsizetype>(values.size()));
    for (const auto& value : values) {
        result.push_back(QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size())));
    }
    return result;
}

} // namespace

WslProcessRunner::WslProcessRunner(QObject* parent)
    : QObject(parent)
    , m_process()
{
    qRegisterMetaType<WslEnvironmentInfo>();
    connect(&m_process, &QProcess::readyReadStandardOutput,
            this, &WslProcessRunner::readStandardOutput);
    connect(&m_process, &QProcess::readyReadStandardError,
            this, &WslProcessRunner::readStandardError);
    connect(&m_process,
            qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, &WslProcessRunner::processFinished);
    connect(&m_process, &QProcess::errorOccurred,
            this, &WslProcessRunner::processError);
    connect(&m_stopProcess, &QProcess::finished, this,
            [this](int exitCode, QProcess::ExitStatus exitStatus) {
                if (exitStatus != QProcess::NormalExit || exitCode != 0) {
                    const QString detail = decodeUtf8(m_stopProcess.readAllStandardError()).trimmed();
                    emit statusMessage(QStringLiteral("Solver stop helper returned %1. %2")
                                           .arg(exitCode).arg(detail));
                }
            });
    connect(&m_stopProcess, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) {
                if (error == QProcess::FailedToStart) {
                    emit operationFailed(QStringLiteral("Unable to start WSL solver-stop helper: %1")
                                              .arg(m_stopProcess.errorString()));
                }
            });
    m_stopEscalationTimer.setSingleShot(true);
    connect(&m_stopEscalationTimer, &QTimer::timeout, this, [this]() {
        if (m_operation == Operation::SolverRun && m_solverStopRequested
            && m_process.state() != QProcess::NotRunning) {
            emit statusMessage(QStringLiteral("Solver did not exit after SIGTERM; escalating to SIGKILL for its verified foamRun PID."));
            startSolverStopHelper(WslSolverStopSignal::Kill);
        }
    });
}

bool WslProcessRunner::isBusy() const noexcept
{
    return m_process.state() != QProcess::NotRunning || m_operation != Operation::None;
}

bool WslProcessRunner::canStopCurrentCommand() const noexcept
{
    return (m_operation == Operation::RunCommand || m_operation == Operation::SolverRun)
        && m_process.state() != QProcess::NotRunning;
}

bool WslProcessRunner::solverRunActive() const noexcept
{
    return m_operation == Operation::SolverRun && m_process.state() != QProcess::NotRunning;
}

std::string WslProcessRunner::backendName() const
{
    return "OpenFOAM Foundation 14 via WSL2";
}

bool WslProcessRunner::isRunning() const noexcept
{
    return isBusy();
}

void WslProcessRunner::launch(const cfdworkbench::backends::BackendCommand& command)
{
    runOpenFoamCommand(QString::fromUtf8(command.executable.c_str()),
                       [&command]() {
                           QStringList args;
                           for (const auto& argument : command.arguments) {
                               args.push_back(QString::fromUtf8(argument.c_str()));
                           }
                           return args;
                       }(),
                       QString::fromUtf8(command.working_directory.c_str()));
}

void WslProcessRunner::terminate()
{
    stopCurrentCommand();
}

WslEnvironmentInfo WslProcessRunner::environment() const
{
    return m_environment;
}

void WslProcessRunner::detectEnvironment(const QString& preferredDistribution)
{
    if (isBusy()) {
        emit operationFailed(QStringLiteral("A WSL operation is already running."));
        return;
    }

    const QString executable = QStandardPaths::findExecutable(QStringLiteral("wsl.exe"));
    const QString fallback = executable.isEmpty()
        ? QStandardPaths::findExecutable(QStringLiteral("wsl")) : executable;
    if (fallback.isEmpty()) {
        m_environment = {};
        m_environment.diagnostic = QStringLiteral("wsl.exe was not found. Enable WSL2 and ensure the Windows System32 directory is on PATH.");
        emit environmentDetected(m_environment);
        emit operationFailed(m_environment.diagnostic);
        return;
    }

    m_environment = {};
    m_environment.wslAvailable = true;
    m_environment.wslExecutable = fallback;
    m_preferredDistribution = preferredDistribution.trimmed().isEmpty()
        ? QStringLiteral("Ubuntu-24.04") : preferredDistribution.trimmed();
    emit statusMessage(QStringLiteral("Detecting installed WSL distributions…"));
    startProcess(fallback, {QStringLiteral("--list"), QStringLiteral("--verbose")}, Operation::ListDistributions);
}

void WslProcessRunner::runOpenFoamCommand(const QString& program,
                                          const QStringList& arguments,
                                          const QString& workingDirectory)
{
    if (isBusy()) {
        emit operationFailed(QStringLiteral("A WSL operation is already running."));
        return;
    }
    if (!m_environment.wslAvailable || m_selectedDistribution.isEmpty()) {
        emit operationFailed(QStringLiteral("Detect the WSL environment before running an OpenFOAM command."));
        return;
    }
    if (!m_environment.openFoamDetected) {
        emit operationFailed(QStringLiteral("OpenFOAM Foundation 14 was not detected in the selected distribution."));
        return;
    }

    WslLaunchParameters parameters;
    parameters.distribution = m_selectedDistribution.toUtf8().toStdString();
    parameters.bashrc_path = "/opt/openfoam14/etc/bashrc";
    parameters.working_directory = workingDirectory.toUtf8().toStdString();
    parameters.program = program.toUtf8().toStdString();
    parameters.arguments.reserve(static_cast<std::size_t>(arguments.size()));
    for (const auto& argument : arguments) {
        parameters.arguments.push_back(argument.toUtf8().toStdString());
    }

    try {
        const auto argumentsVector = buildWslLaunchArguments(parameters);
        emit statusMessage(QStringLiteral("Running %1 in %2…").arg(program, m_selectedDistribution));
        startProcess(m_environment.wslExecutable,
                     toQStringList(argumentsVector), Operation::RunCommand);
    } catch (const std::exception& error) {
        emit operationFailed(QString::fromUtf8(error.what()));
    }
}

void WslProcessRunner::runOpenFoamCaseUtility(const QString& program,
                                              const QStringList& arguments,
                                              const QString& linuxCaseDirectory)
{
    if (isBusy()) {
        emit operationFailed(QStringLiteral("A WSL operation is already running."));
        return;
    }
    if (!m_environment.wslAvailable || m_selectedDistribution.isEmpty()
        || !m_environment.openFoamDetected) {
        emit operationFailed(QStringLiteral("Detect WSL2 and OpenFOAM Foundation 14 before running a case utility."));
        return;
    }

    WslCaseUtilityLaunchParameters parameters;
    parameters.distribution = m_selectedDistribution.toUtf8().toStdString();
    parameters.bashrc_path = "/opt/openfoam14/etc/bashrc";
    parameters.case_directory = linuxCaseDirectory.toUtf8().toStdString();
    parameters.program = program.toUtf8().toStdString();
    parameters.arguments.reserve(static_cast<std::size_t>(arguments.size()));
    for (const auto& argument : arguments) {
        parameters.arguments.push_back(argument.toUtf8().toStdString());
    }

    try {
        const auto argumentsVector = buildWslCaseUtilityLaunchArguments(parameters);
        emit statusMessage(QStringLiteral("Running %1 in %2…")
                               .arg(program, m_selectedDistribution));
        startProcess(m_environment.wslExecutable,
                     toQStringList(argumentsVector), Operation::RunCommand);
    } catch (const std::exception& error) {
        emit operationFailed(QString::fromUtf8(error.what()));
    }
}

bool WslProcessRunner::runFoamCase(const QString& windowsCaseDirectory,
                                   const QString& linuxCaseDirectory,
                                   const QStringList& arguments,
                                   double startTime,
                                   double endTime,
                                   bool hasEndTime)
{
    if (isBusy()) {
        emit operationFailed(QStringLiteral("A WSL operation is already running."));
        return false;
    }
    if (!m_environment.wslAvailable || m_selectedDistribution.isEmpty()
        || !m_environment.openFoamDetected) {
        emit operationFailed(QStringLiteral("Detect WSL2 and OpenFOAM Foundation 14 before starting a solver."));
        return false;
    }
    if (windowsCaseDirectory.trimmed().isEmpty() || linuxCaseDirectory.trimmed().isEmpty()) {
        emit operationFailed(QStringLiteral("A valid OpenFOAM case directory is required."));
        return false;
    }

    const QDir windowsCase(windowsCaseDirectory);
    const QString appDirectory = windowsCase.filePath(QStringLiteral(".cfdworkbench"));
    if (!QDir().mkpath(appDirectory)) {
        emit operationFailed(QStringLiteral("Unable to create the case-local .cfdworkbench directory for the solver log."));
        return false;
    }
    closeSolverLog();
    m_solverLogFile.setFileName(QDir(appDirectory).filePath(QStringLiteral("foamRun.log")));
    if (!m_solverLogFile.open(QIODevice::WriteOnly | QIODevice::Append)) {
        emit operationFailed(QStringLiteral("Unable to open the solver log file: %1").arg(m_solverLogFile.errorString()));
        return false;
    }
    const QByteArray header = QStringLiteral("\n===== CFD Workbench foamRun started %1 =====\nCase: %2\nArguments:")
        .arg(QDateTime::currentDateTime().toString(Qt::ISODateWithMs), windowsCaseDirectory).toUtf8();
    m_solverLogFile.write(header);
    for (const QString& argument : arguments) {
        m_solverLogFile.write(QByteArrayLiteral(" "));
        m_solverLogFile.write(argument.toUtf8());
    }
    m_solverLogFile.write(QByteArrayLiteral("\n"));
    m_solverLogFile.flush();

    WslSolverLaunchParameters parameters;
    parameters.distribution = m_selectedDistribution.toUtf8().toStdString();
    parameters.bashrc_path = "/opt/openfoam14/etc/bashrc";
    parameters.working_directory = linuxCaseDirectory.toUtf8().toStdString();
    parameters.pid_file = (linuxCaseDirectory + QStringLiteral("/.cfdworkbench/foamRun.pid")).toUtf8().toStdString();
    parameters.program = "foamRun";
    for (const QString& argument : arguments) parameters.arguments.push_back(argument.toUtf8().toStdString());

    try {
        const auto builtArguments = buildWslSolverLaunchArguments(parameters);
        const QStringList qArguments = toQStringList(builtArguments);
        m_solverPidFileLinux = QString::fromUtf8(parameters.pid_file.c_str());
        m_solverDistribution = m_selectedDistribution;
        m_solverStopRequested = false;
        m_solverStartTime = std::isfinite(startTime) ? startTime : 0.0;
        m_solverEndTime = std::isfinite(endTime) ? endTime : 0.0;
        m_solverHasEndTime = hasEndTime && std::isfinite(endTime) && endTime > startTime;
        m_solverTimeLineBuffer.clear();
        emit solverRunStateChanged(QStringLiteral("Starting solver"));
        emit statusMessage(QStringLiteral("Launching foamRun for solver '%1' in %2…")
                               .arg(m_environment.openFoamVersion, windowsCaseDirectory));
        startProcess(m_environment.wslExecutable, qArguments, Operation::SolverRun);
        return true;
    } catch (const std::exception& error) {
        closeSolverLog();
        const QString message = QString::fromUtf8(error.what());
        emit operationFailed(message);
        return false;
    }
}

void WslProcessRunner::stopCurrentCommand()
{
    if (m_process.state() == QProcess::NotRunning
        || (m_operation != Operation::RunCommand && m_operation != Operation::SolverRun)) {
        emit statusMessage(QStringLiteral("No OpenFOAM command is running."));
        return;
    }

    if (m_operation == Operation::SolverRun) {
        if (m_solverStopRequested) {
            emit statusMessage(QStringLiteral("Solver stop has already been requested."));
            return;
        }
        m_solverStopRequested = true;
        emit solverRunStateChanged(QStringLiteral("Stopping solver"));
        emit statusMessage(QStringLiteral("Requesting SIGTERM for the verified foamRun process…"));
        startSolverStopHelper(WslSolverStopSignal::Terminate);
        m_stopEscalationTimer.start(8000);
        return;
    }

    emit statusMessage(QStringLiteral("Requesting WSL utility termination…"));
    m_process.terminate();
    QTimer::singleShot(2500, this, [this]() {
        if (m_operation == Operation::RunCommand && m_process.state() != QProcess::NotRunning) {
            emit statusMessage(QStringLiteral("The WSL utility launcher did not stop promptly; forcing termination."));
            m_process.kill();
        }
    });
}

void WslProcessRunner::readStandardOutput()
{
    const QByteArray chunk = m_process.readAllStandardOutput();
    m_standardOutput.append(chunk);
    if (m_operation == Operation::SolverRun && m_solverLogFile.isOpen()) {
        m_solverLogFile.write(chunk);
        m_solverLogFile.flush();
        consumeSolverTimeLines(chunk);
    }
    constexpr qsizetype maxBufferedBytes = 1024 * 1024;
    if (m_standardOutput.size() > maxBufferedBytes) {
        m_standardOutput.remove(0, m_standardOutput.size() - maxBufferedBytes);
    }
    if ((m_operation == Operation::RunCommand || m_operation == Operation::SolverRun) && !chunk.isEmpty()) {
        emit outputReceived(decodeUtf8(chunk), false);
    }
}

void WslProcessRunner::readStandardError()
{
    const QByteArray chunk = m_process.readAllStandardError();
    m_standardError.append(chunk);
    if (m_operation == Operation::SolverRun && m_solverLogFile.isOpen()) {
        m_solverLogFile.write(chunk);
        m_solverLogFile.flush();
    }
    constexpr qsizetype maxBufferedBytes = 1024 * 1024;
    if (m_standardError.size() > maxBufferedBytes) {
        m_standardError.remove(0, m_standardError.size() - maxBufferedBytes);
    }
    if ((m_operation == Operation::RunCommand || m_operation == Operation::SolverRun) && !chunk.isEmpty()) {
        emit outputReceived(decodeUtf8(chunk), true);
    }
}

void WslProcessRunner::processFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    readStandardOutput();
    readStandardError();
    if (m_operation == Operation::SolverRun) consumeSolverTimeLines(QByteArray("\n"));
    const Operation finishedOperation = m_operation;
    m_operation = Operation::None;

    if (finishedOperation == Operation::ListDistributions) {
        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            const QString detail = decodeUtf8(m_standardError).trimmed();
            const QString message = detail.isEmpty()
                ? QStringLiteral("wsl.exe --list --verbose failed with exit code %1.").arg(exitCode)
                : detail;
            m_environment.diagnostic = message;
            emit environmentDetected(m_environment);
            emit operationFailed(message);
            emit statusMessage(message);
            return;
        }
        handleDistributionList();
        return;
    }

    if (finishedOperation == Operation::ProbeEnvironment) {
        handleEnvironmentProbe(exitCode, exitStatus);
        return;
    }

    if (finishedOperation == Operation::RunCommand || finishedOperation == Operation::SolverRun) {
        const bool normal = exitStatus == QProcess::NormalExit;
        emit commandFinished(exitCode, normal);
        if (finishedOperation == Operation::SolverRun) {
            m_stopEscalationTimer.stop();
            closeSolverLog();
            const bool stopped = m_solverStopRequested;
            emit solverRunFinished(exitCode, normal, stopped);
            if (stopped) {
                emit solverRunStateChanged(QStringLiteral("Stopped by user"));
                emit statusMessage(QStringLiteral("foamRun stopped by user. Case data and latest written time directories were preserved."));
            } else if (normal && exitCode == 0) {
                emit solverRunStateChanged(QStringLiteral("Completed successfully"));
                emit statusMessage(QStringLiteral("foamRun completed successfully."));
            } else {
                emit solverRunStateChanged(QStringLiteral("Failed"));
                const QString detail = decodeUtf8(m_standardError).trimmed();
                emit statusMessage(QStringLiteral("foamRun failed (exit code %1). %2")
                                       .arg(exitCode).arg(detail));
            }
            return;
        }
        if (normal && exitCode == 0) {
            emit statusMessage(QStringLiteral("OpenFOAM command completed successfully."));
        } else {
            const QString detail = decodeUtf8(m_standardError).trimmed();
            emit statusMessage(QStringLiteral("OpenFOAM command failed (exit code %1). %2")
                                   .arg(exitCode).arg(detail));
        }
        return;
    }
}

void WslProcessRunner::processError(QProcess::ProcessError error)
{
    if (error == QProcess::FailedToStart && !m_failureReported) {
        m_failureReported = true;
        const Operation failedOperation = m_operation;
        const QString message = QStringLiteral("Unable to start WSL process: %1").arg(m_process.errorString());
        m_environment.diagnostic = message;
        m_operation = Operation::None;
        if (failedOperation == Operation::SolverRun) {
            m_stopEscalationTimer.stop();
            closeSolverLog();
            emit solverRunFinished(-1, false, false);
            emit solverRunStateChanged(QStringLiteral("Failed to start"));
        }
        emit operationFailed(message);
        if (m_environment.wslAvailable) {
            emit environmentDetected(m_environment);
        }
        emit statusMessage(message);
    }
}

void WslProcessRunner::startProcess(const QString& program,
                                    const QStringList& arguments,
                                    Operation operation)
{
    resetProcessBuffers();
    m_failureReported = false;
    m_operation = operation;
    m_process.setProgram(program);
    m_process.setArguments(arguments);
    m_process.setProcessChannelMode(QProcess::SeparateChannels);
    m_process.start();
    emit statusMessage(QStringLiteral("Started process: %1").arg(program));
}

void WslProcessRunner::startEnvironmentProbe()
{
    emit statusMessage(QStringLiteral("Checking Ubuntu and OpenFOAM Foundation 14 in %1…")
                           .arg(m_selectedDistribution));
    startProcess(m_environment.wslExecutable,
                 {QStringLiteral("-d"), m_selectedDistribution,
                  QStringLiteral("--exec"), QStringLiteral("bash"), QStringLiteral("-c"),
                  wslProbeScript()},
                 Operation::ProbeEnvironment);
}

void WslProcessRunner::handleDistributionList()
{
    const auto parsed = parseWslDistributionList(
        std::string_view(m_standardOutput.constData(), static_cast<std::size_t>(m_standardOutput.size())));

    m_environment.distributions.clear();
    m_selectedDistribution.clear();
    for (const auto& distribution : parsed) {
        const QString name = QString::fromUtf8(distribution.name.data(), static_cast<qsizetype>(distribution.name.size()));
        m_environment.distributions.push_back(name);
        if (distribution.isUbuntu() && distribution.isWsl2()
            && name.compare(m_preferredDistribution, Qt::CaseInsensitive) == 0) {
            m_selectedDistribution = name;
        }
    }
    if (m_selectedDistribution.isEmpty()) {
        const auto ubuntu = std::find_if(parsed.begin(), parsed.end(), [](const WslDistribution& item) {
            return item.isUbuntu() && item.isWsl2();
        });
        if (ubuntu != parsed.end()) {
            m_selectedDistribution = QString::fromUtf8(ubuntu->name.data(), static_cast<qsizetype>(ubuntu->name.size()));
        }
    }

    if (m_selectedDistribution.isEmpty()) {
        const QString message = parsed.empty()
            ? QStringLiteral("No WSL distributions were returned. Install or register an Ubuntu WSL2 distribution.")
            : QStringLiteral("No Ubuntu WSL2 distribution was found. Discovered: %1")
                  .arg(m_environment.distributions.join(QStringLiteral(", ")));
        m_environment.diagnostic = message;
        emit environmentDetected(m_environment);
        emit operationFailed(message);
        emit statusMessage(message);
        return;
    }

    const auto selected = std::find_if(parsed.begin(), parsed.end(), [this](const WslDistribution& item) {
        return QString::fromUtf8(item.name.data(), static_cast<qsizetype>(item.name.size())) == m_selectedDistribution;
    });
    if (selected == parsed.end() || !selected->isWsl2()) {
        const QString message = QStringLiteral("The selected Ubuntu distribution is not running under WSL2 (version 2).");
        m_environment.diagnostic = message;
        emit environmentDetected(m_environment);
        emit operationFailed(message);
        emit statusMessage(message);
        return;
    }

    startEnvironmentProbe();
}

void WslProcessRunner::handleEnvironmentProbe(int exitCode, QProcess::ExitStatus exitStatus)
{
    const std::string output(m_standardOutput.constData(), static_cast<std::size_t>(m_standardOutput.size()));
    const OpenFoamProbeResult probe = parseOpenFoamProbe(output);
    const bool probeSucceeded = exitStatus == QProcess::NormalExit && exitCode == 0;
    m_environment.ubuntuDetected = exitStatus == QProcess::NormalExit && probe.isUbuntu();
    m_environment.distribution = m_selectedDistribution;
    m_environment.ubuntuVersion = QString::fromUtf8(probe.os_pretty_name.c_str());
    m_environment.openFoamVersion = QString::fromUtf8(probe.openfoam_version.c_str());
    m_environment.foamRunPath = QString::fromUtf8(probe.foam_run_path.c_str());
    m_environment.openFoamDetected = probeSucceeded && m_environment.ubuntuDetected
        && m_environment.openFoamVersion == QStringLiteral("14")
        && !m_environment.foamRunPath.isEmpty();

    if (exitStatus != QProcess::NormalExit || exitCode != 0) {
        const QString stderrText = decodeUtf8(m_standardError).trimmed();
        m_environment.diagnostic = stderrText.isEmpty()
            ? QStringLiteral("The Ubuntu/OpenFOAM probe failed (exit code %1).").arg(exitCode)
            : stderrText;
    } else if (!m_environment.ubuntuDetected) {
        m_environment.diagnostic = QStringLiteral("The selected distribution did not identify itself as Ubuntu.");
    } else if (!m_environment.openFoamDetected) {
        const QString detail = decodeUtf8(m_standardError).trimmed();
        m_environment.diagnostic = QStringLiteral("Ubuntu was detected, but OpenFOAM Foundation 14 or foamRun was not found at the expected installation.");
        if (!detail.isEmpty()) {
            m_environment.diagnostic += QStringLiteral(" ") + detail;
        }
    } else {
        m_environment.diagnostic = QStringLiteral("Ubuntu and OpenFOAM Foundation 14 detected successfully.");
    }

    emit environmentDetected(m_environment);
    emit statusMessage(m_environment.diagnostic);
}

void WslProcessRunner::consumeSolverTimeLines(const QByteArray& chunk)
{
    m_solverTimeLineBuffer.append(chunk);
    constexpr qsizetype maxPendingLineBytes = 64 * 1024;
    if (m_solverTimeLineBuffer.size() > maxPendingLineBytes) {
        const qsizetype lastNewline = m_solverTimeLineBuffer.lastIndexOf('\n');
        if (lastNewline >= 0) m_solverTimeLineBuffer.remove(0, lastNewline + 1);
        else m_solverTimeLineBuffer.clear();
    }
    qsizetype newline = -1;
    while ((newline = m_solverTimeLineBuffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_solverTimeLineBuffer.left(newline).trimmed();
        m_solverTimeLineBuffer.remove(0, newline + 1);
        const auto value = cfdworkbench::openfoam::parseOpenFoamTime(
            std::string_view(line.constData(), static_cast<std::size_t>(line.size())));
        if (value) {
            emit solverTimeUpdated(*value, m_solverStartTime, m_solverEndTime, m_solverHasEndTime);
        }
    }
}

void WslProcessRunner::startSolverStopHelper(WslSolverStopSignal signal)
{
    if (m_stopProcess.state() != QProcess::NotRunning) return;
    try {
        const auto arguments = buildWslSolverStopArguments(
            m_solverDistribution.toUtf8().toStdString(),
            m_solverPidFileLinux.toUtf8().toStdString(), signal);
        m_stopProcess.setProgram(m_environment.wslExecutable);
        m_stopProcess.setArguments(toQStringList(arguments));
        m_stopProcess.setProcessChannelMode(QProcess::SeparateChannels);
        m_stopProcess.start();
    } catch (const std::exception& error) {
        emit operationFailed(QString::fromUtf8(error.what()));
    }
}

void WslProcessRunner::closeSolverLog()
{
    if (m_solverLogFile.isOpen()) {
        m_solverLogFile.flush();
        m_solverLogFile.close();
    }
}

void WslProcessRunner::resetProcessBuffers()
{
    m_standardOutput.clear();
    m_standardError.clear();
    m_solverTimeLineBuffer.clear();
}

} // namespace cfdworkbench::openfoam
