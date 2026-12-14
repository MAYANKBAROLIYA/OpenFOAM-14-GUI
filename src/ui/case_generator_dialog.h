#pragma once

#include "backends/openfoam/case_generator.h"

#include <QDialog>
#include <QString>

#include <filesystem>

class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QSpinBox;

class CaseGeneratorDialog final : public QDialog {
    Q_OBJECT
public:
    explicit CaseGeneratorDialog(const std::filesystem::path& defaultCaseDirectory,
                                 const QString& defaultCaseName,
                                 QWidget* parent = nullptr);

    [[nodiscard]] cfdworkbench::openfoam::OpenFoamCaseConfiguration configuration() const;

private:
    void browseDirectory();
    void updateTimeModePresentation();

    QLineEdit* m_caseName = nullptr;
    QLineEdit* m_caseDirectory = nullptr;
    QComboBox* m_boundaryMode = nullptr;
    QComboBox* m_timeMode = nullptr;
    QDoubleSpinBox* m_length = nullptr;
    QDoubleSpinBox* m_height = nullptr;
    QDoubleSpinBox* m_thickness = nullptr;
    QSpinBox* m_cellsX = nullptr;
    QSpinBox* m_cellsY = nullptr;
    QDoubleSpinBox* m_nu = nullptr;
    QDoubleSpinBox* m_inletVelocity = nullptr;
    QDoubleSpinBox* m_inletPressure = nullptr;
    QDoubleSpinBox* m_endTime = nullptr;
    QDoubleSpinBox* m_deltaT = nullptr;
    QSpinBox* m_writeInterval = nullptr;
};
