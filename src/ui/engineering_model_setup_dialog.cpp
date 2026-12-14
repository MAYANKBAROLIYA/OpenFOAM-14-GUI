#include "ui/engineering_model_setup_dialog.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QScreen>
#include <QSpinBox>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QPushButton>
#include <QMessageBox>
#include <QRect>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTabWidget>
#include <QTabBar>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <array>
#include <utility>

namespace {

QDoubleSpinBox* makeDouble(QWidget* parent, double value, double minimum,
                           double maximum, int decimals, double step)
{
    auto* spin = new QDoubleSpinBox(parent);
    spin->setDecimals(decimals);
    spin->setRange(minimum, maximum);
    spin->setSingleStep(step);
    spin->setValue(value);
    spin->setKeyboardTracking(false);
    return spin;
}

void addVectorControls(QFormLayout* form, QWidget* parent,
                       const QString& label, const QString& prefix,
                       QDoubleSpinBox** controls,
                       const std::array<double, 3>& values)
{
    auto* row = new QWidget(parent);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    const std::array<QString, 3> axes{{QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")}};
    for (int axis = 0; axis < 3; ++axis) {
        controls[axis] = makeDouble(row, values[static_cast<std::size_t>(axis)], -1.0e9, 1.0e9, 9, 0.1);
        controls[axis]->setObjectName(prefix + axes[static_cast<std::size_t>(axis)] + QStringLiteral("Spin"));
        layout->addWidget(new QLabel(axes[static_cast<std::size_t>(axis)], row));
        layout->addWidget(controls[axis], 1);
    }
    form->addRow(label, row);
}

void addItem(QComboBox* combo, const QString& label, int value)
{
    combo->addItem(label, value);
}

} // namespace

EngineeringModelSetupDialog::EngineeringModelSetupDialog(
    const cfdworkbench::mesh::MeshData& mesh,
    const cfdworkbench::physics::EngineeringModelConfiguration* initialConfiguration,
    QWidget* parent,
    const QString& initialPage,
    bool eulerianModel)
    : QDialog(parent),
      m_mesh(&mesh),
      m_seed(initialConfiguration != nullptr
          ? *initialConfiguration
          : cfdworkbench::physics::makeDefaultEngineeringModelConfiguration(mesh)),
      m_eulerianModel(eulerianModel)
{
    using namespace cfdworkbench::physics;
    using cfdworkbench::openfoam::TurbulenceModel;

    setObjectName(QStringLiteral("engineeringModelSetupDialog"));
    QString taskName = QStringLiteral("Engineering Model");
    if (initialPage == QStringLiteral("materials")) taskName = QStringLiteral("physicalProperties");
    else if (initialPage == QStringLiteral("models")) taskName = QStringLiteral("momentumTransport");
    else if (initialPage == QStringLiteral("cellZones")) taskName = QStringLiteral("Cell Zones");
    else if (initialPage == QStringLiteral("boundaries") || initialPage == QStringLiteral("boundaryConditions")) taskName = QStringLiteral("Boundary Conditions");
    else if (initialPage == QStringLiteral("initialization")) taskName = QStringLiteral("Initial Fields");
    else if (initialPage == QStringLiteral("referenceValues")) taskName = QStringLiteral("Pressure Reference");
    setWindowTitle(QStringLiteral("%1 — OpenFOAM Foundation 14").arg(taskName));

    // Keep the action footer inside the actual usable desktop area. The form
    // is already hosted by a QScrollArea; allowing the dialog itself to extend
    // below the work area made Save/Cancel inaccessible on scaled Windows
    // displays (the common 1600x900 laptop configuration).
    QScreen* targetScreen = nullptr;
    if (parentWidget() != nullptr) targetScreen = parentWidget()->screen();
    if (targetScreen == nullptr) targetScreen = screen();
    if (targetScreen == nullptr) targetScreen = QGuiApplication::primaryScreen();
    const QRect available = targetScreen != nullptr
        ? targetScreen->availableGeometry() : QRect(0, 0, 1280, 800);
    constexpr int screenMargin = 32;
    const int targetWidth = std::max(640, std::min(1180, available.width() - screenMargin));
    const int targetHeight = std::max(480, std::min(900, available.height() - screenMargin));
    setMinimumSize(std::min(820, targetWidth), std::min(480, targetHeight));
    setMaximumSize(targetWidth, targetHeight);
    resize(targetWidth, targetHeight);
    if (targetScreen != nullptr) {
        move(available.x() + (available.width() - targetWidth) / 2,
             available.y() + (available.height() - targetHeight) / 2);
    }

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(8);

    const bool nativeOpenFoamMesh = mesh.format == cfdworkbench::mesh::MeshFormat::OpenFoamPolyMesh;
    const QString meshDimensionDescription = nativeOpenFoamMesh
        ? QStringLiteral("named boundary patches in the selected native OpenFOAM polyMesh. Patch names and polyPatch types are authoritative; Gmsh physical tags are not required")
        : (mesh.topological_dimension == 2
            ? QStringLiteral("named physical surface regions and boundary curves in the selected planar 2D Gmsh mesh")
            : QStringLiteral("named physical volume regions and boundary surfaces in the selected 3D Gmsh mesh"));
    auto* intro = new QLabel(
        QStringLiteral("Configure the shared mesh-bound engineering model against the %1. "
                       "These settings are saved with the CFD Workbench project and are used by the selected single-phase, VOF-mixture, or Eulerian-phase workflow. Save Engineering Model to persist the setup; case generation happens afterward from Generate OpenFOAM Case.")
            .arg(meshDimensionDescription), this);
    intro->setWordWrap(true);
    root->addWidget(intro);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* content = new QWidget(scroll);
    auto* contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(2, 2, 2, 2);
    contentLayout->setSpacing(10);

    auto* fluidGroup = new QGroupBox(QStringLiteral("physicalProperties — Newtonian, incompressible"), content);
    auto* fluidForm = new QFormLayout(fluidGroup);
    m_materialName = new QLineEdit(QString::fromStdString(m_seed.materialName), fluidGroup);
    m_materialName->setObjectName(QStringLiteral("engineeringMaterialNameEdit"));
    m_density = makeDouble(fluidGroup, m_seed.density, 1.0e-12, 1.0e12, 10, 10.0);
    m_density->setObjectName(QStringLiteral("engineeringDensitySpin"));
    m_dynamicViscosity = makeDouble(fluidGroup, m_seed.dynamicViscosity / m_seed.density, 1.0e-15, 1.0e6, 14, 1.0e-6);
    m_dynamicViscosity->setObjectName(QStringLiteral("engineeringNuSpin"));
    fluidForm->addRow(QStringLiteral("Material name"), m_materialName);
    fluidForm->addRow(QStringLiteral("rho [kg/m³]"), m_density);
    fluidForm->addRow(QStringLiteral("nu [m²/s]"), m_dynamicViscosity);
    auto* propertyNote = new QLabel(QStringLiteral("Foundation 14 physicalProperties uses the native entries nu and rho. Dynamic viscosity mu = rho*nu is used internally for engineering calculations; the dictionary does not use a mu entry. Pressure p is kinematic [m²/s²] for this incompressible workflow."), fluidGroup);
    propertyNote->setWordWrap(true);
    fluidForm->addRow(propertyNote);

    auto* modelGroup = new QGroupBox(QStringLiteral("momentumTransport"), content);
    auto* modelForm = new QFormLayout(modelGroup);
    m_turbulenceModel = new QComboBox(modelGroup);
    m_turbulenceModel->setObjectName(QStringLiteral("engineeringTurbulenceModelCombo"));
    addItem(m_turbulenceModel, QStringLiteral("Laminar"), static_cast<int>(TurbulenceModel::Laminar));
    if (m_eulerianModel) {
        // Foundation 14 phase-compressible model selection table used by
        // multiphaseEuler; exclude generic incompressible-only RAS/LES types.
        addItem(m_turbulenceModel, QStringLiteral("RAS — kEpsilon"), static_cast<int>(TurbulenceModel::KEpsilon));
        addItem(m_turbulenceModel, QStringLiteral("RAS — RNGkEpsilon"), static_cast<int>(TurbulenceModel::RNGkEpsilon));
        addItem(m_turbulenceModel, QStringLiteral("RAS — kOmegaSST"), static_cast<int>(TurbulenceModel::KOmegaSST));
        addItem(m_turbulenceModel, QStringLiteral("LES — Smagorinsky"), static_cast<int>(TurbulenceModel::LESSmagorinsky));
        addItem(m_turbulenceModel, QStringLiteral("LES — kEqn"), static_cast<int>(TurbulenceModel::LESkEqn));
        addItem(m_turbulenceModel, QStringLiteral("RAS — LaheyKEpsilon (multiphaseEuler)"), static_cast<int>(TurbulenceModel::LaheyKEpsilon));
        addItem(m_turbulenceModel, QStringLiteral("RAS — kOmegaSSTSato (multiphaseEuler)"), static_cast<int>(TurbulenceModel::KOmegaSSTSato));
        addItem(m_turbulenceModel, QStringLiteral("RAS — continuousGasKEpsilon (multiphaseEuler)"), static_cast<int>(TurbulenceModel::ContinuousGasKEpsilon));
        addItem(m_turbulenceModel, QStringLiteral("RAS — mixtureKEpsilon (multiphaseEuler)"), static_cast<int>(TurbulenceModel::MixtureKEpsilon));
        addItem(m_turbulenceModel, QStringLiteral("LES — SmagorinskyZhang (multiphaseEuler)"), static_cast<int>(TurbulenceModel::LESSmagorinskyZhang));
        addItem(m_turbulenceModel, QStringLiteral("LES — NicenoKEqn (multiphaseEuler)"), static_cast<int>(TurbulenceModel::LESNicenoKEqn));
        addItem(m_turbulenceModel, QStringLiteral("LES — continuousGasKEqn (multiphaseEuler)"), static_cast<int>(TurbulenceModel::LESContinuousGasKEqn));
    } else {
        addItem(m_turbulenceModel, QStringLiteral("RAS — kEpsilon"), static_cast<int>(TurbulenceModel::KEpsilon));
        addItem(m_turbulenceModel, QStringLiteral("RAS — RNGkEpsilon"), static_cast<int>(TurbulenceModel::RNGkEpsilon));
        addItem(m_turbulenceModel, QStringLiteral("RAS — realizableKE"), static_cast<int>(TurbulenceModel::RealizableKE));
        addItem(m_turbulenceModel, QStringLiteral("RAS — kOmega"), static_cast<int>(TurbulenceModel::KOmega));
        addItem(m_turbulenceModel, QStringLiteral("RAS — kOmega2006"), static_cast<int>(TurbulenceModel::KOmega2006));
        addItem(m_turbulenceModel, QStringLiteral("RAS — kOmegaSST"), static_cast<int>(TurbulenceModel::KOmegaSST));
        addItem(m_turbulenceModel, QStringLiteral("RAS — kOmegaSSTSAS"), static_cast<int>(TurbulenceModel::KOmegaSSTSAS));
        addItem(m_turbulenceModel, QStringLiteral("RAS — SpalartAllmaras"), static_cast<int>(TurbulenceModel::SpalartAllmaras));
        addItem(m_turbulenceModel, QStringLiteral("LES — Smagorinsky"), static_cast<int>(TurbulenceModel::LESSmagorinsky));
        addItem(m_turbulenceModel, QStringLiteral("LES — WALE"), static_cast<int>(TurbulenceModel::LESWALE));
        addItem(m_turbulenceModel, QStringLiteral("LES — kEqn"), static_cast<int>(TurbulenceModel::LESkEqn));
        addItem(m_turbulenceModel, QStringLiteral("LES — dynamicKEqn"), static_cast<int>(TurbulenceModel::LESdynamicKEqn));
    }
    const auto selectedModel = m_turbulenceModel->findData(static_cast<int>(m_seed.turbulenceModel));
    m_turbulenceModel->setCurrentIndex(selectedModel >= 0 ? selectedModel : 0);
    modelForm->addRow(QStringLiteral("Momentum transport"), m_turbulenceModel);
    auto* turbulenceCompatibilityNote = new QLabel(m_eulerianModel
        ? QStringLiteral("Eulerian turbulence choices follow the OpenFOAM Foundation 14 multiphaseEuler phase-compressible model registrations. The shared standard choices include kEpsilon, RNGkEpsilon, kOmegaSST, Smagorinsky and kEqn; phase-specific multiphase models are also listed. Models that are only registered for incompressible single-phase transport are intentionally not offered here, because selecting them would make foamRun reject the case.")
        : QStringLiteral("The VOF mixture workflow uses the same RAS/LES turbulence-model selection as incompressible single-phase flow. The selected model is carried into momentumTransport, initial turbulence fields, convection schemes, wall-distance settings and final-iteration linear solvers."), modelGroup);
    turbulenceCompatibilityNote->setWordWrap(true);
    modelForm->addRow(turbulenceCompatibilityNote);

    m_shipCfdProfile = new QComboBox(modelGroup);
    m_shipCfdProfile->setObjectName(QStringLiteral("engineeringShipCfdProfileCombo"));
    m_shipCfdProfile->addItem(QStringLiteral("Custom / keep current model"), QStringLiteral("custom"));
    m_shipCfdProfile->addItem(QStringLiteral("Ship resistance — k-ω SST + standard wall functions"), QStringLiteral("sst-standard"));
    m_shipCfdProfile->addItem(QStringLiteral("Ship resistance — k-ω SST + continuous Spalding wall function"), QStringLiteral("sst-spalding"));
    m_shipCfdProfile->addItem(QStringLiteral("Ship resistance comparison — k-ε + standard wall functions"), QStringLiteral("ke-standard"));
    m_shipCfdProfile->addItem(QStringLiteral("Ship resistance comparison — k-ε + continuous Spalding wall function"), QStringLiteral("ke-spalding"));
    modelForm->addRow(QStringLiteral("Ship CFD turbulence preset"), m_shipCfdProfile);

    m_turbulenceWallTreatment = new QComboBox(modelGroup);
    m_turbulenceWallTreatment->setObjectName(QStringLiteral("engineeringTurbulenceWallTreatmentCombo"));
    m_turbulenceWallTreatment->addItem(QStringLiteral("Standard wall functions"),
        static_cast<int>(cfdworkbench::openfoam::TurbulenceWallTreatment::StandardWallFunctions));
    m_turbulenceWallTreatment->addItem(QStringLiteral("Continuous Spalding wall function (nut)"),
        static_cast<int>(cfdworkbench::openfoam::TurbulenceWallTreatment::ContinuousSpalding));
    const int savedWallTreatment = m_turbulenceWallTreatment->findData(static_cast<int>(m_seed.turbulenceWallTreatment));
    m_turbulenceWallTreatment->setCurrentIndex(savedWallTreatment >= 0 ? savedWallTreatment : 0);
    modelForm->addRow(QStringLiteral("RANS nut wall treatment"), m_turbulenceWallTreatment);
    // These hull-resistance presets are for the single-fluid incompressible
    // workflow. The multiphaseEuler model uses phase-specific momentumTransport
    // dictionaries and does not yet route this wall-treatment selector there.
    m_shipCfdProfile->setEnabled(!m_eulerianModel);
    auto* shipModelNote = new QLabel(QStringLiteral(
        "Ship baseline: k-ω SST is the recommended starting point for resistance and hull-flow studies; k-ε is retained as a comparison model. "
        "Model coefficients remain at the OpenFOAM Foundation 14 defaults unless explicitly edited in the native momentumTransport dictionary. "
        "Standard wall functions target 30<y+<100; the continuous Spalding option is still a wall function, not wall-resolved integration. "
        "For a wall-resolved mesh, target y+≤1 with roughly 20 boundary-layer points and a growth ratio near 1.2 or lower."
    ), modelGroup);
    shipModelNote->setWordWrap(true);
    modelForm->addRow(shipModelNote);

    auto* zonesGroup = new QGroupBox(nativeOpenFoamMesh
        ? QStringLiteral("Native OpenFOAM volume mesh")
        : QStringLiteral("3D volume regions / cell zones"), content);
    auto* zonesLayout = new QVBoxLayout(zonesGroup);
    auto* zonesNote = new QLabel(nativeOpenFoamMesh
        ? QStringLiteral("This mesh already contains OpenFOAM volume cells. Native polyMesh does not carry Gmsh physical-volume tags, so no synthetic cell-zone tag is created. The named OpenFOAM boundary patches below remain the authoritative boundary identities.")
        : QStringLiteral("Every named physical volume region must be assigned to the active fluid domain for this single-fluid model. Solid zones and conjugate heat transfer are not part of this milestone."), zonesGroup);
    zonesNote->setWordWrap(true);
    zonesLayout->addWidget(zonesNote);
    m_cellZoneTable = new QTableWidget(static_cast<int>(m_seed.cellZones.size()), 4, zonesGroup);
    m_cellZoneTable->setObjectName(QStringLiteral("engineeringCellZoneTable"));
    m_cellZoneTable->setHorizontalHeaderLabels({QStringLiteral("Physical volume region"), QStringLiteral("Physical tag"), QStringLiteral("Cells"), QStringLiteral("Assignment")});
    m_cellZoneTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_cellZoneTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_cellZoneTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_cellZoneTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_cellZoneTable->verticalHeader()->setVisible(false);
    m_cellZoneTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_cellZoneTable->setAlternatingRowColors(true);
    m_cellZoneTable->setMinimumHeight(120);
    for (int row = 0; row < m_cellZoneTable->rowCount(); ++row) {
        const auto& zone = m_seed.cellZones[static_cast<std::size_t>(row)];
        auto* name = new QTableWidgetItem(QString::fromStdString(zone.name));
        name->setFlags(name->flags() & ~Qt::ItemIsEditable);
        m_cellZoneTable->setItem(row, 0, name);
        auto* tag = new QTableWidgetItem(QString::number(zone.physicalTag));
        tag->setFlags(tag->flags() & ~Qt::ItemIsEditable);
        m_cellZoneTable->setItem(row, 1, tag);
        auto* cells = new QTableWidgetItem(QString::number(static_cast<qulonglong>(zone.cellCount)));
        cells->setFlags(cells->flags() & ~Qt::ItemIsEditable);
        m_cellZoneTable->setItem(row, 2, cells);
        auto* assignment = new QComboBox(m_cellZoneTable);
        assignment->addItem(QStringLiteral("Select assignment…"), static_cast<int>(CellZoneRole::Unassigned));
        assignment->addItem(QStringLiteral("Fluid domain"), static_cast<int>(CellZoneRole::Fluid));
        assignment->setCurrentIndex(assignment->findData(static_cast<int>(zone.role)));
        assignment->setObjectName(QStringLiteral("cellZoneAssignment_%1").arg(QString::fromStdString(zone.name)));
        m_cellZoneTable->setCellWidget(row, 3, assignment);
    }
    zonesLayout->addWidget(m_cellZoneTable);

    auto* boundaryGroup = new QGroupBox(QStringLiteral("Per-patch boundary conditions"), content);
    auto* boundaryLayout = new QVBoxLayout(boundaryGroup);
    auto* boundaryNote = new QLabel(QStringLiteral(
        "Configure the geometric polyPatch type separately from the field conditions. U and p have independent Foundation 14 boundary conditions. "
        "Vector inputs are used as values, gradients, inlet values or freestream values according to the selected U condition; p input is used similarly for p. "
        "A closed domain with wall/symmetry boundaries is valid; mesh-check and closed-domain cases do not require artificial inlet/outlet patches. empty is only valid in the dedicated 2D workflow. prghPressure/prghTotalPressure belong to buoyant p_rgh solvers, not this incompressibleFluid kinematic-p solver."), boundaryGroup);
    boundaryNote->setWordWrap(true);
    boundaryLayout->addWidget(boundaryNote);
    m_boundaryTable = new QTableWidget(static_cast<int>(m_seed.boundaryConditions.size()), 9, boundaryGroup);
    m_boundaryTable->setObjectName(QStringLiteral("engineeringBoundaryConditionTable"));
    m_boundaryTable->setHorizontalHeaderLabels({QStringLiteral("Boundary patch"), QStringLiteral("Faces"), QStringLiteral("Mesh patch"), QStringLiteral("U condition"), QStringLiteral("p condition"), QStringLiteral("Ux / dUdx"), QStringLiteral("Uy / dUdy"), QStringLiteral("Uz / dUdz"), QStringLiteral("p / dpdn")});
    m_boundaryTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int column = 1; column < 9; ++column) m_boundaryTable->horizontalHeader()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    m_boundaryTable->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_boundaryTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_boundaryTable->verticalHeader()->setVisible(false);
    m_boundaryTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_boundaryTable->setAlternatingRowColors(true);
    m_boundaryTable->setMinimumHeight(260);
    m_boundaryControls.resize(m_seed.boundaryConditions.size());
    const QStringList velocityTypes{
        QStringLiteral("fixedValue"), QStringLiteral("noSlip"), QStringLiteral("movingWallVelocity"),
        QStringLiteral("slip"), QStringLiteral("fixedGradient"), QStringLiteral("zeroGradient"),
        QStringLiteral("inletOutlet"), QStringLiteral("pressureInletOutletVelocity"),
        QStringLiteral("freestream"), QStringLiteral("freestreamVelocity"), QStringLiteral("symmetry"), QStringLiteral("wedge"),
        QStringLiteral("empty (2D only)")};
    const QStringList pressureTypes{
        QStringLiteral("fixedValue"), QStringLiteral("zeroGradient"), QStringLiteral("fixedFluxPressure"),
        QStringLiteral("totalPressure"), QStringLiteral("prghPressure (p_rgh only)"),
        QStringLiteral("prghTotalPressure (p_rgh only)"), QStringLiteral("inletOutlet"),
        QStringLiteral("calculated"), QStringLiteral("symmetry"), QStringLiteral("wedge"),
        QStringLiteral("empty (2D only)")};
    for (int row = 0; row < m_boundaryTable->rowCount(); ++row) {
        const auto& patch = m_seed.boundaryConditions[static_cast<std::size_t>(row)];
        auto& controls = m_boundaryControls[static_cast<std::size_t>(row)];
        auto* name = new QTableWidgetItem(QString::fromStdString(patch.name));
        name->setFlags(name->flags() & ~Qt::ItemIsEditable);
        m_boundaryTable->setItem(row, 0, name);
        auto* faces = new QTableWidgetItem(QString::number(static_cast<qulonglong>(patch.faceCount)));
        faces->setFlags(faces->flags() & ~Qt::ItemIsEditable);
        m_boundaryTable->setItem(row, 1, faces);

        controls.meshType = new QComboBox(m_boundaryTable);
        controls.meshType->addItems({QStringLiteral("patch"), QStringLiteral("wall"), QStringLiteral("symmetryPlane"), QStringLiteral("wedge")});
        const auto meshType = QString::fromStdString(patch.meshPatchType.empty()
            ? ((patch.type == BoundaryConditionType::NoSlipWall || patch.type == BoundaryConditionType::SlipWall) ? "wall"
                : patch.type == BoundaryConditionType::Symmetry ? "symmetryPlane" : "patch")
            : patch.meshPatchType);
        controls.meshType->setCurrentText(meshType);
        controls.meshType->setObjectName(QStringLiteral("meshPatchType_%1").arg(QString::fromStdString(patch.name)));
        m_boundaryTable->setCellWidget(row, 2, controls.meshType);

        controls.velocityCondition = new QComboBox(m_boundaryTable);
        controls.velocityCondition->addItems(velocityTypes);
        controls.velocityCondition->setItemData(velocityTypes.indexOf(QStringLiteral("empty (2D only)")),
            QStringLiteral("empty"), Qt::UserRole + 1);
        const auto uModel = qobject_cast<QStandardItemModel*>(controls.velocityCondition->model());
        if (uModel != nullptr) {
            if (auto* item = uModel->item(velocityTypes.indexOf(QStringLiteral("empty (2D only)")))) item->setFlags(Qt::NoItemFlags);
        }
        const QString uCondition = QString::fromStdString(patch.velocityCondition.empty()
            ? (patch.type == BoundaryConditionType::VelocityInlet ? "fixedValue"
                : patch.type == BoundaryConditionType::PressureOutlet ? "pressureInletOutletVelocity"
                : patch.type == BoundaryConditionType::NoSlipWall ? "noSlip"
                : patch.type == BoundaryConditionType::SlipWall ? "slip"
                : patch.type == BoundaryConditionType::Symmetry ? "symmetry" : "zeroGradient")
            : patch.velocityCondition);
        controls.velocityCondition->setCurrentText(uCondition);
        controls.velocityCondition->setObjectName(QStringLiteral("velocityCondition_%1").arg(QString::fromStdString(patch.name)));
        controls.velocityCondition->setToolTip(QStringLiteral("For a stationary mesh with a moving lid (standard lid-driven cavity), select fixedValue and enter the lid velocity. movingWallVelocity derives wall velocity from mesh motion; its value entry is only an initial value, so it requires a moving-mesh case. freestream is the generic free-stream condition; freestreamVelocity is its velocity-specific form."));
        m_boundaryTable->setCellWidget(row, 3, controls.velocityCondition);

        controls.pressureCondition = new QComboBox(m_boundaryTable);
        controls.pressureCondition->addItems(pressureTypes);
        const auto pModel = qobject_cast<QStandardItemModel*>(controls.pressureCondition->model());
        if (pModel != nullptr) {
            for (const auto& disabledLabel : {QStringLiteral("prghPressure (p_rgh only)"),
                                               QStringLiteral("prghTotalPressure (p_rgh only)"),
                                               QStringLiteral("empty (2D only)" )}) {
                const int index = pressureTypes.indexOf(disabledLabel);
                if (auto* item = pModel->item(index)) item->setFlags(Qt::NoItemFlags);
            }
        }
        const QString pCondition = QString::fromStdString(patch.pressureCondition.empty()
            ? (patch.type == BoundaryConditionType::PressureOutlet ? "fixedValue"
                : patch.type == BoundaryConditionType::SlipWall ? "fixedFluxPressure"
                : patch.type == BoundaryConditionType::Symmetry ? "symmetry" : "zeroGradient")
            : patch.pressureCondition);
        controls.pressureCondition->setCurrentText(pCondition);
        controls.pressureCondition->setObjectName(QStringLiteral("pressureCondition_%1").arg(QString::fromStdString(patch.name)));
        m_boundaryTable->setCellWidget(row, 4, controls.pressureCondition);

        const std::array<QString, 3> axis{{QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z")}};
        for (int component = 0; component < 3; ++component) {
            auto* control = makeDouble(m_boundaryTable, patch.velocity[static_cast<std::size_t>(component)], -1.0e9, 1.0e9, 9, 0.1);
            control->setObjectName(QStringLiteral("boundary_%1_U%2").arg(QString::fromStdString(patch.name), axis[static_cast<std::size_t>(component)]));
            m_boundaryTable->setCellWidget(row, 5 + component, control);
            controls.velocity[component] = control;
        }
        controls.pressure = makeDouble(m_boundaryTable, patch.kinematicPressure, -1.0e12, 1.0e12, 10, 0.1);
        controls.pressure->setObjectName(QStringLiteral("boundary_%1_p").arg(QString::fromStdString(patch.name)));
        m_boundaryTable->setCellWidget(row, 8, controls.pressure);

        connect(controls.meshType, qOverload<int>(&QComboBox::currentIndexChanged), this,
                [this, row](int) { updateBoundaryRowControls(row); });
        connect(controls.velocityCondition, qOverload<int>(&QComboBox::currentIndexChanged), this,
                [this, row](int) { updateBoundaryRowControls(row); });
        connect(controls.pressureCondition, qOverload<int>(&QComboBox::currentIndexChanged), this,
                [this, row](int) { updateBoundaryRowControls(row); });
        updateBoundaryRowControls(row);
    }
    boundaryLayout->addWidget(m_boundaryTable);

    auto* initialGroup = new QGroupBox(QStringLiteral("Initial and reference conditions"), content);
    auto* initialForm = new QFormLayout(initialGroup);
    addVectorControls(initialForm, initialGroup, QStringLiteral("Initial internal velocity U [m/s]"),
                      QStringLiteral("engineeringInitialVelocity"), m_initialVelocity, m_seed.initialVelocity);
    m_initialPressure = makeDouble(initialGroup, m_seed.initialKinematicPressure, -1.0e12, 1.0e12, 10, 0.1);
    m_initialPressure->setObjectName(QStringLiteral("engineeringInitialPressureSpin"));
    m_initialPressure->setToolTip(QStringLiteral("For incompressible VOF this initializes the kinematic p_rgh field; edit the complete field and patch entries under Native OpenFOAM Case Files → 0/p_rgh."));
    initialForm->addRow(QStringLiteral("Initial internal p / p_rgh [m²/s²]"), m_initialPressure);

    auto* referenceGroup = new QGroupBox(QStringLiteral("Pressure reference values"), content);
    auto* referenceForm = new QFormLayout(referenceGroup);
    m_referenceCell = new QSpinBox(referenceGroup);
    m_referenceCell->setObjectName(QStringLiteral("engineeringPressureReferenceCellSpin"));
    const int maxCell = mesh.cell_count > 0
        ? static_cast<int>(std::min<std::size_t>(mesh.cell_count - 1, 2000000000u)) : 0;
    m_referenceCell->setRange(0, maxCell);
    m_referenceCell->setValue(m_seed.pressureReferenceCell);
    m_referencePressure = makeDouble(referenceGroup, m_seed.pressureReferenceValue, -1.0e12, 1.0e12, 10, 0.1);
    m_referencePressure->setObjectName(QStringLiteral("engineeringPressureReferenceValueSpin"));
    referenceForm->addRow(QStringLiteral("Pressure reference cell"), m_referenceCell);
    referenceForm->addRow(QStringLiteral("Pressure reference value [m²/s²]"), m_referencePressure);

    auto* turbulenceGroup = new QGroupBox(QStringLiteral("RANS initialization (only when a RAS model is selected)"), content);
    auto* turbulenceForm = new QFormLayout(turbulenceGroup);
    m_turbulenceIntensity = makeDouble(turbulenceGroup, m_seed.turbulenceIntensity, 0.0001, 0.9999, 4, 0.01);
    m_turbulenceIntensity->setObjectName(QStringLiteral("engineeringTurbulenceIntensitySpin"));
    m_turbulenceLengthScale = makeDouble(turbulenceGroup, m_seed.turbulenceLengthScale, 1.0e-9, 1.0e6, 8, 0.001);
    m_turbulenceLengthScale->setObjectName(QStringLiteral("engineeringTurbulenceLengthScaleSpin"));
    turbulenceForm->addRow(QStringLiteral("Turbulence intensity I [fraction]"), m_turbulenceIntensity);
    turbulenceForm->addRow(QStringLiteral("Turbulence length scale L [m]"), m_turbulenceLengthScale);
    auto* turbulenceNote = new QLabel(QStringLiteral("For RANS, initial k, ε or ω values are derived from inlet velocity, turbulence intensity and length scale in the Foundation 14 case-generation step."), turbulenceGroup);
    turbulenceNote->setWordWrap(true);
    turbulenceForm->addRow(turbulenceNote);

    auto* tabs = new QTabWidget(content);
    tabs->setObjectName(QStringLiteral("engineeringModelTaskTabs"));
    auto addTabPage = [tabs](const QString& title, const QString& objectName,
                             const std::vector<QWidget*>& widgets) {
        auto* page = new QWidget(tabs);
        page->setObjectName(objectName);
        auto* layout = new QVBoxLayout(page);
        layout->setContentsMargins(8, 8, 8, 8);
        for (auto* widget : widgets) layout->addWidget(widget);
        layout->addStretch(1);
        tabs->addTab(page, title);
    };
    // Each Simulation Tree leaf opens its own focused editor page. Keep the
    // pages in one reusable dialog class, but never expose a combined tabbed
    // "everything" window during normal tree navigation.
    addTabPage(QStringLiteral("physicalProperties"), QStringLiteral("engineeringMaterialsPage"), {fluidGroup});
    addTabPage(QStringLiteral("momentumTransport"), QStringLiteral("engineeringModelsPage"), {modelGroup, turbulenceGroup});
    addTabPage(QStringLiteral("Cell Zones"), QStringLiteral("engineeringCellZonesPage"), {zonesGroup});
    addTabPage(QStringLiteral("Boundary Conditions"), QStringLiteral("engineeringBoundariesPage"), {boundaryGroup});
    addTabPage(QStringLiteral("Initialization"), QStringLiteral("engineeringInitializationPage"), {initialGroup});
    addTabPage(QStringLiteral("Reference Values"), QStringLiteral("engineeringReferenceValuesPage"), {referenceGroup});
    int selectedTab = 1;
    if (initialPage == QStringLiteral("materials")) selectedTab = 0;
    else if (initialPage == QStringLiteral("cellZones")) selectedTab = 2;
    else if (initialPage == QStringLiteral("boundaries") || initialPage == QStringLiteral("boundaryConditions")) selectedTab = 3;
    else if (initialPage == QStringLiteral("initialization")) selectedTab = 4;
    else if (initialPage == QStringLiteral("referenceValues")) selectedTab = 5;
    tabs->setCurrentIndex(selectedTab);
    // Keep the editor task-specific: no combined multi-section Engineering Physics window.
    tabs->tabBar()->setVisible(false);
    contentLayout->addWidget(tabs);
    scroll->setWidget(content);
    root->addWidget(scroll, 1);

    connect(m_shipCfdProfile, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        if (index <= 0) return;
        const QString profile = m_shipCfdProfile->itemData(index).toString();
        {
            const QSignalBlocker modelSignalBlocker(m_turbulenceModel);
            if (profile.startsWith(QStringLiteral("sst-")))
                m_turbulenceModel->setCurrentIndex(m_turbulenceModel->findData(static_cast<int>(cfdworkbench::openfoam::TurbulenceModel::KOmegaSST)));
            else if (profile.startsWith(QStringLiteral("ke-")))
                m_turbulenceModel->setCurrentIndex(m_turbulenceModel->findData(static_cast<int>(cfdworkbench::openfoam::TurbulenceModel::KEpsilon)));
        }
        const auto treatment = profile.endsWith(QStringLiteral("spalding"))
            ? cfdworkbench::openfoam::TurbulenceWallTreatment::ContinuousSpalding
            : cfdworkbench::openfoam::TurbulenceWallTreatment::StandardWallFunctions;
        m_turbulenceWallTreatment->setCurrentIndex(m_turbulenceWallTreatment->findData(static_cast<int>(treatment)));
        updateTurbulenceControls();
    });
    connect(m_turbulenceModel, qOverload<int>(&QComboBox::currentIndexChanged),
            this, [this](int) {
                if (m_shipCfdProfile != nullptr && m_shipCfdProfile->currentIndex() != 0)
                    m_shipCfdProfile->setCurrentIndex(0);
                updateTurbulenceControls();
            });
    updateTurbulenceControls();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    buttons->setObjectName(QStringLiteral("engineeringModelSetupButtons"));
    buttons->setOrientation(Qt::Horizontal);
    auto* apply = buttons->addButton(QStringLiteral("Save Engineering Model"), QDialogButtonBox::AcceptRole);
    apply->setObjectName(QStringLiteral("saveEngineeringModelButton"));
    connect(apply, &QPushButton::clicked, this, [this]() {
        const auto candidate = configuration();
        const auto issues = cfdworkbench::physics::validateEngineeringModelConfiguration(*m_mesh, candidate);
        if (!issues.empty()) {
            QString message;
            for (const auto& issue : issues) {
                message += QString::fromStdString(issue) + QLatin1Char('\n');
            }
            QMessageBox::warning(this, QStringLiteral("Engineering Model Validation"), message);
            return;
        }
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

cfdworkbench::physics::EngineeringModelConfiguration EngineeringModelSetupDialog::configuration() const
{
    using namespace cfdworkbench::physics;
    auto result = m_seed;
    result.materialName = m_materialName->text().trimmed().toStdString();
    result.density = m_density->value();
    result.dynamicViscosity = result.density * m_dynamicViscosity->value();
    result.turbulenceModel = static_cast<cfdworkbench::openfoam::TurbulenceModel>(m_turbulenceModel->currentData().toInt());
    result.turbulenceWallTreatment = cfdworkbench::openfoam::isTwoEquationRasModel(result.turbulenceModel)
        ? static_cast<cfdworkbench::openfoam::TurbulenceWallTreatment>(m_turbulenceWallTreatment->currentData().toInt())
        : cfdworkbench::openfoam::TurbulenceWallTreatment::StandardWallFunctions;
    for (int component = 0; component < 3; ++component) {
        result.initialVelocity[static_cast<std::size_t>(component)] = m_initialVelocity[component]->value();
    }
    result.initialKinematicPressure = m_initialPressure->value();
    result.pressureReferenceCell = m_referenceCell->value();
    result.pressureReferenceValue = m_referencePressure->value();
    result.turbulenceIntensity = m_turbulenceIntensity->value();
    result.turbulenceLengthScale = m_turbulenceLengthScale->value();

    for (int row = 0; row < m_cellZoneTable->rowCount(); ++row) {
        auto* assignment = qobject_cast<QComboBox*>(m_cellZoneTable->cellWidget(row, 3));
        if (assignment == nullptr) continue;
        result.cellZones[static_cast<std::size_t>(row)].role = static_cast<CellZoneRole>(assignment->currentData().toInt());
        result.cellZones[static_cast<std::size_t>(row)].materialName = result.materialName;
    }
    for (int row = 0; row < m_boundaryTable->rowCount(); ++row) {
        auto& patch = result.boundaryConditions[static_cast<std::size_t>(row)];
        const auto& controls = m_boundaryControls[static_cast<std::size_t>(row)];
        if (controls.meshType != nullptr) patch.meshPatchType = controls.meshType->currentText().toStdString();
        if (controls.velocityCondition != nullptr) patch.velocityCondition = controls.velocityCondition->currentText().toStdString();
        if (controls.pressureCondition != nullptr) patch.pressureCondition = controls.pressureCondition->currentText().toStdString();
        for (int component = 0; component < 3; ++component) {
            if (controls.velocity[component] != nullptr) patch.velocity[static_cast<std::size_t>(component)] = controls.velocity[component]->value();
        }
        if (controls.pressure != nullptr) patch.kinematicPressure = controls.pressure->value();
        // Map the new independent U/p selections back to the legacy role so
        // older project summaries and turbulence initialisation remain stable.
        if (patch.meshPatchType == "wall") {
            patch.type = patch.velocityCondition == "slip"
                ? BoundaryConditionType::SlipWall : BoundaryConditionType::NoSlipWall;
        } else if (patch.meshPatchType == "symmetryPlane") patch.type = BoundaryConditionType::Symmetry;
        else if (patch.velocityCondition == "fixedValue" && patch.pressureCondition == "zeroGradient") patch.type = BoundaryConditionType::VelocityInlet;
        else if (patch.pressureCondition == "fixedValue" && patch.velocityCondition == "pressureInletOutletVelocity") patch.type = BoundaryConditionType::PressureOutlet;
        else patch.type = BoundaryConditionType::ZeroGradient;
    }
    return result;
}

void EngineeringModelSetupDialog::updateTurbulenceControls()
{
    const auto model = static_cast<cfdworkbench::openfoam::TurbulenceModel>(m_turbulenceModel->currentData().toInt());
    const bool enabled = cfdworkbench::openfoam::requiresTurbulenceIntensityInitialization(model);
    const bool wallTreatmentEnabled = !m_eulerianModel && cfdworkbench::openfoam::isTwoEquationRasModel(model);
    m_turbulenceIntensity->setEnabled(enabled);
    m_turbulenceLengthScale->setEnabled(enabled);
    m_turbulenceWallTreatment->setEnabled(wallTreatmentEnabled);
    m_shipCfdProfile->setEnabled(!m_eulerianModel);
}

void EngineeringModelSetupDialog::updateBoundaryRowControls(int row)
{
    if (row < 0 || static_cast<std::size_t>(row) >= m_boundaryControls.size()) return;
    auto& controls = m_boundaryControls[static_cast<std::size_t>(row)];
    if (controls.meshType == nullptr || controls.velocityCondition == nullptr || controls.pressureCondition == nullptr) return;

    const QString meshType = controls.meshType->currentText();
    const bool geometricConstraint = meshType == QStringLiteral("symmetryPlane") || meshType == QStringLiteral("wedge");
    if (meshType == QStringLiteral("symmetryPlane")) {
        controls.velocityCondition->setCurrentText(QStringLiteral("symmetry"));
        controls.pressureCondition->setCurrentText(QStringLiteral("symmetry"));
    } else if (meshType == QStringLiteral("wedge")) {
        controls.velocityCondition->setCurrentText(QStringLiteral("wedge"));
        controls.pressureCondition->setCurrentText(QStringLiteral("wedge"));
    } else {
        // Leaving a geometric constraint should not leave the old field
        // constraint selected on an ordinary patch/wall.
        if (controls.velocityCondition->currentText() == QStringLiteral("symmetry")
            || controls.velocityCondition->currentText() == QStringLiteral("wedge")) {
            controls.velocityCondition->setCurrentText(meshType == QStringLiteral("wall")
                ? QStringLiteral("noSlip") : QStringLiteral("zeroGradient"));
        }
        if (controls.pressureCondition->currentText() == QStringLiteral("symmetry")
            || controls.pressureCondition->currentText() == QStringLiteral("wedge")) {
            controls.pressureCondition->setCurrentText(QStringLiteral("zeroGradient"));
        }
    }
    controls.velocityCondition->setEnabled(!geometricConstraint);
    controls.pressureCondition->setEnabled(!geometricConstraint);

    const QString u = controls.velocityCondition->currentText();
    const bool needsVector = u == QStringLiteral("fixedValue") || u == QStringLiteral("movingWallVelocity")
        || u == QStringLiteral("fixedGradient") || u == QStringLiteral("inletOutlet")
        || u == QStringLiteral("pressureInletOutletVelocity") || u == QStringLiteral("freestreamVelocity")
        || u == QStringLiteral("freestream");
    for (auto* component : controls.velocity) {
        if (component != nullptr) {
            component->setEnabled(needsVector);
            component->setToolTip(u == QStringLiteral("fixedGradient")
                ? QStringLiteral("Vector gradient components for fixedGradient [1/s].")
                : u == QStringLiteral("movingWallVelocity")
                    ? QStringLiteral("Initial U value only. Actual wall velocity is derived from mesh motion; this is not the prescribed lid speed on a stationary mesh.")
                    : u == QStringLiteral("fixedValue")
                        ? QStringLiteral("Prescribed velocity [m/s]. Use fixedValue for a moving lid on a stationary mesh.")
                        : QStringLiteral("Velocity / inlet / freestream vector [m/s]."));
        }
    }
    const QString p = controls.pressureCondition->currentText();
    const bool needsPressure = p == QStringLiteral("fixedValue") || p == QStringLiteral("fixedFluxPressure")
        || p == QStringLiteral("totalPressure") || p == QStringLiteral("inletOutlet")
        || p == QStringLiteral("fixedGradient") || p == QStringLiteral("calculated");
    if (controls.pressure != nullptr) {
        controls.pressure->setEnabled(needsPressure);
        controls.pressure->setToolTip(p == QStringLiteral("fixedGradient")
            ? QStringLiteral("Pressure gradient for fixedGradient.")
            : p == QStringLiteral("totalPressure") ? QStringLiteral("Total kinematic pressure p0 [m²/s²].")
            : p == QStringLiteral("fixedFluxPressure") ? QStringLiteral("Initial kinematic pressure value; the patch gradient is adjusted to match flux.")
            : QStringLiteral("Kinematic pressure / inlet value [m²/s²]."));
    }
}
