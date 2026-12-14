#include "ui/lid_driven_cavity_dialog.h"

#include <QDialogButtonBox>
#include <QComboBox>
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

QDoubleSpinBox* makeDouble(QWidget* parent, double value, double minimum,
                           double maximum, int decimals, double step)
{
    auto* spin = new QDoubleSpinBox(parent);
    spin->setRange(minimum, maximum);
    spin->setDecimals(decimals);
    spin->setSingleStep(step);
    spin->setValue(value);
    spin->setKeyboardTracking(false);
    return spin;
}

QSpinBox* makeInteger(QWidget* parent, int value, int minimum, int maximum)
{
    auto* spin = new QSpinBox(parent);
    spin->setRange(minimum, maximum);
    spin->setValue(value);
    spin->setKeyboardTracking(false);
    return spin;
}

std::filesystem::path toPath(const QString& value)
{
    const QByteArray utf8 = value.toUtf8();
    return std::filesystem::u8path(utf8.constData(), utf8.constData() + utf8.size());
}

} // namespace

LidDrivenCavityDialog::LidDrivenCavityDialog(
    const std::filesystem::path& defaultCaseDirectory,
    const QString& defaultCaseName,
    QWidget* parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("lidDrivenCavityDialog"));
    setWindowTitle(QStringLiteral("Generate 2D Lid-Driven Cavity — OpenFOAM Foundation 14"));
    setMinimumWidth(620);

    auto* root = new QVBoxLayout(this);
    auto* introduction = new QLabel(
        QStringLiteral("Create a closed, 2D square/rectangular cavity using a one-cell extrusion and front/back empty patches. "
                       "The top wall receives a prescribed horizontal velocity; the remaining three walls are no-slip. "
                       "The generated case uses steady SIMPLE and is ready for blockMesh → checkMesh → foamRun."), this);
    introduction->setWordWrap(true);
    root->addWidget(introduction);

    auto* outputGroup = new QGroupBox(QStringLiteral("Case output"), this);
    auto* outputForm = new QFormLayout(outputGroup);
    m_caseName = new QLineEdit(defaultCaseName, outputGroup);
    m_caseName->setObjectName(QStringLiteral("cavityCaseNameEdit"));
    m_caseDirectory = new QLineEdit(QString::fromStdString(defaultCaseDirectory.u8string()), outputGroup);
    m_caseDirectory->setObjectName(QStringLiteral("cavityCaseDirectoryEdit"));
    auto* browse = new QPushButton(QStringLiteral("Browse…"), outputGroup);
    auto* pathRow = new QWidget(outputGroup);
    auto* pathLayout = new QHBoxLayout(pathRow);
    pathLayout->setContentsMargins(0, 0, 0, 0);
    pathLayout->addWidget(m_caseDirectory, 1);
    pathLayout->addWidget(browse);
    outputForm->addRow(QStringLiteral("Case name:"), m_caseName);
    outputForm->addRow(QStringLiteral("Directory:"), pathRow);
    root->addWidget(outputGroup);
    connect(browse, &QPushButton::clicked, this, &LidDrivenCavityDialog::browseDirectory);

    auto* geometryGroup = new QGroupBox(QStringLiteral("Cavity geometry and mesh"), this);
    auto* geometryForm = new QFormLayout(geometryGroup);
    m_length = makeDouble(geometryGroup, 1.0, 1.0e-6, 1.0e6, 6, 0.1);
    m_height = makeDouble(geometryGroup, 1.0, 1.0e-6, 1.0e6, 6, 0.1);
    m_thickness = makeDouble(geometryGroup, 0.001, 1.0e-9, 1.0e3, 8, 0.001);
    m_cellsX = makeInteger(geometryGroup, 128, 4, 10000);
    m_cellsY = makeInteger(geometryGroup, 128, 4, 10000);
    geometryForm->addRow(QStringLiteral("Cavity width L [m]"), m_length);
    geometryForm->addRow(QStringLiteral("Cavity height H [m]"), m_height);
    geometryForm->addRow(QStringLiteral("2D extrusion thickness [m]"), m_thickness);
    geometryForm->addRow(QStringLiteral("Cells along X"), m_cellsX);
    geometryForm->addRow(QStringLiteral("Cells along Y"), m_cellsY);
    root->addWidget(geometryGroup);

    auto* physicsGroup = new QGroupBox(QStringLiteral("Fluid and moving lid"), this);
    auto* physicsForm = new QFormLayout(physicsGroup);
    m_lidVelocity = makeDouble(physicsGroup, 1.0, 1.0e-9, 1.0e6, 8, 0.1);
    m_lidVelocity->setObjectName(QStringLiteral("cavityLidVelocitySpin"));
    m_kinematicViscosity = makeDouble(physicsGroup, 0.01, 1.0e-12, 1.0e6, 10, 0.001);
    m_kinematicViscosity->setObjectName(QStringLiteral("cavityKinematicViscositySpin"));
    m_reynoldsLabel = new QLabel(physicsGroup);
    m_reynoldsLabel->setObjectName(QStringLiteral("cavityReynoldsNumberLabel"));
    physicsForm->addRow(QStringLiteral("Top-wall velocity Uₗᵢd [m/s]"), m_lidVelocity);
    physicsForm->addRow(QStringLiteral("Kinematic viscosity ν [m²/s]"), m_kinematicViscosity);
    physicsForm->addRow(QStringLiteral("Calculated Reynolds number"), m_reynoldsLabel);
    root->addWidget(physicsGroup);
    connect(m_lidVelocity, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, [this](double) { updateReynoldsNumber(); });
    connect(m_kinematicViscosity, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, [this](double) { updateReynoldsNumber(); });
    connect(m_length, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, [this](double) { updateReynoldsNumber(); });

    auto* solverGroup = new QGroupBox(QStringLiteral("Solver time controls"), this);
    auto* solverForm = new QFormLayout(solverGroup);
    m_timeMode = new QComboBox(solverGroup);
    m_timeMode->setObjectName(QStringLiteral("cavityTimeModeCombo"));
    m_timeMode->addItem(QStringLiteral("Steady SIMPLE (steadyState)"), false);
    m_timeMode->addItem(QStringLiteral("Transient PIMPLE"), true);
    m_maximumIterations = makeInteger(solverGroup, 8000, 1, 100000000);
    m_writeInterval = makeInteger(solverGroup, 500, 1, 100000000);
    m_endTime = makeDouble(solverGroup, 10.0, 1.0e-9, 1.0e12, 8, 1.0);
    m_deltaT = makeDouble(solverGroup, 0.001, 1.0e-12, 1.0e6, 10, 0.0001);
    m_nCorrectors = makeInteger(solverGroup, 2, 1, 100);
    m_ddtScheme = new QComboBox(solverGroup);
    m_ddtScheme->setObjectName(QStringLiteral("cavityDdtSchemeCombo"));
    m_ddtScheme->addItems({QStringLiteral("Euler"), QStringLiteral("backward"),
                           QStringLiteral("CrankNicolson 0.9"), QStringLiteral("CrankNicolson 1")});
    solverForm->addRow(QStringLiteral("Simulation mode"), m_timeMode);
    solverForm->addRow(QStringLiteral("Maximum SIMPLE iterations"), m_maximumIterations);
    solverForm->addRow(QStringLiteral("End time [s] (transient)"), m_endTime);
    solverForm->addRow(QStringLiteral("Time step Δt [s]"), m_deltaT);
    solverForm->addRow(QStringLiteral("Time integration scheme"), m_ddtScheme);
    solverForm->addRow(QStringLiteral("PIMPLE pressure correctors"), m_nCorrectors);
    solverForm->addRow(QStringLiteral("Write interval (iterations / time steps)"), m_writeInterval);
    root->addWidget(solverGroup);
    connect(m_timeMode, qOverload<int>(&QComboBox::currentIndexChanged),
            this, [this](int) { updateTimeModePresentation(); });

    auto* note = new QLabel(
        QStringLiteral("Boundary conditions are written automatically: topWall = fixedValue (Uₗᵢd, 0, 0); "
                       "leftWall/rightWall/bottomWall = noSlip; frontAndBack = empty. "
                       "Pressure is zeroGradient on solid walls and empty on front/back, with pRefCell/pRefValue for the closed domain."), this);
    note->setWordWrap(true);
    root->addWidget(note);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto* generate = buttons->addButton(QStringLiteral("Generate Cavity Case"), QDialogButtonBox::AcceptRole);
    generate->setObjectName(QStringLiteral("generateLidDrivenCavityButton"));
    connect(generate, &QPushButton::clicked, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    updateReynoldsNumber();
    updateTimeModePresentation();
}

cfdworkbench::openfoam::LidDrivenCavityConfiguration LidDrivenCavityDialog::configuration() const
{
    using namespace cfdworkbench::openfoam;
    LidDrivenCavityConfiguration config;
    config.caseName = m_caseName->text().trimmed().toStdString();
    config.targetDirectory = toPath(m_caseDirectory->text().trimmed());
    config.length = m_length->value();
    config.height = m_height->value();
    config.thickness = m_thickness->value();
    config.cellsX = static_cast<unsigned>(m_cellsX->value());
    config.cellsY = static_cast<unsigned>(m_cellsY->value());
    config.kinematicViscosity = m_kinematicViscosity->value();
    config.lidVelocity = m_lidVelocity->value();
    config.maximumIterations = static_cast<unsigned>(m_maximumIterations->value());
    config.writeInterval = static_cast<unsigned>(m_writeInterval->value());
    config.transient = m_timeMode->currentData().toBool();
    config.endTime = m_endTime->value();
    config.deltaT = m_deltaT->value();
    config.nCorrectors = static_cast<unsigned>(m_nCorrectors->value());
    config.ddtScheme = m_ddtScheme->currentText().trimmed().toStdString();
    return config;
}

void LidDrivenCavityDialog::browseDirectory()
{
    const QString selected = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Choose OpenFOAM cavity case directory"), m_caseDirectory->text());
    if (!selected.isEmpty()) m_caseDirectory->setText(selected);
}

void LidDrivenCavityDialog::updateTimeModePresentation()
{
    const bool transient = m_timeMode != nullptr && m_timeMode->currentData().toBool();
    if (m_maximumIterations) m_maximumIterations->setEnabled(!transient);
    if (m_endTime) m_endTime->setEnabled(transient);
    if (m_deltaT) m_deltaT->setEnabled(transient);
    if (m_ddtScheme) m_ddtScheme->setEnabled(transient);
    if (m_nCorrectors) m_nCorrectors->setEnabled(transient);
}

void LidDrivenCavityDialog::updateReynoldsNumber()
{
    const double reynolds = m_lidVelocity->value() * m_length->value()
        / m_kinematicViscosity->value();
    m_reynoldsLabel->setText(QString::number(reynolds, 'g', 8));
}
