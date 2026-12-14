#include "ui/case_generator_dialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <string>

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

CaseGeneratorDialog::CaseGeneratorDialog(
    const std::filesystem::path& defaultCaseDirectory,
    const QString& defaultCaseName,
    QWidget* parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("caseGeneratorDialog"));
    setWindowTitle(QStringLiteral("Generate OpenFOAM 14 Case"));
    setMinimumWidth(590);

    auto* root = new QVBoxLayout(this);
    auto* description = new QLabel(
        QStringLiteral("Generate a laminar 2D channel case for OpenFOAM Foundation 14. "
                       "The generated mesh uses blockMesh and the solver module is incompressibleFluid."), this);
    description->setWordWrap(true);
    root->addWidget(description);

    auto* projectGroup = new QGroupBox(QStringLiteral("Case output"), this);
    auto* projectForm = new QFormLayout(projectGroup);
    m_caseName = new QLineEdit(defaultCaseName, projectGroup);
    m_caseName->setObjectName(QStringLiteral("caseNameEdit"));
    m_caseDirectory = new QLineEdit(QString::fromStdString(defaultCaseDirectory.u8string()), projectGroup);
    m_caseDirectory->setObjectName(QStringLiteral("caseDirectoryEdit"));
    auto* browse = new QPushButton(QStringLiteral("Browse…"), projectGroup);
    auto* pathRow = new QWidget(projectGroup);
    auto* pathLayout = new QHBoxLayout(pathRow);
    pathLayout->setContentsMargins(0, 0, 0, 0);
    pathLayout->addWidget(m_caseDirectory, 1);
    pathLayout->addWidget(browse);
    projectForm->addRow(QStringLiteral("Case name:"), m_caseName);
    projectForm->addRow(QStringLiteral("Directory:"), pathRow);
    root->addWidget(projectGroup);
    connect(browse, &QPushButton::clicked, this, &CaseGeneratorDialog::browseDirectory);

    auto* physicsGroup = new QGroupBox(QStringLiteral("Physics and boundary conditions"), this);
    auto* physicsForm = new QFormLayout(physicsGroup);
    m_boundaryMode = new QComboBox(physicsGroup);
    m_boundaryMode->setObjectName(QStringLiteral("boundaryModeCombo"));
    m_boundaryMode->addItem(QStringLiteral("Velocity inlet / pressure outlet"),
                            static_cast<int>(cfdworkbench::openfoam::ChannelBoundaryMode::VelocityInletPressureOutlet));
    // The pressure-driven Poiseuille reference was a validation example, not
    // a production ship-CFD workflow. Keep it in the analytical regression
    // tests only; the GUI exposes the ordinary velocity-inlet channel setup.
    m_nu = makeDouble(physicsGroup, 1.0e-5, 1.0e-12, 1.0e2, 10, 1.0e-6);
    m_nu->setObjectName(QStringLiteral("kinematicViscositySpin"));
    m_inletVelocity = makeDouble(physicsGroup, 1.0, 1.0e-12, 1.0e6, 8, 0.1);
    m_inletPressure = makeDouble(physicsGroup, 0.1, 1.0e-12, 1.0e9, 8, 0.01);
    physicsForm->addRow(QStringLiteral("Flow setup:"), m_boundaryMode);
    physicsForm->addRow(QStringLiteral("Kinematic viscosity ν [m²/s]:"), m_nu);
    physicsForm->addRow(QStringLiteral("Inlet velocity [m/s]:"), m_inletVelocity);
    physicsForm->addRow(QStringLiteral("Inlet kinematic pressure [m²/s²]:"), m_inletPressure);
    root->addWidget(physicsGroup);

    auto* meshGroup = new QGroupBox(QStringLiteral("2D channel mesh"), this);
    auto* meshForm = new QFormLayout(meshGroup);
    m_length = makeDouble(meshGroup, 2.0, 1.0e-6, 1.0e6, 6, 0.1);
    m_height = makeDouble(meshGroup, 0.1, 1.0e-6, 1.0e6, 6, 0.01);
    m_thickness = makeDouble(meshGroup, 0.001, 1.0e-9, 1.0e3, 8, 0.001);
    m_cellsX = makeInteger(meshGroup, 200, 1, 10000);
    m_cellsY = makeInteger(meshGroup, 40, 1, 10000);
    meshForm->addRow(QStringLiteral("Length [m] :"), m_length);
    meshForm->addRow(QStringLiteral("Height [m] :"), m_height);
    meshForm->addRow(QStringLiteral("2D thickness [m] :"), m_thickness);
    meshForm->addRow(QStringLiteral("Cells along X:"), m_cellsX);
    meshForm->addRow(QStringLiteral("Cells along Y:"), m_cellsY);
    root->addWidget(meshGroup);

    auto* timeGroup = new QGroupBox(QStringLiteral("Simulation controls"), this);
    auto* timeForm = new QFormLayout(timeGroup);
    m_timeMode = new QComboBox(timeGroup);
    m_timeMode->setObjectName(QStringLiteral("timeModeCombo"));
    m_timeMode->addItem(QStringLiteral("Steady (steadyState)"),
                        static_cast<int>(cfdworkbench::openfoam::CaseTimeMode::Steady));
    m_timeMode->addItem(QStringLiteral("Transient (Euler)"),
                        static_cast<int>(cfdworkbench::openfoam::CaseTimeMode::Transient));
    m_endTime = makeDouble(timeGroup, 500.0, 1.0e-9, 1.0e12, 8, 10.0);
    m_deltaT = makeDouble(timeGroup, 1.0, 1.0e-12, 1.0e9, 10, 0.1);
    m_writeInterval = makeInteger(timeGroup, 50, 1, 100000000);
    timeForm->addRow(QStringLiteral("Time mode:"), m_timeMode);
    timeForm->addRow(QStringLiteral("End time / iteration limit:"), m_endTime);
    timeForm->addRow(QStringLiteral("Δt:"), m_deltaT);
    timeForm->addRow(QStringLiteral("Write every N time steps:"), m_writeInterval);
    root->addWidget(timeGroup);
    connect(m_timeMode, qOverload<int>(&QComboBox::currentIndexChanged),
            this, [this](int) { updateTimeModePresentation(); });

    auto* note = new QLabel(QStringLiteral(
        "Generated patches: inlet, outlet, topWall, bottomWall and frontAndBack (empty). "
        "The viscosity input is kinematic ν, as required by OpenFOAM Foundation 14 physicalProperties."), this);
    note->setWordWrap(true);
    note->setProperty("role", QStringLiteral("mutedText"));
    root->addWidget(note);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    buttons->setObjectName(QStringLiteral("caseGeneratorButtons"));
    auto* generateButton = buttons->addButton(QStringLiteral("Generate Case"), QDialogButtonBox::AcceptRole);
    generateButton->setObjectName(QStringLiteral("generateCaseButton"));
    connect(generateButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    updateTimeModePresentation();
}

cfdworkbench::openfoam::OpenFoamCaseConfiguration CaseGeneratorDialog::configuration() const
{
    using namespace cfdworkbench::openfoam;
    OpenFoamCaseConfiguration config;
    config.caseName = m_caseName->text().trimmed().toStdString();
    config.targetDirectory = toPath(m_caseDirectory->text().trimmed());
    config.boundaryMode = static_cast<ChannelBoundaryMode>(m_boundaryMode->currentData().toInt());
    config.timeMode = static_cast<CaseTimeMode>(m_timeMode->currentData().toInt());
    config.mesh.length = m_length->value();
    config.mesh.height = m_height->value();
    config.mesh.thickness = m_thickness->value();
    config.mesh.cellsX = static_cast<unsigned>(m_cellsX->value());
    config.mesh.cellsY = static_cast<unsigned>(m_cellsY->value());
    config.kinematicViscosity = m_nu->value();
    config.inletVelocity = m_inletVelocity->value();
    config.inletKinematicPressure = m_inletPressure->value();
    config.endTime = m_endTime->value();
    config.deltaT = m_deltaT->value();
    config.writeInterval = static_cast<unsigned>(m_writeInterval->value());
    return config;
}

void CaseGeneratorDialog::browseDirectory()
{
    const QString selected = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Choose OpenFOAM case directory"), m_caseDirectory->text());
    if (!selected.isEmpty()) m_caseDirectory->setText(selected);
}

void CaseGeneratorDialog::updateTimeModePresentation()
{
    const bool steady = m_timeMode->currentData().toInt()
        == static_cast<int>(cfdworkbench::openfoam::CaseTimeMode::Steady);
    m_endTime->setToolTip(steady
        ? QStringLiteral("For steadyState this is the pseudo-time iteration limit, not physical seconds.")
        : QStringLiteral("Physical simulation end time in seconds."));
    m_deltaT->setToolTip(steady
        ? QStringLiteral("Pseudo-time increment used by the steady-state run control.")
        : QStringLiteral("Physical time step in seconds. Check the Courant number for your mesh and velocity."));
}
