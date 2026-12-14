#pragma once

#include <QWidget>
#include <QStringList>
#include "backends/openfoam/solver_execution.h"

class QLabel;
class QComboBox;
class QLineEdit;
class QPushButton;
class QProgressBar;
class QTextEdit;

namespace cfdworkbench::openfoam {
class WslProcessRunner;
}

class OpenFoamPanel final : public QWidget {
    Q_OBJECT

public:
    explicit OpenFoamPanel(QWidget* parent = nullptr);

    void detectEnvironment();
    void convertGmshMesh(const QString& gmshMeshFile, const QString& caseDirectory,
                         bool useThreeDGeneratorScript = false);
    void checkMesh(const QString& caseDirectory);
    bool runCase(const QString& caseDirectory, cfdworkbench::openfoam::SolverStartMode mode);
    bool runPostProcessingUtility(const QString& caseDirectory, const QStringList& arguments);
    bool runCaseUtility(const QString& caseDirectory, const QString& program,
                        const QStringList& arguments = {});
    void stopSolver();
    [[nodiscard]] bool solverRunning() const noexcept;
    [[nodiscard]] QString solverStateText() const;
    [[nodiscard]] bool isEnvironmentReady() const noexcept;
    [[nodiscard]] QString selectedDistribution() const;

signals:
    void logMessage(const QString& message);
    void backendStatusChanged(const QString& message);
    void solverControlAvailabilityChanged(bool environmentReady, bool solverRunning);
    void solverOutputReceived(const QString& text, bool standardError);
    void solverTimeChanged(double currentTime, double startTime, double endTime, bool hasEndTime);
    void solverStateChanged(const QString& state);
    void solverExecutionFinished(int exitCode, bool normalExit, bool stoppedByUser);
    void postProcessingUtilityFinished(int exitCode, bool normalExit);
    void meshConversionFinished(const QString& caseDirectory, int exitCode, bool normalExit,
                                const QString& checkMeshStatus, const QString& checkMeshSummary);
    void caseUtilityFinished(const QString& caseDirectory, const QString& program,
                             int exitCode, bool normalExit);

private:
    void appendOutput(const QString& text, bool standardError);
    void updateEnvironmentPresentation();

    cfdworkbench::openfoam::WslProcessRunner* m_runner = nullptr;
    QComboBox* m_distributionCombo = nullptr;
    QLabel* m_environmentSummary = nullptr;
    QLineEdit* m_windowsPathEdit = nullptr;
    QLineEdit* m_wslPathEdit = nullptr;
    QLabel* m_pathResult = nullptr;
    QLabel* m_windowsPathResult = nullptr;
    QTextEdit* m_output = nullptr;
    QPushButton* m_detectButton = nullptr;
    QPushButton* m_helpButton = nullptr;
    QPushButton* m_stopButton = nullptr;
    QLabel* m_solverStateLabel = nullptr;
    QLabel* m_solverTimeLabel = nullptr;
    QProgressBar* m_solverProgress = nullptr;
    QString m_pendingMeshConversionCase;
    QString m_pendingMeshCheckCase;
    QString m_meshCheckOutput;
    QString m_pendingCaseUtilityDirectory;
    QString m_pendingCaseUtilityProgram;
    bool m_caseUtilityPending = false;
    bool m_meshConversionPending = false;
    bool m_meshCheckPending = false;
    bool m_postProcessingUtilityPending = false;
};
