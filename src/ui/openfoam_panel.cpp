#include "ui/openfoam_panel.h"

#include "backends/openfoam/wsl_process_runner.h"
#include "backends/openfoam/wsl_utils.h"
#include "backends/openfoam/solver_execution.h"
#include "backends/openfoam/three_d_case_generator.h"

#include <QColor>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPalette>
#include <QProgressBar>
#include <QFileInfo>
#include <QSet>
#include <QDir>
#include <QPushButton>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QScrollArea>

#include <exception>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>

namespace {

QString checkMeshOutcomeName(cfdworkbench::openfoam::CheckMeshOutcome outcome)
{
    using cfdworkbench::openfoam::CheckMeshOutcome;
    switch (outcome) {
    case CheckMeshOutcome::Failed: return QStringLiteral("failed");
    case CheckMeshOutcome::CompletedWithWarnings: return QStringLiteral("completed with warnings");
    case CheckMeshOutcome::Passed: return QStringLiteral("passed");
    case CheckMeshOutcome::Inconclusive: return QStringLiteral("inconclusive");
    }
    return QStringLiteral("inconclusive");
}

std::string utf8String(const QString& value)
{
    const QByteArray bytes = value.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

} // namespace

OpenFoamPanel::OpenFoamPanel(QWidget* parent)
    : QWidget(parent)
    , m_runner(new cfdworkbench::openfoam::WslProcessRunner(this))
{
    setObjectName(QStringLiteral("openFoamIntegrationPanel"));

    auto* outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(0, 0, 0, 0);
    outerLayout->setSpacing(0);

    auto* scrollArea = new QScrollArea(this);
    scrollArea->setObjectName(QStringLiteral("openFoamIntegrationScrollArea"));
    scrollArea->setWidgetResizable(true);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    auto* contentWidget = new QWidget(scrollArea);
    auto* root = new QVBoxLayout(contentWidget);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(9);

    auto* environmentGroup = new QGroupBox(QStringLiteral("WSL2 / OpenFOAM Environment"), this);
    auto* environmentLayout = new QVBoxLayout(environmentGroup);
    auto* distributionRow = new QHBoxLayout;
    distributionRow->addWidget(new QLabel(QStringLiteral("Distribution:"), environmentGroup));
    m_distributionCombo = new QComboBox(environmentGroup);
    m_distributionCombo->setObjectName(QStringLiteral("wslDistributionCombo"));
    m_distributionCombo->setEditable(false);
    m_distributionCombo->addItem(QStringLiteral("Ubuntu-24.04"), QStringLiteral("Ubuntu-24.04"));
    distributionRow->addWidget(m_distributionCombo, 1);
    m_detectButton = new QPushButton(QStringLiteral("Detect Environment"), environmentGroup);
    m_detectButton->setObjectName(QStringLiteral("detectWslEnvironmentButton"));
    distributionRow->addWidget(m_detectButton);
    environmentLayout->addLayout(distributionRow);

    m_environmentSummary = new QLabel(
        QStringLiteral("Not detected. Select Detect Environment to inspect WSL2, Ubuntu and OpenFOAM 14."),
        environmentGroup);
    m_environmentSummary->setObjectName(QStringLiteral("openFoamEnvironmentSummary"));
    m_environmentSummary->setWordWrap(true);
    m_environmentSummary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    environmentLayout->addWidget(m_environmentSummary);
    root->addWidget(environmentGroup);

    auto* commandGroup = new QGroupBox(QStringLiteral("Backend Command Test"), this);
    auto* commandLayout = new QVBoxLayout(commandGroup);
    auto* commandButtons = new QHBoxLayout;
    m_helpButton = new QPushButton(QStringLiteral("Run foamRun -help"), commandGroup);
    m_helpButton->setObjectName(QStringLiteral("runFoamHelpButton"));
    m_stopButton = new QPushButton(QStringLiteral("Stop"), commandGroup);
    m_stopButton->setObjectName(QStringLiteral("stopWslCommandButton"));
    m_helpButton->setEnabled(false);
    m_stopButton->setEnabled(false);
    commandButtons->addWidget(m_helpButton);
    commandButtons->addWidget(m_stopButton);
    commandButtons->addStretch(1);
    commandLayout->addLayout(commandButtons);
    commandLayout->addWidget(new QLabel(
        QStringLiteral("The test launches the installed OpenFOAM solver utility through wsl.exe. No case is modified."),
        commandGroup));
    root->addWidget(commandGroup);

    auto* solverGroup = new QGroupBox(QStringLiteral("Solver Execution"), this);
    auto* solverLayout = new QVBoxLayout(solverGroup);
    m_solverStateLabel = new QLabel(QStringLiteral("Idle — select Solution → Run Simulation after preparing a case."), solverGroup);
    m_solverStateLabel->setObjectName(QStringLiteral("solverRunState"));
    m_solverStateLabel->setWordWrap(true);
    solverLayout->addWidget(m_solverStateLabel);
    m_solverTimeLabel = new QLabel(QStringLiteral("Simulation time: —"), solverGroup);
    m_solverTimeLabel->setObjectName(QStringLiteral("solverSimulationTime"));
    solverLayout->addWidget(m_solverTimeLabel);
    m_solverProgress = new QProgressBar(solverGroup);
    m_solverProgress->setObjectName(QStringLiteral("solverTimeProgress"));
    m_solverProgress->setRange(0, 100);
    m_solverProgress->setValue(0);
    m_solverProgress->setFormat(QStringLiteral("Not running"));
    solverLayout->addWidget(m_solverProgress);
    root->addWidget(solverGroup);

    auto* pathGroup = new QGroupBox(QStringLiteral("Windows / WSL Path Conversion"), this);
    auto* pathLayout = new QFormLayout(pathGroup);
    m_windowsPathEdit = new QLineEdit(QStringLiteral("C:\\CFDWorkbench\\projects"), pathGroup);
    m_windowsPathEdit->setObjectName(QStringLiteral("windowsPathInput"));
    auto* convertButton = new QPushButton(QStringLiteral("Convert to WSL path"), pathGroup);
    convertButton->setObjectName(QStringLiteral("convertWindowsPathButton"));
    auto* convertRow = new QHBoxLayout;
    convertRow->addWidget(m_windowsPathEdit, 1);
    convertRow->addWidget(convertButton);
    pathLayout->addRow(QStringLiteral("Windows path:"), convertRow);
    m_pathResult = new QLabel(QStringLiteral("Converted WSL path will appear here."), pathGroup);
    m_pathResult->setObjectName(QStringLiteral("wslPathConversionResult"));
    m_pathResult->setWordWrap(true);
    m_pathResult->setTextInteractionFlags(Qt::TextSelectableByMouse);
    pathLayout->addRow(QStringLiteral("WSL path:"), m_pathResult);

    m_wslPathEdit = new QLineEdit(QStringLiteral("/mnt/c/CFDWorkbench/projects"), pathGroup);
    m_wslPathEdit->setObjectName(QStringLiteral("wslPathInput"));
    auto* reverseConvertButton = new QPushButton(QStringLiteral("Convert to Windows path"), pathGroup);
    reverseConvertButton->setObjectName(QStringLiteral("convertWslPathButton"));
    auto* reverseConvertRow = new QHBoxLayout;
    reverseConvertRow->addWidget(m_wslPathEdit, 1);
    reverseConvertRow->addWidget(reverseConvertButton);
    pathLayout->addRow(QStringLiteral("WSL path:"), reverseConvertRow);
    m_windowsPathResult = new QLabel(QStringLiteral("Converted Windows path will appear here."), pathGroup);
    m_windowsPathResult->setObjectName(QStringLiteral("windowsPathConversionResult"));
    m_windowsPathResult->setWordWrap(true);
    m_windowsPathResult->setTextInteractionFlags(Qt::TextSelectableByMouse);
    pathLayout->addRow(QStringLiteral("Windows path:"), m_windowsPathResult);
    root->addWidget(pathGroup);

    auto* outputGroup = new QGroupBox(QStringLiteral("WSL / OpenFOAM Output"), this);
    auto* outputLayout = new QVBoxLayout(outputGroup);
    m_output = new QTextEdit(outputGroup);
    m_output->setObjectName(QStringLiteral("openFoamCommandOutput"));
    m_output->setReadOnly(true);
    m_output->setLineWrapMode(QTextEdit::NoWrap);
    m_output->document()->setMaximumBlockCount(5000);
    m_output->setPlaceholderText(QStringLiteral("WSL detection output, OpenFOAM stdout and stderr will appear here."));
    outputLayout->addWidget(m_output);
    root->addWidget(outputGroup, 1);
    scrollArea->setWidget(contentWidget);
    outerLayout->addWidget(scrollArea);

    connect(m_detectButton, &QPushButton::clicked, this, &OpenFoamPanel::detectEnvironment);
    connect(m_helpButton, &QPushButton::clicked, this, [this]() {
        m_runner->runOpenFoamCommand(QStringLiteral("foamRun"), {QStringLiteral("-help")});
    });
    connect(m_stopButton, &QPushButton::clicked, m_runner, &cfdworkbench::openfoam::WslProcessRunner::stopCurrentCommand);
    connect(convertButton, &QPushButton::clicked, this, [this]() {
        try {
            const auto distribution = selectedDistribution().toUtf8().toStdString();
            const auto path = m_windowsPathEdit->text().toUtf8().toStdString();
            const std::string converted = cfdworkbench::openfoam::windowsPathToWsl(path, distribution);
            m_pathResult->setText(QString::fromUtf8(converted.c_str()));
            emit logMessage(QStringLiteral("Converted Windows path %1 to %2.")
                                .arg(m_windowsPathEdit->text(), m_pathResult->text()));
        } catch (const std::exception& error) {
            m_pathResult->setText(QStringLiteral("Error: %1").arg(QString::fromUtf8(error.what())));
        }
    });
    connect(reverseConvertButton, &QPushButton::clicked, this, [this]() {
        try {
            const auto distribution = selectedDistribution().toUtf8().toStdString();
            const auto path = m_wslPathEdit->text().toUtf8().toStdString();
            const std::string converted = cfdworkbench::openfoam::wslPathToWindows(path, distribution);
            m_windowsPathResult->setText(QString::fromUtf8(converted.c_str()));
            emit logMessage(QStringLiteral("Converted WSL path %1 to %2.")
                                .arg(m_wslPathEdit->text(), m_windowsPathResult->text()));
        } catch (const std::exception& error) {
            m_windowsPathResult->setText(QStringLiteral("Error: %1").arg(QString::fromUtf8(error.what())));
        }
    });
    connect(m_runner, &cfdworkbench::openfoam::WslProcessRunner::outputReceived,
            this, [this](const QString& text, bool standardError) {
                appendOutput(text, standardError);
                if (m_meshConversionPending || m_meshCheckPending) {
                    m_meshCheckOutput += text;
                    constexpr qsizetype maximumBufferedOutput = 8 * 1024 * 1024;
                    if (m_meshCheckOutput.size() > maximumBufferedOutput) {
                        m_meshCheckOutput.remove(0, m_meshCheckOutput.size() - maximumBufferedOutput);
                    }
                }
            });
    connect(m_runner, &cfdworkbench::openfoam::WslProcessRunner::statusMessage,
            this, [this](const QString& message) {
                appendOutput(message + QLatin1Char('\n'), false);
                emit backendStatusChanged(message);
            });
    connect(m_runner, &cfdworkbench::openfoam::WslProcessRunner::operationFailed,
            this, [this](const QString& message) {
                appendOutput(QStringLiteral("ERROR: ") + message + QLatin1Char('\n'), true);
                emit logMessage(QStringLiteral("OpenFOAM integration: %1").arg(message));
                emit backendStatusChanged(QStringLiteral("Backend: %1").arg(message));
                // runOpenFoamCommand can fail before QProcess starts (WSL
                // unavailable, Foundation not detected, or another operation
                // already active). Do not leave the conversion marked pending.
                if (m_meshConversionPending) {
                    const QString failedCase = m_pendingMeshConversionCase;
                    m_meshConversionPending = false;
                    m_pendingMeshConversionCase.clear();
                    m_meshCheckOutput.clear();
                    emit meshConversionFinished(failedCase, -1, false, QStringLiteral("failed"), message);
                }
                if (m_meshCheckPending) {
                    const QString failedCase = m_pendingMeshCheckCase;
                    m_meshCheckPending = false;
                    m_pendingMeshCheckCase.clear();
                    m_meshCheckOutput.clear();
                    emit logMessage(QStringLiteral("checkMesh could not start for %1: %2").arg(failedCase, message));
                }
                if (m_postProcessingUtilityPending) {
                    m_postProcessingUtilityPending = false;
                    emit postProcessingUtilityFinished(-1, false);
                }
                // A pre-launch failure is reported synchronously while the
                // runner is idle. Do not clear a utility that is already
                // running if another panel action reports an independent error.
                if (m_caseUtilityPending && !m_runner->isBusy()) {
                    const QString failedCase = m_pendingCaseUtilityDirectory;
                    const QString failedProgram = m_pendingCaseUtilityProgram;
                    m_caseUtilityPending = false;
                    m_pendingCaseUtilityDirectory.clear();
                    m_pendingCaseUtilityProgram.clear();
                    emit caseUtilityFinished(failedCase, failedProgram, -1, false);
                }
            });
    connect(m_runner, &cfdworkbench::openfoam::WslProcessRunner::environmentDetected,
            this, [this](const cfdworkbench::openfoam::WslEnvironmentInfo& info) {
                const QString current = m_distributionCombo->currentData().toString();
                m_distributionCombo->clear();
                for (const QString& item : info.distributions) {
                    m_distributionCombo->addItem(item, item);
                }
                const int preferredIndex = m_distributionCombo->findData(
                    info.distribution.isEmpty() ? current : info.distribution);
                if (preferredIndex >= 0) {
                    m_distributionCombo->setCurrentIndex(preferredIndex);
                }
                updateEnvironmentPresentation();
                emit solverControlAvailabilityChanged(info.openFoamDetected, m_runner->solverRunActive());
                emit logMessage(QStringLiteral("WSL environment detection completed: %1").arg(info.diagnostic));
            });
    connect(m_runner, &cfdworkbench::openfoam::WslProcessRunner::commandFinished,
            this, [this](int exitCode, bool normalExit) {
                m_stopButton->setEnabled(false);
                m_helpButton->setEnabled(m_runner->environment().openFoamDetected);
                emit logMessage(QStringLiteral("OpenFOAM command finished. Exit code: %1; normal exit: %2")
                                    .arg(exitCode).arg(normalExit ? QStringLiteral("yes") : QStringLiteral("no")));
                if (m_meshConversionPending) {
                    const QString completedCase = m_pendingMeshConversionCase;
                    m_meshConversionPending = false;
                    m_pendingMeshConversionCase.clear();
                    const auto assessment = cfdworkbench::openfoam::assessCheckMeshOutput(
                        utf8String(m_meshCheckOutput), exitCode, normalExit);
                    const QString status = checkMeshOutcomeName(assessment.outcome);
                    const QString summary = QString::fromUtf8(assessment.summary.c_str());
                    appendOutput(QStringLiteral("\nCFD Workbench checkMesh assessment: %1\n%2\n")
                                     .arg(status, summary), assessment.outcome == cfdworkbench::openfoam::CheckMeshOutcome::Failed
                                         || assessment.outcome == cfdworkbench::openfoam::CheckMeshOutcome::Inconclusive);
                    m_meshCheckOutput.clear();
                    emit meshConversionFinished(completedCase, exitCode, normalExit, status, summary);
                } else if (m_meshCheckPending) {
                    const QString completedCase = m_pendingMeshCheckCase;
                    m_meshCheckPending = false;
                    m_pendingMeshCheckCase.clear();
                    const auto assessment = cfdworkbench::openfoam::assessCheckMeshOutput(
                        utf8String(m_meshCheckOutput), exitCode, normalExit);
                    const QString status = checkMeshOutcomeName(assessment.outcome);
                    const QString summary = QString::fromUtf8(assessment.summary.c_str());
                    appendOutput(QStringLiteral("\nCFD Workbench checkMesh assessment: %1\n%2\n")
                                     .arg(status, summary), assessment.outcome == cfdworkbench::openfoam::CheckMeshOutcome::Failed
                                         || assessment.outcome == cfdworkbench::openfoam::CheckMeshOutcome::Inconclusive);
                    emit logMessage(QStringLiteral("checkMesh for %1: %2 — %3").arg(completedCase, status, summary));
                    m_meshCheckOutput.clear();
                } else if (m_postProcessingUtilityPending) {
                    m_postProcessingUtilityPending = false;
                    emit postProcessingUtilityFinished(exitCode, normalExit);
                } else if (m_caseUtilityPending) {
                    const QString completedCase = m_pendingCaseUtilityDirectory;
                    const QString completedProgram = m_pendingCaseUtilityProgram;
                    m_caseUtilityPending = false;
                    m_pendingCaseUtilityDirectory.clear();
                    m_pendingCaseUtilityProgram.clear();
                    emit caseUtilityFinished(completedCase, completedProgram, exitCode, normalExit);
                }
            });
    connect(m_runner, &cfdworkbench::openfoam::WslProcessRunner::solverTimeUpdated,
            this, [this](double current, double start, double end, bool bounded) {
                m_solverTimeLabel->setText(QStringLiteral("Simulation time: %1%2")
                    .arg(current, 0, 'g', 10)
                    .arg(bounded ? QStringLiteral(" / %1").arg(end, 0, 'g', 10) : QString()));
                if (bounded && end > start) {
                    const int percent = static_cast<int>(std::clamp(std::lround((current - start) / (end - start) * 100.0), 0L, 100L));
                    m_solverProgress->setRange(0, 100);
                    m_solverProgress->setValue(percent);
                    m_solverProgress->setFormat(QStringLiteral("%p% — time control estimate"));
                } else {
                    m_solverProgress->setRange(0, 0);
                    m_solverProgress->setFormat(QStringLiteral("Running — end time not known"));
                }
                emit solverTimeChanged(current, start, end, bounded);
            });
    connect(m_runner, &cfdworkbench::openfoam::WslProcessRunner::solverRunStateChanged,
            this, [this](const QString& state) {
                m_solverStateLabel->setText(state);
                emit solverStateChanged(state);
                emit backendStatusChanged(QStringLiteral("Solver: %1").arg(state));
            });
    connect(m_runner, &cfdworkbench::openfoam::WslProcessRunner::solverRunFinished,
            this, [this](int exitCode, bool normalExit, bool stoppedByUser) {
                m_solverProgress->setRange(0, 100);
                if (!stoppedByUser && normalExit && exitCode == 0) {
                    m_solverProgress->setValue(100);
                    m_solverProgress->setFormat(QStringLiteral("Completed"));
                } else {
                    m_solverProgress->setFormat(stoppedByUser ? QStringLiteral("Stopped") : QStringLiteral("Failed"));
                }
                const QString finalState = stoppedByUser
                    ? QStringLiteral("Stopped by user")
                    : ((normalExit && exitCode == 0)
                        ? QStringLiteral("Completed successfully")
                        : QStringLiteral("FAILED — exit code %1; inspect .cfdworkbench/failed-runs and solver log")
                            .arg(exitCode));
                m_solverStateLabel->setText(finalState);
                emit solverStateChanged(finalState);
                emit backendStatusChanged(QStringLiteral("Solver: %1").arg(finalState));
                emit solverExecutionFinished(exitCode, normalExit, stoppedByUser);
            });
    connect(m_runner, &cfdworkbench::openfoam::WslProcessRunner::statusMessage,
            this, [this](const QString&) {
                const bool busy = m_runner->isBusy();
                m_detectButton->setEnabled(!busy);
                m_helpButton->setEnabled(m_runner->environment().openFoamDetected && !busy);
                m_stopButton->setEnabled(m_runner->canStopCurrentCommand());
                emit solverControlAvailabilityChanged(m_runner->environment().openFoamDetected,
                                                       m_runner->solverRunActive());
            });
}

void OpenFoamPanel::detectEnvironment()
{
    const QString requested = selectedDistribution();
    appendOutput(QStringLiteral("\n--- WSL environment detection ---\n"), false);
    m_runner->detectEnvironment(requested);
}

void OpenFoamPanel::convertGmshMesh(const QString& gmshMeshFile, const QString& caseDirectory,
                                    bool useThreeDGeneratorScript)
{
    try {
        const auto distribution = m_runner->environment().distribution.toUtf8().toStdString();
        if (distribution.empty()) throw std::runtime_error("Detect WSL / OpenFOAM before converting a Gmsh mesh.");
        const auto casePath = cfdworkbench::openfoam::windowsPathToWsl(
            caseDirectory.toUtf8().toStdString(), distribution);
        appendOutput(QStringLiteral("\n--- Gmsh → OpenFOAM conversion ---\nWindows case path: %1\nWSL case path: %2\n")
                         .arg(caseDirectory, QString::fromUtf8(casePath.c_str())), false);
        if (useThreeDGeneratorScript) {
            const auto nativeCase = std::filesystem::u8path(utf8String(caseDirectory));
            cfdworkbench::openfoam::ThreeDCaseGenerator::refreshConversionScript(nativeCase);
            appendOutput(QStringLiteral("Refreshed the case-local M5 conversion helper from the current application build before execution.\n"), false);
            m_meshCheckOutput.clear();
            m_meshConversionPending = true;
            m_meshCheckPending = false;
            m_pendingMeshCheckCase.clear();
            m_pendingMeshConversionCase = caseDirectory;
            appendOutput(QStringLiteral("Converting the preserved source mesh to ASCII MSH 2.2 for Foundation 14 gmshToFoam, then applying configured wall/symmetry polyPatch types.\n"), false);
            m_runner->runOpenFoamCommand(QStringLiteral("bash"),
                {QStringLiteral("system/cfdw-convert-gmsh-to-foam.sh")},
                QString::fromUtf8(casePath.c_str()));
        } else {
            const auto meshPath = cfdworkbench::openfoam::windowsPathToWsl(
                gmshMeshFile.toUtf8().toStdString(), distribution);
            m_runner->runOpenFoamCommand(QStringLiteral("gmshToFoam"),
                                         {QString::fromUtf8(meshPath.c_str())},
                                         QString::fromUtf8(casePath.c_str()));
        }
    } catch (const std::exception& error) {
        m_meshConversionPending = false;
        m_pendingMeshConversionCase.clear();
        const QString message = QString::fromUtf8(error.what());
        appendOutput(QStringLiteral("ERROR: %1\n").arg(message), true);
        emit logMessage(QStringLiteral("Gmsh conversion failed to start: %1").arg(message));
        // A Run Calculation request may be waiting for this conversion. Report
        // synchronous launch/preflight failures through the same completion path
        // as asynchronous process failures so MainWindow can clear pending state.
        if (useThreeDGeneratorScript) {
            emit meshConversionFinished(caseDirectory, -1, false,
                                        QStringLiteral("failed"), message);
        }
    }
}

void OpenFoamPanel::checkMesh(const QString& caseDirectory)
{
    try {
        const auto distribution = m_runner->environment().distribution.toUtf8().toStdString();
        if (distribution.empty()) throw std::runtime_error("Detect WSL / OpenFOAM before running checkMesh.");
        const auto casePath = cfdworkbench::openfoam::windowsPathToWsl(
            caseDirectory.toUtf8().toStdString(), distribution);
        m_meshCheckOutput.clear();
        m_meshCheckPending = true;
        m_meshConversionPending = false;
        m_pendingMeshCheckCase = caseDirectory;
        m_pendingMeshConversionCase.clear();
        appendOutput(QStringLiteral("\n--- OpenFOAM checkMesh -allTopology -allGeometry ---\nWindows case path: %1\nWSL case path: %2\n")
                         .arg(caseDirectory, QString::fromUtf8(casePath.c_str())), false);
        const QString stagedCheckHelper = QDir(caseDirectory).filePath(
            QStringLiteral("system/cfdw-check-mesh.sh"));
        if (QFileInfo(stagedCheckHelper).isFile()) {
            appendOutput(QStringLiteral("This M5 case uses its generated /tmp staging helper so Foundation 14 does not receive a case path containing spaces.\n"), false);
            m_runner->runOpenFoamCommand(QStringLiteral("bash"),
                {QStringLiteral("system/cfdw-check-mesh.sh")},
                QString::fromUtf8(casePath.c_str()));
        } else {
            // Preserve the original behaviour for non-M5 / legacy OpenFOAM
            // cases that do not carry the dedicated M5 staging helper.
            m_runner->runOpenFoamCommand(QStringLiteral("checkMesh"),
                {QStringLiteral("-allTopology"), QStringLiteral("-allGeometry")},
                QString::fromUtf8(casePath.c_str()));
        }
    } catch (const std::exception& error) {
        m_meshCheckPending = false;
        m_pendingMeshCheckCase.clear();
        m_meshCheckOutput.clear();
        const QString message = QString::fromUtf8(error.what());
        appendOutput(QStringLiteral("ERROR: %1\n").arg(message), true);
        emit logMessage(QStringLiteral("checkMesh failed to start: %1").arg(message));
    }
}

bool OpenFoamPanel::runCase(const QString& caseDirectory,
                            cfdworkbench::openfoam::SolverStartMode mode)
{
    try {
        const std::filesystem::path nativeCase = std::filesystem::u8path(
            caseDirectory.toUtf8().constData());
        const auto info = cfdworkbench::openfoam::inspectSolverCase(nativeCase);
        const QString foamBoundary = QDir(caseDirectory).filePath(QStringLiteral("constant/polyMesh/boundary"));
        const QString requiredFiles[] = {
            QDir(caseDirectory).filePath(QStringLiteral("0/U")),
            QDir(caseDirectory).filePath(QStringLiteral("system/fvSchemes")),
            QDir(caseDirectory).filePath(QStringLiteral("system/fvSolution")),
            foamBoundary
        };
        for (const QString& path : requiredFiles) {
            if (!QFileInfo(path).isFile()) {
                throw std::runtime_error((QStringLiteral("Required case file is missing: %1").arg(path)).toUtf8().constData());
            }
        }

        // OpenFOAM single-phase cases commonly use 0/p, while VOF and
        // other pressure-based multiphase cases may use 0/p_rgh.
        // Accept either field without changing the generated case files.
        const QString pressureFile = QDir(caseDirectory).filePath(QStringLiteral("0/p"));
        const QString pressureRghFile = QDir(caseDirectory).filePath(QStringLiteral("0/p_rgh"));
        if (!QFileInfo(pressureFile).isFile() && !QFileInfo(pressureRghFile).isFile()) {
            throw std::runtime_error(
                "Required case pressure field is missing: expected 0/p or 0/p_rgh");
        }
        const QString distribution = m_runner->environment().distribution;
        if (distribution.isEmpty()) {
            throw std::runtime_error("Detect WSL / OpenFOAM before starting the solver.");
        }
        const std::string linuxPath = cfdworkbench::openfoam::windowsPathToWsl(
            caseDirectory.toUtf8().toStdString(), distribution.toUtf8().toStdString());
        const auto arguments = cfdworkbench::openfoam::buildFoamRunArguments(mode);
        QStringList qArguments;
        for (const auto& argument : arguments) qArguments.push_back(QString::fromUtf8(argument.c_str()));

        appendOutput(QStringLiteral("\n--- foamRun preflight ---\nCase: %1\nSolver module: %2\nConfigured startFrom: %3\n")
                         .arg(caseDirectory, QString::fromStdString(info.solver), QString::fromStdString(info.start_from)), false);
        if (info.workbench_3d_case) {
            appendOutput(QStringLiteral("M5 3D preflight passed: generated dictionaries and fields, converted polyMesh topology, physical patch names/types, and cell zones verified (%1 cells).\n")
                             .arg(static_cast<qulonglong>(info.mesh_cell_count)), false);
        }
        if (info.workbench_lid_driven_cavity) {
            appendOutput(QStringLiteral("CFD Workbench 2D cavity preflight passed: generated SIMPLE dictionaries, complete polyMesh, and frontAndBack empty patch verified.\n"), false);
        }
        if (mode == cfdworkbench::openfoam::SolverStartMode::LatestTime) {
            appendOutput(QStringLiteral("Start mode: latest available time (-latestTime)\n"), false);
        } else {
            appendOutput(QStringLiteral("Start mode: respect system/controlDict\n"), false);
        }
        m_solverProgress->setRange(0, 0);
        m_solverProgress->setFormat(QStringLiteral("Starting…"));
        m_solverTimeLabel->setText(QStringLiteral("Simulation time: waiting for first Time = log line"));
        const bool started = m_runner->runFoamCase(
            caseDirectory, QString::fromUtf8(linuxPath.c_str()), qArguments,
            mode == cfdworkbench::openfoam::SolverStartMode::LatestTime ? 0.0 : info.start_time.value_or(0.0),
            info.end_time.value_or(0.0),
            mode != cfdworkbench::openfoam::SolverStartMode::LatestTime
                && info.stop_at == "endTime" && info.end_time.has_value());
        if (started) {
            emit logMessage(QStringLiteral("Started foamRun for '%1' using solver module '%2'.")
                                .arg(caseDirectory, QString::fromStdString(info.solver)));
            emit solverControlAvailabilityChanged(isEnvironmentReady(), true);
        } else {
            m_solverProgress->setRange(0, 100);
            m_solverProgress->setValue(0);
            m_solverProgress->setFormat(QStringLiteral("Not running"));
            m_solverStateLabel->setText(QStringLiteral("Idle — solver was not started"));
        }
        return started;
    } catch (const std::exception& error) {
        const QString message = QString::fromUtf8(error.what());
        appendOutput(QStringLiteral("PREFLIGHT ERROR: %1\n").arg(message), true);
        emit logMessage(QStringLiteral("Solver preflight failed: %1").arg(message));
        emit backendStatusChanged(QStringLiteral("Solver not started: %1").arg(message));
        return false;
    }
}

bool OpenFoamPanel::runCaseUtility(const QString& caseDirectory, const QString& program,
                                  const QStringList& arguments)
{
    try {
        if (!isEnvironmentReady())
            throw std::runtime_error("Detect WSL2 and OpenFOAM Foundation 14 before running this utility.");
        if (m_runner->isBusy())
            throw std::runtime_error("Another OpenFOAM command or solver is already running.");
        static const QSet<QString> allowedUtilities{
            QStringLiteral("blockMesh"), QStringLiteral("surfaceFeatureExtract"),
            QStringLiteral("snappyHexMesh"), QStringLiteral("extrudeMesh"),
            QStringLiteral("topoSet"), QStringLiteral("createPatch"),
            QStringLiteral("renumberMesh"), QStringLiteral("checkMesh"),
            QStringLiteral("foamPostProcess"), QStringLiteral("foamToVTK"),
            QStringLiteral("foamToC"), QStringLiteral("transformPoints"),
            QStringLiteral("paraFoam")};
        if (!allowedUtilities.contains(program)) {
            throw std::runtime_error("The requested OpenFOAM utility is not on the Workbench allowlist.");
        }
        const QFileInfo caseInfo(caseDirectory);
        if (!caseInfo.isDir())
            throw std::runtime_error("The selected OpenFOAM case directory does not exist.");
        const QString controlDict = QDir(caseDirectory).filePath(QStringLiteral("system/controlDict"));
        if (!QFileInfo(controlDict).isFile())
            throw std::runtime_error("The selected directory is not an OpenFOAM case: system/controlDict is missing.");

        const auto distribution = m_runner->environment().distribution.toUtf8().toStdString();
        if (distribution.empty())
            throw std::runtime_error("The active WSL distribution is not available.");
        const auto casePath = cfdworkbench::openfoam::windowsPathToWsl(
            caseDirectory.toUtf8().toStdString(), distribution);
        appendOutput(QStringLiteral("\n--- OpenFOAM utility: %1 ---\nCase: %2\nWSL path: %3\n")
                         .arg(program, caseDirectory, QString::fromUtf8(casePath.c_str())), false);
        m_pendingCaseUtilityDirectory = QFileInfo(caseDirectory).absoluteFilePath();
        m_pendingCaseUtilityProgram = program;
        m_caseUtilityPending = true;
        m_runner->runOpenFoamCaseUtility(program, arguments, QString::fromUtf8(casePath.c_str()));
        // The runner reports pre-launch failures synchronously through
        // operationFailed; the panel clears the pending marker in that path.
        return m_caseUtilityPending;
    } catch (const std::exception& error) {
        const QString message = QString::fromUtf8(error.what());
        appendOutput(QStringLiteral("OpenFOAM utility not started: %1\n").arg(message), true);
        emit backendStatusChanged(QStringLiteral("Utility not started: %1").arg(message));
        return false;
    }
}

bool OpenFoamPanel::runPostProcessingUtility(const QString& caseDirectory, const QStringList& arguments)
{
    try {
        if (!isEnvironmentReady())
            throw std::runtime_error("Detect WSL2 and OpenFOAM Foundation 14 before running post-processing.");
        if (m_runner->isBusy())
            throw std::runtime_error("Another OpenFOAM command or solver is already running.");
        const QString helper = QDir(caseDirectory).filePath(QStringLiteral("system/cfdw-postprocess.sh"));
        if (!QFileInfo(helper).isFile())
            throw std::runtime_error("The M9 helper system/cfdw-postprocess.sh is missing. Generate the M9 setup first.");
        const auto distribution = m_runner->environment().distribution.toUtf8().toStdString();
        if (distribution.empty())
            throw std::runtime_error("The active WSL distribution is not available.");
        const auto casePath = cfdworkbench::openfoam::windowsPathToWsl(
            caseDirectory.toUtf8().toStdString(), distribution);
        QStringList commandArguments{QStringLiteral("system/cfdw-postprocess.sh")};
        commandArguments.append(arguments);
        appendOutput(QStringLiteral("\n--- M9 OpenFOAM post-processing ---\nCase: %1\nUsing Linux-native /tmp staging helper.\n")
                         .arg(caseDirectory), false);
        m_postProcessingUtilityPending = true;
        m_runner->runOpenFoamCommand(QStringLiteral("bash"), commandArguments,
                                     QString::fromUtf8(casePath.c_str()));
        return true;
    } catch (const std::exception& error) {
        const QString message = QString::fromUtf8(error.what());
        appendOutput(QStringLiteral("M9 post-processing not started: %1\n").arg(message), true);
        emit backendStatusChanged(QStringLiteral("Post-processing not started: %1").arg(message));
        return false;
    }
}

void OpenFoamPanel::stopSolver()
{
    m_runner->stopCurrentCommand();
}

bool OpenFoamPanel::solverRunning() const noexcept
{
    return m_runner->solverRunActive();
}

QString OpenFoamPanel::solverStateText() const
{
    return m_solverStateLabel != nullptr ? m_solverStateLabel->text() : QStringLiteral("Unknown");
}

bool OpenFoamPanel::isEnvironmentReady() const noexcept
{
    return m_runner->environment().openFoamDetected;
}

QString OpenFoamPanel::selectedDistribution() const
{
    return m_distributionCombo->currentData().toString().isEmpty()
        ? m_distributionCombo->currentText() : m_distributionCombo->currentData().toString();
}

void OpenFoamPanel::appendOutput(const QString& text, bool standardError)
{
    if (standardError) {
        m_output->setTextColor(QColor(220, 100, 100));
    } else {
        m_output->setTextColor(palette().color(QPalette::Text));
    }
    m_output->moveCursor(QTextCursor::End);
    m_output->insertPlainText(text);
    m_output->moveCursor(QTextCursor::End);
    emit solverOutputReceived(text, standardError);
}

void OpenFoamPanel::updateEnvironmentPresentation()
{
    const auto info = m_runner->environment();
    QStringList lines;
    lines << QStringLiteral("WSL executable: %1").arg(info.wslAvailable ? info.wslExecutable : QStringLiteral("not found"));
    lines << QStringLiteral("Distribution: %1").arg(info.distribution.isEmpty() ? QStringLiteral("not selected") : info.distribution);
    lines << QStringLiteral("Ubuntu: %1").arg(info.ubuntuDetected
        ? info.ubuntuVersion : QStringLiteral("not verified"));
    lines << QStringLiteral("OpenFOAM Foundation: %1").arg(info.openFoamDetected
        ? info.openFoamVersion : QStringLiteral("not detected (expected version 14)"));
    if (!info.foamRunPath.isEmpty()) {
        lines << QStringLiteral("foamRun: %1").arg(info.foamRunPath);
    }
    if (!info.diagnostic.isEmpty()) {
        lines << info.diagnostic;
    }
    m_environmentSummary->setText(lines.join(QLatin1Char('\n')));
    m_helpButton->setEnabled(info.openFoamDetected && !m_runner->isBusy());
    emit solverControlAvailabilityChanged(info.openFoamDetected, m_runner->solverRunActive());
    if (info.openFoamDetected) {
        emit backendStatusChanged(QStringLiteral("Backend: OpenFOAM %1 detected (%2)")
                                      .arg(info.openFoamVersion, info.distribution));
    } else {
        emit backendStatusChanged(QStringLiteral("Backend: Not ready"));
    }
}
