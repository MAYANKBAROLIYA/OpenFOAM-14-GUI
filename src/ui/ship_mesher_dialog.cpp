#include "ui/ship_mesher_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {
QDoubleSpinBox* makeDouble(QWidget* parent, double value, int decimals = 6,
                           double minimum = -1.0e9, double maximum = 1.0e9)
{
    auto* spin = new QDoubleSpinBox(parent);
    spin->setRange(minimum, maximum);
    spin->setDecimals(decimals);
    spin->setValue(value);
    spin->setKeyboardTracking(false);
    spin->setAccelerated(true);
    return spin;
}

QWidget* browseField(QWidget* parent, QLineEdit*& edit, const QString& caption,
                     const QString& filter, bool directory)
{
    auto* row = new QWidget(parent);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    edit = new QLineEdit(row);
    auto* browse = new QPushButton(QStringLiteral("Browse…"), row);
    layout->addWidget(edit, 1);
    layout->addWidget(browse);
    QObject::connect(browse, &QPushButton::clicked, row, [row, edit, caption, filter, directory]() {
        const QString selected = directory
            ? QFileDialog::getExistingDirectory(row, caption, edit->text())
            : QFileDialog::getOpenFileName(row, caption, edit->text(), filter);
        if (!selected.isEmpty()) edit->setText(selected);
    });
    return row;
}
} // namespace

ShipMesherDialog::ShipMesherDialog(const ShipMesherSettings& initial, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("ShipMesher (Beta) — Direct snappyHexMesh Case"));
    setModal(true);
    setMinimumSize(720, 680);
    resize(820, 760);

    auto* root = new QVBoxLayout(this);
    auto* intro = new QLabel(QStringLiteral(
        "BETA FEATURE — Generate a preliminary ship-specific OpenFOAM Foundation 14 mesh workspace from a fluid-domain STEP solid. "
        "The generator creates blockMeshDict, the hull STL and snappyHexMeshDict; it does not run OpenFOAM or validate the final mesh. "
        "Review the generated dictionaries and run the OpenFOAM mesh utilities and checkMesh before using this mesh for CFD."), this);
    intro->setWordWrap(true);
    root->addWidget(intro);

    auto* geometryBox = new QGroupBox(QStringLiteral("Geometry and output"), this);
    auto* geometryForm = new QFormLayout(geometryBox);
    m_stepFile = nullptr;
    geometryForm->addRow(QStringLiteral("STEP file"), browseField(geometryBox, m_stepFile,
        QStringLiteral("Select ship fluid-domain STEP file"), QStringLiteral("STEP files (*.step *.stp);;All files (*.*)"), false));
    m_outputDirectory = nullptr;
    geometryForm->addRow(QStringLiteral("New case directory"), browseField(geometryBox, m_outputDirectory,
        QStringLiteral("Choose new OpenFOAM case directory"), {}, true));
    m_pythonExecutable = nullptr;
    geometryForm->addRow(QStringLiteral("Python executable"), browseField(geometryBox, m_pythonExecutable,
        QStringLiteral("Select compatible CPython 3.10-3.13 x64 executable"), QStringLiteral("Python executable (python.exe);;All files (*.*)"), false));
    m_scale = makeDouble(geometryBox, initial.stepScaleToMetres, 9, 1.0e-9, 1.0e6);
    geometryForm->addRow(QStringLiteral("STEP scale to metres"), m_scale);
    root->addWidget(geometryBox);

    auto* domainBox = new QGroupBox(QStringLiteral("Computational domain [m]"), this);
    auto* domainForm = new QFormLayout(domainBox);
    auto* xRow = new QWidget(domainBox);
    auto* xLayout = new QHBoxLayout(xRow);
    xLayout->setContentsMargins(0, 0, 0, 0);
    m_xMin = makeDouble(xRow, initial.xMin, 6);
    m_xMax = makeDouble(xRow, initial.xMax, 6);
    xLayout->addWidget(new QLabel(QStringLiteral("Min"), xRow)); xLayout->addWidget(m_xMin);
    xLayout->addSpacing(12);
    xLayout->addWidget(new QLabel(QStringLiteral("Max"), xRow)); xLayout->addWidget(m_xMax);
    domainForm->addRow(QStringLiteral("X bounds"), xRow);

    auto* yRow = new QWidget(domainBox);
    auto* yLayout = new QHBoxLayout(yRow);
    yLayout->setContentsMargins(0, 0, 0, 0);
    m_yMin = makeDouble(yRow, initial.yMin, 6);
    m_yMax = makeDouble(yRow, initial.yMax, 6);
    yLayout->addWidget(new QLabel(QStringLiteral("Min"), yRow)); yLayout->addWidget(m_yMin);
    yLayout->addSpacing(12);
    yLayout->addWidget(new QLabel(QStringLiteral("Max"), yRow)); yLayout->addWidget(m_yMax);
    domainForm->addRow(QStringLiteral("Y bounds"), yRow);

    auto* zRow = new QWidget(domainBox);
    auto* zLayout = new QHBoxLayout(zRow);
    zLayout->setContentsMargins(0, 0, 0, 0);
    m_zMin = makeDouble(zRow, initial.zMin, 6);
    m_zMax = makeDouble(zRow, initial.zMax, 6);
    zLayout->addWidget(new QLabel(QStringLiteral("Min"), zRow)); zLayout->addWidget(m_zMin);
    zLayout->addSpacing(12);
    zLayout->addWidget(new QLabel(QStringLiteral("Max"), zRow)); zLayout->addWidget(m_zMax);
    domainForm->addRow(QStringLiteral("Z bounds"), zRow);
    m_waterline = makeDouble(domainBox, initial.waterline, 6);
    domainForm->addRow(QStringLiteral("Waterline Z"), m_waterline);
    root->addWidget(domainBox);

    auto* meshBox = new QGroupBox(QStringLiteral("Mesh refinement and prism layers"), this);
    auto* meshForm = new QFormLayout(meshBox);
    m_preset = new QComboBox(meshBox);
    m_preset->addItems({QStringLiteral("coarse"), QStringLiteral("medium"), QStringLiteral("fine")});
    m_preset->setCurrentText(initial.preset);
    meshForm->addRow(QStringLiteral("Mesh preset"), m_preset);
    m_layersEnabled = new QCheckBox(QStringLiteral("Enable hull prism layers"), meshBox);
    m_layersEnabled->setChecked(initial.layersEnabled);
    meshForm->addRow(m_layersEnabled);
    m_layerCount = new QSpinBox(meshBox);
    m_layerCount->setRange(1, 20);
    m_layerCount->setValue(initial.layerCount);
    meshForm->addRow(QStringLiteral("Number of surface layers"), m_layerCount);
    m_firstLayer = makeDouble(meshBox, initial.firstLayerThickness, 9, 1.0e-7, 1.0);
    meshForm->addRow(QStringLiteral("First layer thickness [m]"), m_firstLayer);
    m_expansion = makeDouble(meshBox, initial.expansionRatio, 4, 1.0, 5.0);
    meshForm->addRow(QStringLiteral("Layer expansion ratio"), m_expansion);
    m_minLayer = makeDouble(meshBox, initial.minimumLayerThickness, 9, 1.0e-7, 1.0);
    meshForm->addRow(QStringLiteral("Minimum layer thickness [m]"), m_minLayer);
    root->addWidget(meshBox);

    auto* note = new QLabel(QStringLiteral(
        "BETA LIMITATION: the ShipMesher inputs are not a live editor for an existing case. After generation, change mesh settings by editing the generated files in the case directory (especially system/blockMeshDict and system/snappyHexMeshDict), then rerun the required mesh utilities. "
        "The generated workspace is not a validated, solver-ready CFD case."), this);
    note->setWordWrap(true);
    root->addWidget(note);

    m_stepFile->setText(initial.stepFile);
    m_outputDirectory->setText(initial.outputDirectory);
    m_pythonExecutable->setText(initial.pythonExecutable);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Generate Case"));
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto updateLayerState = [this]() {
        const bool enabled = m_layersEnabled->isChecked();
        m_layerCount->setEnabled(enabled);
        m_firstLayer->setEnabled(enabled);
        m_expansion->setEnabled(enabled);
        m_minLayer->setEnabled(enabled);
    };
    connect(m_layersEnabled, &QCheckBox::toggled, this, updateLayerState);
    updateLayerState();
}

ShipMesherSettings ShipMesherDialog::settings() const
{
    ShipMesherSettings result;
    result.stepFile = m_stepFile->text().trimmed();
    result.outputDirectory = m_outputDirectory->text().trimmed();
    result.pythonExecutable = m_pythonExecutable->text().trimmed();
    result.stepScaleToMetres = m_scale->value();
    result.xMin = m_xMin->value();
    result.xMax = m_xMax->value();
    result.yMin = m_yMin->value();
    result.yMax = m_yMax->value();
    result.zMin = m_zMin->value();
    result.zMax = m_zMax->value();
    result.waterline = m_waterline->value();
    result.preset = m_preset->currentText();
    result.layersEnabled = m_layersEnabled->isChecked();
    result.layerCount = m_layerCount->value();
    result.firstLayerThickness = m_firstLayer->value();
    result.expansionRatio = m_expansion->value();
    result.minimumLayerThickness = m_minLayer->value();
    return result;
}
