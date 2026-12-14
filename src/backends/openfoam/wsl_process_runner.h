#pragma once

#include "backends/openfoam/wsl_utils.h"
#include "backends/common/process_backend.h"

#include <QMetaType>
#include <QFile>
#include <QByteArray>
#include <QTimer>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

namespace cfdworkbench::openfoam {

struct WslEnvironmentInfo {
    bool wslAvailable = false;
    bool ubuntuDetected = false;
    bool openFoamDetected = false;
    QString wslExecutable;
    QString distribution;
    QString ubuntuVersion;
    QString openFoamVersion;
    QString foamRunPath;
    QStringList distributions;
    QString diagnostic;
};

class WslProcessRunner final : public QObject, public cfdworkbench::backends::IProcessBackend {
    Q_OBJECT

public:
    explicit WslProcessRunner(QObject* parent = nullptr);

    [[nodiscard]] bool isBusy() const noexcept;
    [[nodiscard]] bool canStopCurrentCommand() const noexcept;
    [[nodiscard]] std::string backendName() const override;
    [[nodiscard]] bool isRunning() const noexcept override;
    void launch(const cfdworkbench::backends::BackendCommand& command) override;
    void terminate() override;
    [[nodiscard]] WslEnvironmentInfo environment() const;

    void detectEnvironment(const QString& preferredDistribution = QStringLiteral("Ubuntu-24.04"));
    void runOpenFoamCommand(const QString& program,
                            const QStringList& arguments = {},
                            const QString& workingDirectory = {});
    void runOpenFoamCaseUtility(const QString& program,
                                const QStringList& arguments,
                                const QString& linuxCaseDirectory);
    bool runFoamCase(const QString& windowsCaseDirectory,
                     const QString& linuxCaseDirectory,
                     const QStringList& arguments,
                     double startTime,
                     double endTime,
                     bool hasEndTime);
    void stopCurrentCommand();
    [[nodiscard]] bool solverRunActive() const noexcept;

signals:
    void outputReceived(const QString& text, bool standardError);
    void statusMessage(const QString& message);
    void environmentDetected(const cfdworkbench::openfoam::WslEnvironmentInfo& info);
    void commandFinished(int exitCode, bool normalExit);
    void operationFailed(const QString& message);
    void solverTimeUpdated(double currentTime, double startTime, double endTime, bool hasEndTime);
    void solverRunFinished(int exitCode, bool normalExit, bool stoppedByUser);
    void solverRunStateChanged(const QString& state);

private slots:
    void readStandardOutput();
    void readStandardError();
    void processFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void processError(QProcess::ProcessError error);

private:
    enum class Operation { None, ListDistributions, ProbeEnvironment, RunCommand, SolverRun };

    void startProcess(const QString& program, const QStringList& arguments, Operation operation);
    void startEnvironmentProbe();
    void handleDistributionList();
    void handleEnvironmentProbe(int exitCode, QProcess::ExitStatus exitStatus);
    void resetProcessBuffers();
    void consumeSolverTimeLines(const QByteArray& chunk);
    void startSolverStopHelper(WslSolverStopSignal signal);
    void closeSolverLog();

    QProcess m_process;
    QProcess m_stopProcess;
    QTimer m_stopEscalationTimer;
    QFile m_solverLogFile;
    QByteArray m_solverTimeLineBuffer;
    QString m_solverPidFileLinux;
    QString m_solverDistribution;
    bool m_solverStopRequested = false;
    double m_solverStartTime = 0.0;
    double m_solverEndTime = 0.0;
    bool m_solverHasEndTime = false;
    Operation m_operation = Operation::None;
    QByteArray m_standardOutput;
    QByteArray m_standardError;
    WslEnvironmentInfo m_environment;
    QString m_preferredDistribution = QStringLiteral("Ubuntu-24.04");
    QString m_selectedDistribution;
    bool m_failureReported = false;
};

} // namespace cfdworkbench::openfoam

Q_DECLARE_METATYPE(cfdworkbench::openfoam::WslEnvironmentInfo)
