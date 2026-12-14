#pragma once

#include "backends/openfoam/lid_driven_cavity_case_generator.h"

#include <QDialog>
#include <QString>

#include <filesystem>

class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QSpinBox;
class QLabel;

class LidDrivenCavityDialog final : public QDialog {
    Q_OBJECT
public:
    explicit LidDrivenCavityDialog(const std::filesystem::path& defaultCaseDirectory,
                                   const QString& defaultCaseName,
                                   QWidget* parent = nullptr);

    [[nodiscard]] cfdworkbench::openfoam::LidDrivenCavityConfiguration configuration() const;

private:
    void browseDirectory();
    void updateReynoldsNumber();
    void updateTimeModePresentation();

    QLineEdit* m_caseName = nullptr;
    QLineEdit* m_caseDirectory = nullptr;
    QDoubleSpinBox* m_length = nullptr;
    QDoubleSpinBox* m_height = nullptr;
    QDoubleSpinBox* m_thickness = nullptr;
    QSpinBox* m_cellsX = nullptr;
    QSpinBox* m_cellsY = nullptr;
    QDoubleSpinBox* m_kinematicViscosity = nullptr;
    QDoubleSpinBox* m_lidVelocity = nullptr;
    QSpinBox* m_maximumIterations = nullptr;
    QSpinBox* m_writeInterval = nullptr;
    QComboBox* m_timeMode = nullptr;
    QComboBox* m_ddtScheme = nullptr;
    QDoubleSpinBox* m_endTime = nullptr;
    QDoubleSpinBox* m_deltaT = nullptr;
    QSpinBox* m_nCorrectors = nullptr;
    QLabel* m_reynoldsLabel = nullptr;
};
