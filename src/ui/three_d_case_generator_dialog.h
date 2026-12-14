#pragma once

#include "backends/openfoam/three_d_case_generator.h"
#include "core/project_simulation_setup.h"

#include <QDialog>
#include <QString>

#include <filesystem>

class QLineEdit;

// Case generation is deliberately limited to case identity/output. Mesh
// conversion and all Solution settings are configured and saved elsewhere.
class ThreeDCaseGeneratorDialog final : public QDialog {
    Q_OBJECT
public:
    ThreeDCaseGeneratorDialog(
        const std::filesystem::path& defaultCaseDirectory,
        const QString& defaultCaseName,
        const cfdworkbench::physics::EngineeringModelConfiguration& engineeringModel,
        const cfdworkbench::core::ProjectSimulationSetup& projectSetup,
        QWidget* parent = nullptr,
        bool extrudedTwoDimensional = false);

    [[nodiscard]] cfdworkbench::openfoam::ThreeDCaseConfiguration configuration() const;

private:
    void browseDirectory();

    QLineEdit* m_caseName = nullptr;
    QLineEdit* m_caseDirectory = nullptr;
    cfdworkbench::physics::EngineeringModelConfiguration m_engineeringModel;
    cfdworkbench::core::ProjectSimulationSetup m_projectSetup;
    bool m_extrudedTwoDimensional = false;
};
