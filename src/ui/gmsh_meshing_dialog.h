#pragma once

#include "mesh/gmsh_meshing.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;

class GmshMeshingDialog final : public QDialog {
    Q_OBJECT
public:
    explicit GmshMeshingDialog(const cfdworkbench::mesh::GmshMeshingOptions& initial,
                               QWidget* parent = nullptr);

    [[nodiscard]] cfdworkbench::mesh::GmshMeshingOptions options() const;

private:
    QDoubleSpinBox* m_minimumSize = nullptr;
    QDoubleSpinBox* m_maximumSize = nullptr;
    QDoubleSpinBox* m_sizeFactor = nullptr;
    QDoubleSpinBox* m_curvature = nullptr;
    QComboBox* m_algorithm = nullptr;
    QComboBox* m_order = nullptr;
    QComboBox* m_endAxis = nullptr;
    QCheckBox* m_optimize = nullptr;
};
