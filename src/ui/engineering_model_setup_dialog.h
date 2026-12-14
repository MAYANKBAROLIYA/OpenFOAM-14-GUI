#pragma once

#include "physics/engineering_model_setup.h"

#include <QDialog>
#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QSpinBox;
class QTableWidget;

class EngineeringModelSetupDialog final : public QDialog {
public:
    EngineeringModelSetupDialog(
        const cfdworkbench::mesh::MeshData& mesh,
        const cfdworkbench::physics::EngineeringModelConfiguration* initialConfiguration = nullptr,
        QWidget* parent = nullptr,
        const QString& initialPage = QStringLiteral("models"),
        bool eulerianModel = false);

    [[nodiscard]] cfdworkbench::physics::EngineeringModelConfiguration configuration() const;

private:
    struct BoundaryValueControls {
        QComboBox* meshType = nullptr;
        QComboBox* velocityCondition = nullptr;
        QComboBox* pressureCondition = nullptr;
        QDoubleSpinBox* velocity[3]{};
        QDoubleSpinBox* pressure = nullptr;
    };

    void updateTurbulenceControls();
    void updateBoundaryRowControls(int row);

    const cfdworkbench::mesh::MeshData* m_mesh = nullptr;
    cfdworkbench::physics::EngineeringModelConfiguration m_seed;
    bool m_eulerianModel = false;
    QLineEdit* m_materialName = nullptr;
    QDoubleSpinBox* m_density = nullptr;
    QDoubleSpinBox* m_dynamicViscosity = nullptr;
    QComboBox* m_turbulenceModel = nullptr;
    QComboBox* m_shipCfdProfile = nullptr;
    QComboBox* m_turbulenceWallTreatment = nullptr;
    QDoubleSpinBox* m_initialVelocity[3]{};
    QDoubleSpinBox* m_initialPressure = nullptr;
    QSpinBox* m_referenceCell = nullptr;
    QDoubleSpinBox* m_referencePressure = nullptr;
    QDoubleSpinBox* m_turbulenceIntensity = nullptr;
    QDoubleSpinBox* m_turbulenceLengthScale = nullptr;
    QTableWidget* m_cellZoneTable = nullptr;
    QTableWidget* m_boundaryTable = nullptr;
    std::vector<BoundaryValueControls> m_boundaryControls;
};
