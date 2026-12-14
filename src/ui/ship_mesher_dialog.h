#pragma once

#include <QDialog>
#include <QString>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QSpinBox;

struct ShipMesherSettings {
    QString stepFile;
    QString outputDirectory;
    QString pythonExecutable;
    double stepScaleToMetres = 0.001;
    double xMin = -80.0;
    double xMax = 75.0;
    double yMin = 0.0;
    double yMax = 35.0;
    double zMin = -35.0;
    double zMax = 25.0;
    double waterline = 4.0;
    QString preset = QStringLiteral("medium");
    bool layersEnabled = false;
    int layerCount = 5;
    double firstLayerThickness = 0.0005;
    double expansionRatio = 1.2;
    double minimumLayerThickness = 0.0001;
};

class ShipMesherDialog final : public QDialog {
public:
    explicit ShipMesherDialog(const ShipMesherSettings& initial, QWidget* parent = nullptr);

    [[nodiscard]] ShipMesherSettings settings() const;

private:
    QLineEdit* m_stepFile = nullptr;
    QLineEdit* m_outputDirectory = nullptr;
    QLineEdit* m_pythonExecutable = nullptr;
    QDoubleSpinBox* m_scale = nullptr;
    QDoubleSpinBox* m_xMin = nullptr;
    QDoubleSpinBox* m_xMax = nullptr;
    QDoubleSpinBox* m_yMin = nullptr;
    QDoubleSpinBox* m_yMax = nullptr;
    QDoubleSpinBox* m_zMin = nullptr;
    QDoubleSpinBox* m_zMax = nullptr;
    QDoubleSpinBox* m_waterline = nullptr;
    QComboBox* m_preset = nullptr;
    QCheckBox* m_layersEnabled = nullptr;
    QSpinBox* m_layerCount = nullptr;
    QDoubleSpinBox* m_firstLayer = nullptr;
    QDoubleSpinBox* m_expansion = nullptr;
    QDoubleSpinBox* m_minLayer = nullptr;
};
