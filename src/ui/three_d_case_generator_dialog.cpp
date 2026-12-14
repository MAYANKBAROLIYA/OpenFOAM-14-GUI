#include "ui/three_d_case_generator_dialog.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

std::filesystem::path toPath(const QString& value)
{
    const QByteArray utf8 = value.toUtf8();
    return std::filesystem::u8path(utf8.constData(), utf8.constData() + utf8.size());
}

QString couplingName(const std::string& value)
{
    if (value == "PISO") return QStringLiteral("PISO-style (PIMPLE with one outer corrector)");
    if (value == "PIMPLE") return QStringLiteral("PIMPLE outer-corrector loop");
    return QStringLiteral("SIMPLE");
}

} // namespace

ThreeDCaseGeneratorDialog::ThreeDCaseGeneratorDialog(
    const std::filesystem::path& defaultCaseDirectory,
    const QString& defaultCaseName,
    const cfdworkbench::physics::EngineeringModelConfiguration& engineeringModel,
    const cfdworkbench::core::ProjectSimulationSetup& projectSetup,
    QWidget* parent,
    bool extrudedTwoDimensional)
    : QDialog(parent)
    , m_engineeringModel(engineeringModel)
    , m_projectSetup(projectSetup)
    , m_extrudedTwoDimensional(extrudedTwoDimensional)
{
    setObjectName(m_extrudedTwoDimensional
        ? QStringLiteral("twoDExtrudedCaseGeneratorDialog")
        : QStringLiteral("threeDCaseGeneratorDialog"));
    setWindowTitle(m_extrudedTwoDimensional
        ? QStringLiteral("Generate 2D OpenFOAM Foundation 14 Case")
        : QStringLiteral("Generate 3D OpenFOAM Foundation 14 Case"));
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    setSizeGripEnabled(true);
    setMinimumSize(560, 340);
    resize(700, 440);

    auto* root = new QVBoxLayout(this);
    auto* description = new QLabel(m_extrudedTwoDimensional
        ? QStringLiteral("Create the OpenFOAM case from the already converted one-cell-thick 2D mesh. Mesh extrusion is managed separately under Mesh. The original project mesh is not modified.")
        : QStringLiteral("Create the OpenFOAM case from the prepared 3D mesh (Gmsh or native OpenFOAM polyMesh) and saved project configuration."), this);
    description->setWordWrap(true);
    root->addWidget(description);

    auto* caseGroup = new QGroupBox(QStringLiteral("Case output"), this);
    auto* caseForm = new QFormLayout(caseGroup);
    m_caseName = new QLineEdit(defaultCaseName, caseGroup);
    m_caseName->setObjectName(QStringLiteral("threeDCaseNameEdit"));
    m_caseDirectory = new QLineEdit(QString::fromStdString(defaultCaseDirectory.u8string()), caseGroup);
    m_caseDirectory->setObjectName(QStringLiteral("threeDCaseDirectoryEdit"));
    auto* browse = new QPushButton(QStringLiteral("Browse…"), caseGroup);
    auto* pathRow = new QWidget(caseGroup);
    auto* pathLayout = new QHBoxLayout(pathRow);
    pathLayout->setContentsMargins(0, 0, 0, 0);
    pathLayout->addWidget(m_caseDirectory, 1);
    pathLayout->addWidget(browse);
    caseForm->addRow(QStringLiteral("Case name:"), m_caseName);
    caseForm->addRow(QStringLiteral("Directory:"), pathRow);
    root->addWidget(caseGroup);
    connect(browse, &QPushButton::clicked, this, &ThreeDCaseGeneratorDialog::browseDirectory);

    auto* modelGroup = new QGroupBox(QStringLiteral("Saved Physics configuration (read-only)"), this);
    auto* modelLayout = new QVBoxLayout(modelGroup);
    const double nu = m_engineeringModel.density > 0.0
        ? m_engineeringModel.dynamicViscosity / m_engineeringModel.density : 0.0;
    auto* modelSummary = new QLabel(QStringLiteral(
        "Material: %1    ρ = %2 kg/m³    μ = %3 Pa·s    ν = %4 m²/s\n"
        "Momentum transport: %5    Boundary patches: %6")
        .arg(QString::fromStdString(m_engineeringModel.materialName))
        .arg(m_engineeringModel.density, 0, 'g', 8)
        .arg(m_engineeringModel.dynamicViscosity, 0, 'g', 8)
        .arg(nu, 0, 'g', 8)
        .arg(QString::fromUtf8(cfdworkbench::physics::engineeringTurbulenceModelName(m_engineeringModel.turbulenceModel)))
        .arg(static_cast<qulonglong>(m_engineeringModel.boundaryConditions.size())), modelGroup);
    modelSummary->setWordWrap(true);
    modelSummary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    modelLayout->addWidget(modelSummary);

    const QString mode = m_projectSetup.time_mode == "transient"
        ? QStringLiteral("Transient") : QStringLiteral("Steady");
    const QString schemeSummary = QStringLiteral(
        "Simulation: %1    Coupling: %2\n"
        "End time / iteration limit: %3    Δt: %4    Write interval: %5\n"
        "These settings are read from the saved Solution editors. This dialog does not edit fvSchemes, fvSolution, controlDict, monitors, or mesh conversion.")
        .arg(mode, couplingName(m_projectSetup.pressure_velocity_coupling))
        .arg(m_projectSetup.end_time, 0, 'g', 8)
        .arg(m_projectSetup.delta_t, 0, 'g', 8)
        .arg(m_projectSetup.write_interval);
    auto* solutionSummary = new QLabel(schemeSummary, modelGroup);
    solutionSummary->setWordWrap(true);
    modelLayout->addWidget(solutionSummary);
    root->addWidget(modelGroup);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    buttons->setObjectName(QStringLiteral("threeDCaseGeneratorButtons"));
    auto* generateButton = buttons->addButton(QStringLiteral("Generate Case"), QDialogButtonBox::AcceptRole);
    generateButton->setObjectName(QStringLiteral("threeDGenerateCaseButton"));
    connect(generateButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

cfdworkbench::openfoam::ThreeDCaseConfiguration ThreeDCaseGeneratorDialog::configuration() const
{
    using namespace cfdworkbench::openfoam;
    ThreeDCaseConfiguration result;
    result.caseName = m_caseName->text().trimmed().toStdString();
    result.targetDirectory = toPath(m_caseDirectory->text().trimmed());
    result.engineeringModel = m_engineeringModel;
    result.timeMode = m_projectSetup.time_mode == "transient" ? CaseTimeMode::Transient : CaseTimeMode::Steady;
    if (m_projectSetup.pressure_velocity_coupling == "PISO") {
        result.pressureVelocityCoupling = PressureVelocityCoupling::PISO;
    } else if (m_projectSetup.pressure_velocity_coupling == "PIMPLE") {
        result.pressureVelocityCoupling = PressureVelocityCoupling::PIMPLE;
    } else {
        result.pressureVelocityCoupling = PressureVelocityCoupling::SIMPLE;
    }
    result.startFrom = m_projectSetup.start_from;
    result.startTime = m_projectSetup.start_time;
    result.stopAt = m_projectSetup.stop_at;
    result.endTime = m_projectSetup.end_time;
    result.deltaT = m_projectSetup.delta_t;
    result.writeControl = m_projectSetup.write_control;
    result.writeInterval = m_projectSetup.write_interval;
    result.writeIntervalValue = m_projectSetup.write_interval_value;
    result.purgeWrite = m_projectSetup.purge_write;
    result.writeFormat = m_projectSetup.write_format;
    result.writePrecision = m_projectSetup.write_precision;
    result.writeCompression = m_projectSetup.write_compression;
    result.timeFormat = m_projectSetup.time_format;
    result.timePrecision = m_projectSetup.time_precision;
    result.runTimeModifiable = m_projectSetup.run_time_modifiable;
    result.adjustTimeStep = m_projectSetup.adjust_time_step;
    result.maxCo = m_projectSetup.max_co;
    result.pSolver = m_projectSetup.p_solver;
    result.pSmoother = m_projectSetup.p_smoother;
    result.pTolerance = m_projectSetup.p_tolerance;
    result.pRelTol = m_projectSetup.p_rel_tol;
    result.pMaxIter = m_projectSetup.p_max_iter;
    result.pFinalTolerance = m_projectSetup.p_final_tolerance;
    result.pFinalRelTol = m_projectSetup.p_final_rel_tol;
    result.uSolver = m_projectSetup.u_solver;
    result.uSmoother = m_projectSetup.u_smoother;
    result.uTolerance = m_projectSetup.u_tolerance;
    result.uRelTol = m_projectSetup.u_rel_tol;
    result.uMaxIter = m_projectSetup.u_max_iter;
    result.uFinalTolerance = m_projectSetup.u_final_tolerance;
    result.uFinalRelTol = m_projectSetup.u_final_rel_tol;
    result.pResidualControl = m_projectSetup.p_residual_control;
    result.uResidualControl = m_projectSetup.u_residual_control;
    result.pRelaxation = m_projectSetup.p_relaxation;
    result.uRelaxation = m_projectSetup.u_relaxation;
    result.parallelProcessingEnabled = m_projectSetup.parallel_processing_enabled;
    result.decomposeParDictionary = m_projectSetup.decompose_par_dictionary;
    result.nCorrectors = m_projectSetup.n_correctors;
    result.nOuterCorrectors = m_projectSetup.n_outer_correctors;
    result.nNonOrthogonalCorrectors = m_projectSetup.n_non_orthogonal_correctors;
    result.ddtScheme = m_projectSetup.ddt_scheme;
    result.d2dt2Scheme = m_projectSetup.d2dt2_scheme;
    result.gradientScheme = m_projectSetup.gradient_scheme;
    result.convectionScheme = m_projectSetup.convection_scheme;
    result.turbulenceConvectionScheme = m_projectSetup.turbulence_convection_scheme;
    result.laplacianScheme = m_projectSetup.laplacian_scheme;
    result.interpolationScheme = m_projectSetup.interpolation_scheme;
    result.surfaceNormalGradientScheme = m_projectSetup.surface_normal_gradient_scheme;
    result.wallDistanceMethod = m_projectSetup.wall_distance_method;
    result.extrudedTwoDimensional = m_extrudedTwoDimensional;
    return result;
}

void ThreeDCaseGeneratorDialog::browseDirectory()
{
    const QString selected = QFileDialog::getExistingDirectory(
        this, m_extrudedTwoDimensional ? QStringLiteral("Select 2D OpenFOAM Case Directory")
                                      : QStringLiteral("Select 3D OpenFOAM Case Directory"),
        m_caseDirectory->text());
    if (!selected.isEmpty()) m_caseDirectory->setText(selected);
}
