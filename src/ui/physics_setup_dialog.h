#pragma once

#include "backends/openfoam/physics_configuration.h"

#include <QDialog>
#include <filesystem>
#include <functional>
#include <utility>
#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QTableWidget;

class PhysicsSetupDialog final : public QDialog {
public:
    using ApplyHandler = std::function<bool(const cfdworkbench::openfoam::PhysicsConfiguration&)>;

    PhysicsSetupDialog(const std::filesystem::path& caseDirectory,
                       std::vector<cfdworkbench::openfoam::CasePatchDefinition> patches,
                       QWidget* parent = nullptr,
                       const QString& initialPage = QStringLiteral("models"));

    [[nodiscard]] cfdworkbench::openfoam::PhysicsConfiguration configuration() const;
    void setApplyHandler(ApplyHandler handler) { m_applyHandler = std::move(handler); }
    [[nodiscard]] bool hasUnsupportedTransportModel() const noexcept { return !m_unsupportedTransportModel.isEmpty(); }
    [[nodiscard]] QString unsupportedTransportModel() const { return m_unsupportedTransportModel; }

private:
    void updateTurbulenceControls();

    std::filesystem::path m_caseDirectory;
    ApplyHandler m_applyHandler;
    QString m_unsupportedTransportModel;
    QDoubleSpinBox* m_density = nullptr;
    QDoubleSpinBox* m_dynamicViscosity = nullptr;
    QComboBox* m_turbulenceModel = nullptr;
    QComboBox* m_turbulenceWallTreatment = nullptr;
    QComboBox* m_shipCfdProfile = nullptr;
    QComboBox* m_d2dt2Scheme = nullptr;
    QComboBox* m_schemeProfile = nullptr;
    QComboBox* m_ddtScheme = nullptr;
    QComboBox* m_gradientScheme = nullptr;
    QComboBox* m_convectionScheme = nullptr;
    QComboBox* m_turbulenceConvectionScheme = nullptr;
    QComboBox* m_laplacianScheme = nullptr;
    QComboBox* m_interpolationScheme = nullptr;
    QComboBox* m_surfaceNormalGradientScheme = nullptr;
    QComboBox* m_wallDistanceMethod = nullptr;
    QDoubleSpinBox* m_inletVelocity[3]{};
    QDoubleSpinBox* m_movingWallVelocity[3]{};
    QDoubleSpinBox* m_initialVelocity[3]{};
    QDoubleSpinBox* m_outletPressure = nullptr;
    QDoubleSpinBox* m_initialPressure = nullptr;
    QSpinBox* m_referenceCell = nullptr;
    QDoubleSpinBox* m_referencePressure = nullptr;
    QDoubleSpinBox* m_turbulenceIntensity = nullptr;
    QDoubleSpinBox* m_turbulenceLengthScale = nullptr;
    QTableWidget* m_patchTable = nullptr;
};
