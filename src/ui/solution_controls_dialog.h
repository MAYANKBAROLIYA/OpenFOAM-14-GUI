#pragma once

#include <QDialog>
#include <QString>

#include <filesystem>

class QSpinBox;
class QDoubleSpinBox;
class QCheckBox;
class QPlainTextEdit;
class QLineEdit;
class QTableWidget;
class QPlainTextEdit;

// Dedicated editor for the SIMPLE/PIMPLE controls in an existing OpenFOAM case.
// It changes only the active algorithm dictionary in system/fvSolution.
class SolutionControlsDialog final : public QDialog {
public:
    explicit SolutionControlsDialog(const std::filesystem::path& caseDirectory,
                                    QWidget* parent = nullptr);

private:
    bool saveChanges();

    std::filesystem::path m_caseDirectory;
    std::filesystem::path m_fvSolutionPath;
    bool m_transient = false;
    bool m_hasPressureReference = false;
    QString m_algorithmName;
    QString m_originalContents;
    QPlainTextEdit* m_nativeEditor = nullptr;
    QSpinBox* m_outerCorrectors = nullptr;
    QSpinBox* m_correctors = nullptr;
    QSpinBox* m_nonOrthogonalCorrectors = nullptr;
    QSpinBox* m_pressureReferenceCell = nullptr;
    QDoubleSpinBox* m_pressureReferenceValue = nullptr;
    QCheckBox* m_momentumPredictor = nullptr;
    QTableWidget* m_fieldSolverTable = nullptr;
    QTableWidget* m_relaxationTable = nullptr;
    QPlainTextEdit* m_residualControlEditor = nullptr;
};
