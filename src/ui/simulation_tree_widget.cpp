#include "ui/simulation_tree_widget.h"

#include <QApplication>
#include <QColor>
#include <QPainter>
#include <QPainterPath>
#include <QFont>
#include <QPixmap>
#include <QPen>
#include <QString>
#include <QTreeWidgetItem>

namespace {

QIcon engineeringTreeIcon(const QString& key)
{
    const QString normalized = key.toLower();
    QColor accent(QStringLiteral("#55a7df"));
    QString glyph = QStringLiteral("•");
    const auto starts = [&normalized](const QString& prefix) { return normalized.startsWith(prefix); };
    if (normalized == QStringLiteral("project")) { accent = QColor("#e5b34b"); glyph = QStringLiteral("W"); }
    else if (normalized.contains(QStringLiteral("geometry")) || starts(QStringLiteral("cadbody")) || starts(QStringLiteral("cadface")) || starts(QStringLiteral("cadedge"))) {
        accent = QColor("#55b8ad");
        glyph = normalized.contains(QStringLiteral("face")) ? QStringLiteral("F")
            : (normalized.contains(QStringLiteral("edge")) ? QStringLiteral("E")
            : (normalized.contains(QStringLiteral("body")) ? QStringLiteral("B") : QStringLiteral("◇")));
    }
    else if (normalized == QStringLiteral("mesh") || normalized == QStringLiteral("meshsettings") || normalized == QStringLiteral("meshstatistics") || normalized == QStringLiteral("boundarypatches") || starts(QStringLiteral("boundarypatch:"))) { accent = QColor("#6ea3e6"); glyph = normalized == QStringLiteral("meshstatistics") ? QStringLiteral("#") : (normalized == QStringLiteral("meshsettings") ? QStringLiteral("⚙") : QStringLiteral("▦")); }
    else if (normalized == QStringLiteral("physics") || normalized == QStringLiteral("fluidmodels") || normalized == QStringLiteral("materials") || normalized == QStringLiteral("cellzones") || normalized == QStringLiteral("boundaryconditions")) { accent = QColor("#59b77a"); glyph = normalized == QStringLiteral("materials") ? QStringLiteral("M") : (normalized == QStringLiteral("boundaryconditions") ? QStringLiteral("↔") : QStringLiteral("◉")); }
    else if (normalized == QStringLiteral("solution") || normalized == QStringLiteral("generatecase") || normalized == QStringLiteral("numericalschemes") || normalized == QStringLiteral("solutioncontrols") || normalized == QStringLiteral("runtimecontrols") || normalized == QStringLiteral("initialization")) { accent = QColor("#bc91df"); glyph = normalized == QStringLiteral("generatecase") ? QStringLiteral("Σ") : (normalized == QStringLiteral("initialization") ? QStringLiteral("I") : QStringLiteral("∑")); }
    else if (normalized == QStringLiteral("runcalculation")) { accent = QColor("#e2a64c"); glyph = QStringLiteral("▶"); }
    else if (normalized == QStringLiteral("results")) { accent = QColor("#e1a65c"); glyph = QStringLiteral("▤"); }
    else if (normalized == QStringLiteral("pressure")) { accent = QColor("#e27b70"); glyph = QStringLiteral("P"); }
    else if (normalized == QStringLiteral("velocity")) { accent = QColor("#5ca9df"); glyph = QStringLiteral("↗"); }
    else if (normalized == QStringLiteral("velocitycomponents")) { accent = QColor("#5ca9df"); glyph = QStringLiteral("Ux"); }
    else if (normalized == QStringLiteral("vectors")) { accent = QColor("#5ca9df"); glyph = QStringLiteral("V"); }
    else if (normalized == QStringLiteral("streamlines")) { accent = QColor("#5ca9df"); glyph = QStringLiteral("S"); }
    else if (normalized == QStringLiteral("drag")) { accent = QColor("#dc9d55"); glyph = QStringLiteral("Cd"); }
    else if (normalized == QStringLiteral("lift")) { accent = QColor("#dc9d55"); glyph = QStringLiteral("Cl"); }
    else if (normalized == QStringLiteral("moment")) { accent = QColor("#dc9d55"); glyph = QStringLiteral("Cm"); }
    else if (normalized == QStringLiteral("residuals")) { accent = QColor("#bb8dd9"); glyph = QStringLiteral("∿"); }
    else if (normalized == QStringLiteral("forces")) { accent = QColor("#dc9d55"); glyph = QStringLiteral("F"); }
    else if (normalized == QStringLiteral("animations")) { accent = QColor("#67b8a3"); glyph = QStringLiteral("▷"); }
    else if (normalized == QStringLiteral("referencevalues")) { accent = QColor("#59b77a"); glyph = QStringLiteral("R"); }
    else if (normalized == QStringLiteral("courantnumber")) { accent = QColor("#68b4c8"); glyph = QStringLiteral("Co"); }
    else if (normalized == QStringLiteral("forcecoefficients") || normalized == QStringLiteral("monitors") || normalized == QStringLiteral("massbalance") || normalized == QStringLiteral("flowrates")) { accent = QColor("#dc9d55"); glyph = normalized == QStringLiteral("forcecoefficients") ? QStringLiteral("Cd") : QStringLiteral("∿"); }
    else if (normalized == QStringLiteral("reportdefinitions")) { accent = QColor("#bc91df"); glyph = QStringLiteral("ƒ"); }

    QPixmap pixmap(22, 22);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(accent, 1.35));
    painter.setBrush(QColor(accent.red(), accent.green(), accent.blue(), 30));
    painter.drawRoundedRect(QRectF(1.75, 1.75, 18.5, 18.5), 5.0, 5.0);
    QFont font = painter.font();
    font.setBold(true);
    font.setPixelSize(glyph.size() > 1 ? 12 : 13);
    painter.setFont(font);
    painter.setPen(accent.lighter(115));
    painter.drawText(QRectF(2, 2, 18, 18), Qt::AlignCenter, glyph);
    return QIcon(pixmap);
}

} // namespace

SimulationTreeWidget::SimulationTreeWidget(QWidget* parent)
    : QTreeWidget(parent)
{
    setObjectName(QStringLiteral("simulationTree"));
    setColumnCount(1);
    setHeaderHidden(true);
    setAnimated(true);
    setIndentation(17);
    setUniformRowHeights(true);
    setExpandsOnDoubleClick(true);
    setSelectionMode(QAbstractItemView::SingleSelection);

    auto* project = addNode(nullptr, QStringLiteral("CFD Project"),
                            QStringLiteral("project"), engineeringTreeIcon(QStringLiteral("project")));

    auto* geometry = addNode(project, QStringLiteral("Geometry"),
                             QStringLiteral("geometry"), engineeringTreeIcon(QStringLiteral("geometry")));
    addNode(geometry, QStringLiteral("Imported Geometry"),
            QStringLiteral("importedGeometry"), engineeringTreeIcon(QStringLiteral("importedGeometry")));
    addNode(geometry, QStringLiteral("Parts"),
            QStringLiteral("geometryParts"), engineeringTreeIcon(QStringLiteral("geometryParts")));

    auto* mesh = addNode(project, QStringLiteral("Mesh"),
                         QStringLiteral("mesh"), engineeringTreeIcon(QStringLiteral("mesh")));
    addNode(mesh, QStringLiteral("Global Settings"),
            QStringLiteral("meshSettings"), engineeringTreeIcon(QStringLiteral("meshSettings")));
    addNode(mesh, QStringLiteral("Gmsh Meshing"),
            QStringLiteral("gmshMeshing"), engineeringTreeIcon(QStringLiteral("meshSettings")));
    addNode(mesh, QStringLiteral("Convert 2D Mesh to 3D Extruded Mesh"),
            QStringLiteral("convert2DTo3DMesh"), engineeringTreeIcon(QStringLiteral("meshSettings")));
    addNode(mesh, QStringLiteral("Convert Gmsh → OpenFOAM polyMesh"),
            QStringLiteral("convertGmshToOpenFoam"), engineeringTreeIcon(QStringLiteral("meshSettings")));
    addNode(mesh, QStringLiteral("blockMesh"),
            QStringLiteral("blockMesh"), engineeringTreeIcon(QStringLiteral("meshSettings")));
    addNode(mesh, QStringLiteral("snappyHexMesh"),
            QStringLiteral("snappyHexMesh"), engineeringTreeIcon(QStringLiteral("meshSettings")));
    addNode(mesh, QStringLiteral("surfaceFeatureExtract"),
            QStringLiteral("surfaceFeatureExtract"), engineeringTreeIcon(QStringLiteral("meshSettings")));
    addNode(mesh, QStringLiteral("Mesh Statistics"),
            QStringLiteral("meshStatistics"), engineeringTreeIcon(QStringLiteral("meshStatistics")));
    addNode(mesh, QStringLiteral("Boundary Patches"),
            QStringLiteral("boundaryPatches"), engineeringTreeIcon(QStringLiteral("boundaryPatches")));
    addNode(mesh, QStringLiteral("Check Mesh"),
            QStringLiteral("checkMesh"), engineeringTreeIcon(QStringLiteral("meshStatistics")));

    auto* physics = addNode(project, QStringLiteral("Physics"),
                            QStringLiteral("physics"), engineeringTreeIcon(QStringLiteral("physics")));
    addNode(physics, QStringLiteral("momentumTransport"),
            QStringLiteral("fluidModels"), engineeringTreeIcon(QStringLiteral("fluidModels")));
    addNode(physics, QStringLiteral("physicalProperties"),
            QStringLiteral("materials"), engineeringTreeIcon(QStringLiteral("materials")));
    addNode(physics, QStringLiteral("Cell Zones"),
            QStringLiteral("cellZones"), engineeringTreeIcon(QStringLiteral("cellZones")));
    addNode(physics, QStringLiteral("Boundary Conditions"),
            QStringLiteral("boundaryConditions"), engineeringTreeIcon(QStringLiteral("boundaryConditions")));

    auto* solution = addNode(project, QStringLiteral("Solution"),
                             QStringLiteral("solution"), engineeringTreeIcon(QStringLiteral("solution")));
    addNode(solution, QStringLiteral("Generate OpenFOAM Case"),
            QStringLiteral("generateCase"), engineeringTreeIcon(QStringLiteral("generateCase")));
    addNode(solution, QStringLiteral("controlDict"),
            QStringLiteral("runTimeControls"), engineeringTreeIcon(QStringLiteral("runTimeControls")));
    addNode(solution, QStringLiteral("fvSchemes"),
            QStringLiteral("numericalSchemes"), engineeringTreeIcon(QStringLiteral("numericalSchemes")));
    addNode(solution, QStringLiteral("fvSolution"),
            QStringLiteral("solutionControls"), engineeringTreeIcon(QStringLiteral("solutionControls")));
    addNode(solution, QStringLiteral("Initialization"),
            QStringLiteral("initialization"), engineeringTreeIcon(QStringLiteral("initialization")));
    addNode(solution, QStringLiteral("Parallel Processing (decomposeParDict)"),
            QStringLiteral("parallelProcessing"), engineeringTreeIcon(QStringLiteral("solution")));
    addNode(solution, QStringLiteral("Run Calculation"),
            QStringLiteral("runCalculation"), engineeringTreeIcon(QStringLiteral("runCalculation")));

    // Monitoring is its own workflow category. OpenFOAM function objects are
    // entries under system/controlDict/functions, not a mandatory standalone directory.
    auto* monitors = addNode(project, QStringLiteral("Monitors"),
            QStringLiteral("monitors"), engineeringTreeIcon(QStringLiteral("monitors")));
    addNode(monitors, QStringLiteral("Configure Monitors"),
            QStringLiteral("monitorManager"), engineeringTreeIcon(QStringLiteral("reportDefinitions")));
    addNode(monitors, QStringLiteral("Reference Values — forceCoeffs"),
            QStringLiteral("referenceValues"), engineeringTreeIcon(QStringLiteral("referenceValues")));
    addNode(monitors, QStringLiteral("Function Objects — system/controlDict/functions"),
            QStringLiteral("functionObjects"), engineeringTreeIcon(QStringLiteral("forces")));
    addNode(monitors, QStringLiteral("Optional Function Include Files — system/functions/"),
            QStringLiteral("nativeCaseDirectory:system/functions"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(monitors, QStringLiteral("Report Definitions"),
            QStringLiteral("reportDefinitions"), engineeringTreeIcon(QStringLiteral("reportDefinitions")));
    addNode(monitors, QStringLiteral("Residuals"),
            QStringLiteral("residuals"), engineeringTreeIcon(QStringLiteral("residuals")));
    auto* forceCoefficients = addNode(monitors, QStringLiteral("Force Coefficients"),
            QStringLiteral("forceCoefficients"), engineeringTreeIcon(QStringLiteral("forces")));
    addNode(forceCoefficients, QStringLiteral("Drag (Cd)"),
            QStringLiteral("drag"), engineeringTreeIcon(QStringLiteral("drag")));
    addNode(forceCoefficients, QStringLiteral("Lift (Cl)"),
            QStringLiteral("lift"), engineeringTreeIcon(QStringLiteral("lift")));
    addNode(forceCoefficients, QStringLiteral("Moment (Cm)"),
            QStringLiteral("moment"), engineeringTreeIcon(QStringLiteral("forces")));
    addNode(monitors, QStringLiteral("Forces"),
            QStringLiteral("forceComponents"), engineeringTreeIcon(QStringLiteral("forces")));
    addNode(monitors, QStringLiteral("Mass Balance / Continuity"),
            QStringLiteral("massBalance"), engineeringTreeIcon(QStringLiteral("massBalance")));
    addNode(monitors, QStringLiteral("Flow Rates"),
            QStringLiteral("flowRates"), engineeringTreeIcon(QStringLiteral("flowRates")));
    addNode(monitors, QStringLiteral("Pressure Drop"),
            QStringLiteral("pressureDrop"), engineeringTreeIcon(QStringLiteral("flowRates")));
    addNode(monitors, QStringLiteral("Courant Number"),
            QStringLiteral("courantNumber"), engineeringTreeIcon(QStringLiteral("courantNumber")));

    // Multiphase inputs are grouped by native OpenFOAM case directory. This is
    // intentionally directory-based rather than hard-coding water/air field
    // names: Eulerian phase names and phase counts are project-defined, and the
    // browser discovers the actual 0/ and constant/ files dynamically.
    auto* multiphaseInputs = addNode(project,
            QStringLiteral("Multiphase Simulation Inputs (VOF / Eulerian)"),
            QStringLiteral("multiphaseNativeInputs"), engineeringTreeIcon(QStringLiteral("physics")));
    addNode(multiphaseInputs, QStringLiteral("Initial Fields and Boundary Conditions — 0/"),
            QStringLiteral("nativeCaseDirectory:0"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(multiphaseInputs, QStringLiteral("Phase Materials and Physical Models — constant/"),
            QStringLiteral("nativeCaseDirectory:constant"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(multiphaseInputs, QStringLiteral("Interphase Models — constant/"),
            QStringLiteral("nativeCaseDirectory:constant"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(multiphaseInputs, QStringLiteral("Time, Numerics and Solver Controls — system/"),
            QStringLiteral("nativeCaseDirectory:system"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(multiphaseInputs, QStringLiteral("All Native Case Files and Custom Dictionaries…"),
            QStringLiteral("nativeDictionaryBrowser"), engineeringTreeIcon(QStringLiteral("dictionary")));

    // Native case access mirrors the real on-disk OpenFOAM case layout. The
    // browser itself enumerates every directory and file dynamically.
    auto* nativeCase = addNode(project, QStringLiteral("Native OpenFOAM Case Files"),
            QStringLiteral("openFoamDictionaries"), engineeringTreeIcon(QStringLiteral("solution")));
    addNode(nativeCase, QStringLiteral("Browse / Create Native Case Files…"),
            QStringLiteral("nativeDictionaryBrowser"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeCase, QStringLiteral("0/ — Initial and Boundary Fields"),
            QStringLiteral("nativeCaseDirectory:0"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeCase, QStringLiteral("constant/ — Mesh and Physical Models"),
            QStringLiteral("nativeCaseDirectory:constant"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeCase, QStringLiteral("system/ — Numerical and Execution Dictionaries"),
            QStringLiteral("nativeCaseDirectory:system"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeCase, QStringLiteral("postProcessing/ — Runtime Outputs"),
            QStringLiteral("nativeCaseDirectory:postProcessing"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeCase, QStringLiteral("Time Directories — Written Fields"),
            QStringLiteral("nativeCaseDirectory:timeDirectories"), engineeringTreeIcon(QStringLiteral("dictionary")));
    // Native shortcut nodes are conveniences only. The case browser enumerates
    // every actual file dynamically, including solver-specific/custom entries.
    auto* nativeZero = addNode(nativeCase, QStringLiteral("0/ Fields"),
            QStringLiteral("nativeCaseDirectory:0"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeZero, QStringLiteral("U"), QStringLiteral("dictionary:0/U"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeZero, QStringLiteral("p"), QStringLiteral("dictionary:0/p"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeZero, QStringLiteral("p_rgh (VOF / Eulerian)"), QStringLiteral("dictionary:0/p_rgh"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeZero, QStringLiteral("phi"), QStringLiteral("dictionary:0/phi"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeZero, QStringLiteral("k"), QStringLiteral("dictionary:0/k"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeZero, QStringLiteral("epsilon"), QStringLiteral("dictionary:0/epsilon"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeZero, QStringLiteral("omega"), QStringLiteral("dictionary:0/omega"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeZero, QStringLiteral("R"), QStringLiteral("dictionary:0/R"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeZero, QStringLiteral("nut"), QStringLiteral("dictionary:0/nut"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeZero, QStringLiteral("nuTilda"), QStringLiteral("dictionary:0/nuTilda"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeZero, QStringLiteral("All phase fields — alpha.<phase>, U.<phase>, e.<phase> (open 0/)"),
            QStringLiteral("nativeCaseDirectory:0"), engineeringTreeIcon(QStringLiteral("dictionary")));
    auto* nativeConstant = addNode(nativeCase, QStringLiteral("constant/ Dictionaries"),
            QStringLiteral("nativeCaseDirectory:constant"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeConstant, QStringLiteral("physicalProperties"), QStringLiteral("dictionary:constant/physicalProperties"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeConstant, QStringLiteral("momentumTransport"), QStringLiteral("dictionary:constant/momentumTransport"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeConstant, QStringLiteral("turbulenceProperties"), QStringLiteral("dictionary:constant/turbulenceProperties"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeConstant, QStringLiteral("transportProperties"), QStringLiteral("dictionary:constant/transportProperties"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeConstant, QStringLiteral("g"), QStringLiteral("dictionary:constant/g"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeConstant, QStringLiteral("phaseProperties (VOF / Eulerian)"), QStringLiteral("dictionary:constant/phaseProperties"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeConstant, QStringLiteral("momentumTransfer (Eulerian)"), QStringLiteral("dictionary:constant/momentumTransfer"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeConstant, QStringLiteral("heatTransfer (Eulerian, if present)"), QStringLiteral("dictionary:constant/heatTransfer"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeConstant, QStringLiteral("thermophysicalProperties"), QStringLiteral("dictionary:constant/thermophysicalProperties"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeConstant, QStringLiteral("All phase properties — physicalProperties.<phase> / momentumTransport.<phase> (open constant/)"),
            QStringLiteral("nativeCaseDirectory:constant"), engineeringTreeIcon(QStringLiteral("dictionary")));
    auto* nativeSystem = addNode(nativeCase, QStringLiteral("system/ Dictionaries"),
            QStringLiteral("nativeCaseDirectory:system"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeSystem, QStringLiteral("controlDict"), QStringLiteral("dictionary:system/controlDict"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeSystem, QStringLiteral("fvSchemes"), QStringLiteral("dictionary:system/fvSchemes"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeSystem, QStringLiteral("fvSolution"), QStringLiteral("dictionary:system/fvSolution"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeSystem, QStringLiteral("VOF diagnostics include (cfdworkbenchVofDiagnostics)"),
            QStringLiteral("dictionary:system/cfdworkbenchVofDiagnostics"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeSystem, QStringLiteral("Eulerian diagnostics include (cfdworkbenchEulerianDiagnostics)"),
            QStringLiteral("dictionary:system/cfdworkbenchEulerianDiagnostics"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeSystem, QStringLiteral("decomposeParDict"), QStringLiteral("dictionary:system/decomposeParDict"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeSystem, QStringLiteral("fvConstraints"), QStringLiteral("dictionary:system/fvConstraints"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeSystem, QStringLiteral("fvModels"), QStringLiteral("dictionary:system/fvModels"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeSystem, QStringLiteral("fvOptions"), QStringLiteral("dictionary:system/fvOptions"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeSystem, QStringLiteral("blockMeshDict"), QStringLiteral("dictionary:system/blockMeshDict"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeSystem, QStringLiteral("snappyHexMeshDict"), QStringLiteral("dictionary:system/snappyHexMeshDict"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeSystem, QStringLiteral("surfaceFeatureExtractDict"), QStringLiteral("dictionary:system/surfaceFeatureExtractDict"), engineeringTreeIcon(QStringLiteral("dictionary")));
    addNode(nativeSystem, QStringLiteral("meshQualityDict"), QStringLiteral("dictionary:system/meshQualityDict"), engineeringTreeIcon(QStringLiteral("dictionary")));

    auto* results = addNode(project, QStringLiteral("Results"),
                            QStringLiteral("results"), engineeringTreeIcon(QStringLiteral("results")));
    addNode(results, QStringLiteral("Residuals"),
            QStringLiteral("residuals"), engineeringTreeIcon(QStringLiteral("residuals")));
    addNode(results, QStringLiteral("Pressure"),
            QStringLiteral("pressure"), engineeringTreeIcon(QStringLiteral("pressure")));
    addNode(results, QStringLiteral("Velocity"),
            QStringLiteral("velocity"), engineeringTreeIcon(QStringLiteral("velocity")));
    addNode(results, QStringLiteral("Velocity Components"),
            QStringLiteral("velocityComponents"), engineeringTreeIcon(QStringLiteral("velocityComponents")));
    addNode(results, QStringLiteral("Vectors (Beta)"),
            QStringLiteral("vectors"), engineeringTreeIcon(QStringLiteral("vectors")));
    addNode(results, QStringLiteral("Streamlines (Beta)"),
            QStringLiteral("streamlines"), engineeringTreeIcon(QStringLiteral("streamlines")));
    addNode(results, QStringLiteral("Animations"),
            QStringLiteral("animations"), engineeringTreeIcon(QStringLiteral("animations")));
    addNode(results, QStringLiteral("Open in ParaView (paraFoam)"),
            QStringLiteral("openInParaView"), engineeringTreeIcon(QStringLiteral("results")));

    expandAll();
    setCurrentItem(project);
}

QTreeWidgetItem* SimulationTreeWidget::addNode(QTreeWidgetItem* parent,
                                               const QString& label,
                                               const QString& key,
                                               const QIcon& icon)
{
    auto* item = parent != nullptr ? new QTreeWidgetItem(parent)
                                   : new QTreeWidgetItem(this);
    item->setText(0, label);
    item->setData(0, Qt::UserRole, key);
    if (!icon.isNull()) {
        item->setIcon(0, icon);
    }
    item->setToolTip(0, label);
    return item;
}

void SimulationTreeWidget::setProjectName(const QString& name)
{
    if (topLevelItemCount() > 0) {
        topLevelItem(0)->setText(0, name);
        topLevelItem(0)->setToolTip(0, name);
    }
}

void SimulationTreeWidget::setNodeStatus(const QString& key, const QString& status)
{
    const auto items = findItems(QStringLiteral("*"), Qt::MatchWildcard | Qt::MatchRecursive, 0);
    for (auto* item : items) {
        if (item->data(0, Qt::UserRole).toString() != key) continue;
        item->setData(0, Qt::UserRole + 1, status);
        const QString baseLabel = item->text(0);
        item->setToolTip(0, status.isEmpty() ? baseLabel
                                             : QStringLiteral("%1\nStatus: %2").arg(baseLabel, status));
        return;
    }
}


void SimulationTreeWidget::clearCadGeometryItems()
{
    for (const QString& key : {QStringLiteral("cadBodies"), QStringLiteral("cadFaces"),
                                QStringLiteral("cadEdges")}) {
        const auto items = findItems(QStringLiteral("*"), Qt::MatchWildcard | Qt::MatchRecursive, 0);
        for (auto* item : items) {
            if (item->data(0, Qt::UserRole).toString() != key) continue;
            QTreeWidgetItem* parentItem = item->parent();
            if (parentItem != nullptr) {
                const int index = parentItem->indexOfChild(item);
                if (index >= 0) delete parentItem->takeChild(index);
            }
            break;
        }
    }
}

void SimulationTreeWidget::setCadGeometryItems(const cfdworkbench::geometry::CadGeometryModel& model)
{
    clearCadGeometryItems();
    const auto allItems = findItems(QStringLiteral("*"), Qt::MatchWildcard | Qt::MatchRecursive, 0);
    QTreeWidgetItem* partsFolder = nullptr;
    for (auto* item : allItems) {
        if (item->data(0, Qt::UserRole).toString() == QStringLiteral("geometryParts")) {
            partsFolder = item;
            break;
        }
    }
    if (partsFolder == nullptr) return;


    auto* bodies = addNode(partsFolder, QStringLiteral("Bodies (%1)").arg(model.bodies.size()),
                           QStringLiteral("cadBodies"), engineeringTreeIcon(QStringLiteral("cadBodies")));
    for (const auto& body : model.bodies) {
        auto* bodyItem = addNode(bodies, QString::fromStdString(body.name),
                                 QStringLiteral("cadBody:%1").arg(body.id), engineeringTreeIcon(QStringLiteral("cadBody:")));
        bodyItem->setToolTip(0, QStringLiteral("%1\nFaces: %2")
            .arg(QString::fromStdString(body.name)).arg(body.face_ids.size()));
    }

    auto* faces = addNode(partsFolder, QStringLiteral("Faces (%1)").arg(model.faces.size()),
                          QStringLiteral("cadFaces"), engineeringTreeIcon(QStringLiteral("cadFaces")));
    for (const auto& face : model.faces) {
        auto* faceItem = addNode(faces, QString::fromStdString(face.name),
                                 QStringLiteral("cadFace:%1").arg(face.id), engineeringTreeIcon(QStringLiteral("cadFace:")));
        faceItem->setToolTip(0, QStringLiteral("%1\nBody: %2\nDisplay triangles: %3")
            .arg(QString::fromStdString(face.name))
            .arg(face.body_id >= 0 ? QString::number(face.body_id + 1) : QStringLiteral("Unassigned"))
            .arg(static_cast<qulonglong>(face.triangle_count)));
    }

    auto* edges = addNode(partsFolder, QStringLiteral("Edges (%1)").arg(model.edge_info.size()),
                          QStringLiteral("cadEdges"), engineeringTreeIcon(QStringLiteral("cadEdges")));
    for (const auto& edge : model.edge_info) {
        auto* edgeItem = addNode(edges, QString::fromStdString(edge.name),
                                 QStringLiteral("cadEdge:%1").arg(edge.id), engineeringTreeIcon(QStringLiteral("cadEdge:")));
        edgeItem->setToolTip(0, edge.has_display_polyline
            ? QStringLiteral("%1\nSelectable display edge").arg(QString::fromStdString(edge.name))
            : QStringLiteral("%1\nNo display polyline was produced by the CAD kernel")
                .arg(QString::fromStdString(edge.name)));
    }

    partsFolder->setExpanded(true);
    bodies->setExpanded(true);
    faces->setExpanded(false);
    edges->setExpanded(false);
}

QTreeWidgetItem* SimulationTreeWidget::findCadFaceItem(int faceId) const
{
    const QString key = QStringLiteral("cadFace:%1").arg(faceId);
    const auto items = findItems(QStringLiteral("*"), Qt::MatchWildcard | Qt::MatchRecursive, 0);
    for (auto* item : items) {
        if (item->data(0, Qt::UserRole).toString() == key) return item;
    }
    return nullptr;
}

QTreeWidgetItem* SimulationTreeWidget::findCadEdgeItem(int edgeId) const
{
    const QString key = QStringLiteral("cadEdge:%1").arg(edgeId);
    const auto items = findItems(QStringLiteral("*"), Qt::MatchWildcard | Qt::MatchRecursive, 0);
    for (auto* item : items) {
        if (item->data(0, Qt::UserRole).toString() == key) return item;
    }
    return nullptr;
}

void SimulationTreeWidget::setBoundaryPatches(const QStringList& names)
{
    QTreeWidgetItem* patchFolder = nullptr;
    const auto allItems = findItems(QStringLiteral("*"), Qt::MatchWildcard | Qt::MatchRecursive, 0);
    for (auto* item : allItems) {
        if (item->data(0, Qt::UserRole).toString() == QStringLiteral("boundaryPatches")) {
            patchFolder = item;
            break;
        }
    }
    if (patchFolder == nullptr) return;
    const auto previousChildren = patchFolder->takeChildren();
    for (auto* child : previousChildren) delete child;
    for (qsizetype index = 0; index < names.size(); ++index) {
        auto* patch = addNode(patchFolder, names.at(index),
                              QStringLiteral("boundaryPatch:%1").arg(index),
                              engineeringTreeIcon(QStringLiteral("boundaryPatch:")));
        patch->setToolTip(0, QStringLiteral("Boundary patch: %1").arg(names.at(index)));
    }
    patchFolder->setExpanded(true);
}
