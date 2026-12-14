#include "app/main_window.h"

#include "core/app_info.h"
#include "core/workspace_assets.h"
#include "core/project_simulation_setup.h"
#include "ui/project_dialog.h"
#include "ui/lid_driven_cavity_dialog.h"
#include "ui/three_d_case_generator_dialog.h"
#include "ui/physics_setup_dialog.h"
#include "ui/solution_controls_dialog.h"
#include "ui/control_dict_dialog.h"
#include "ui/openfoam_dictionary_dialog.h"
#include "ui/openfoam_case_browser_dialog.h"
#include "ui/engineering_model_setup_dialog.h"
#include "physics/engineering_model_setup.h"
#include "ui/gmsh_meshing_dialog.h"
#include "ui/ship_mesher_dialog.h"
#include "mesh/gmsh_meshing.h"
#include "backends/openfoam/case_scaffold_generator.h"
#include "backends/openfoam/lid_driven_cavity_case_generator.h"
#include "backends/openfoam/three_d_case_generator.h"
#include "backends/openfoam/vof_case_generator.h"
#include "backends/openfoam/eulerian_case_generator.h"
#include "backends/openfoam/case_generation_workflow.h"
#include "physics/multiphase_model.h"
#include "backends/openfoam/two_d_mesh_extruder.h"
#include "backends/openfoam/post_processing.h"
#include "backends/openfoam/physics_configuration.h"
#include "backends/openfoam/solver_execution.h"
#include "backends/openfoam/wsl_utils.h"
#include "backends/openfoam/solver_monitoring.h"
#include "backends/openfoam/visualization_case.h"
#include "ui/openfoam_panel.h"
#include "ui/preferences_dialog.h"
#include "ui/properties_panel.h"
#include "ui/simulation_tree_widget.h"
#include "ui/solver_monitoring_widgets.h"
#include "ui/viewport_placeholder.h"
#include "ui/results_viewport.h"
#include "ui/post_processing_widgets.h"

#include <limits>
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QGroupBox>
#include <QApplication>
#include <QScreen>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QEventLoop>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QDockWidget>
#include <QFont>
#include <QLabel>
#include <QKeySequence>
#include <QInputDialog>
#include <QProcess>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QPointer>
#include <QMetaObject>
#include <QRunnable>
#include <QThreadPool>
#include <QThread>
#include <QPushButton>
#include <QPalette>
#include <QRegularExpression>
#include <QSettings>
#include <QSet>
#include <QSignalBlocker>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProgressDialog>
#include <QStatusBar>
#include <QStandardPaths>
#include <QStyle>
#include <QTextCursor>
#include <QToolBar>

#include <array>
#include <cmath>
#include <sstream>
#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QTimer>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QLineEdit>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <chrono>
#include <optional>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {

QString appString(std::string_view value)
{
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

std::filesystem::path fileSystemPath(const QString& value)
{
    const QByteArray utf8 = value.toUtf8();
    return std::filesystem::u8path(utf8.constData(), utf8.constData() + utf8.size());
}

QString pathString(const std::filesystem::path& value)
{
    const std::string utf8 = value.u8string();
    return QString::fromUtf8(utf8.data(), static_cast<qsizetype>(utf8.size()));
}

// A meshing workspace is a source-specific preprocessing artifact, not a
// generated solver case. It may contain blockMeshDict/snappyHexMeshDict and a
// minimal utility controlDict, but it must never route Physics into the
// post-generation native-dictionary editor.
bool isMeshPreparationWorkspace(const QString& path)
{
    if (path.trimmed().isEmpty() || !QFileInfo(path).isDir()) return false;
    return QFileInfo(QDir(path).filePath(QStringLiteral(".cfdworkbench-mesh-workspace"))).isFile();
}

// Recognize native OpenFOAM roots without assuming that every such root is a
// completed solver case. Mesh preparation and generated simulation cases share
// OpenFOAM's folder conventions, so their project roles are distinguished by
// explicit Workbench markers rather than by the presence of controlDict alone.
bool isOpenFoamCaseRoot(const QString& path)
{
    if (path.trimmed().isEmpty() || !QFileInfo(path).isDir()) return false;
    const QDir root(path);
    return QFileInfo(root.filePath(QStringLiteral("constant/polyMesh/boundary"))).isFile()
        || QFileInfo(root.filePath(QStringLiteral("system/blockMeshDict"))).isFile()
        || QFileInfo(root.filePath(QStringLiteral("system/controlDict"))).isFile()
        || QFileInfo(root.filePath(QStringLiteral(".cfdworkbench-scaffold"))).isFile()
        || QFileInfo(root.filePath(QStringLiteral(".cfdworkbench-mesh-workspace"))).isFile()
        || QFileInfo(root.filePath(QStringLiteral(".cfdworkbench-vof-generated"))).isFile()
        || QFileInfo(root.filePath(QStringLiteral(".cfdworkbench-eulerian-generated"))).isFile();
}

// Only a fully generated simulation case should route structured Physics and
// Solution commands to native case files. Legacy blank scaffolds and the new
// explicit mesh-preparation workspaces remain in project-configuration mode.
bool isGeneratedOpenFoamCaseRoot(const QString& path)
{
    if (!isOpenFoamCaseRoot(path) || isMeshPreparationWorkspace(path)) return false;
    const QDir root(path);
    // Explicit Workbench generator markers are authoritative. For external
    // native cases without a Workbench marker, require the usual solution
    // dictionaries and at least one initial field before treating the folder
    // as a completed simulation case. A directory containing only polyMesh
    // is a prepared mesh source, not a solver case.
    for (const auto& marker : {QStringLiteral(".cfdworkbench-generated"),
                               QStringLiteral(".cfdworkbench-vof-generated"),
                               QStringLiteral(".cfdworkbench-eulerian-generated")}) {
        if (QFileInfo(root.filePath(marker)).isFile()) return true;
    }
    if (QFileInfo(root.filePath(QStringLiteral(".cfdworkbench-scaffold"))).isFile()) return false;
    const bool hasSimulationDictionaries =
        QFileInfo(root.filePath(QStringLiteral("system/controlDict"))).isFile()
        && QFileInfo(root.filePath(QStringLiteral("system/fvSchemes"))).isFile()
        && QFileInfo(root.filePath(QStringLiteral("system/fvSolution"))).isFile();
    const QDir initialFields(root.filePath(QStringLiteral("0")));
    const bool hasInitialFields = initialFields.exists()
        && !initialFields.entryList(QDir::Files | QDir::NoDotAndDotDot).isEmpty();
    return hasSimulationDictionaries && hasInitialFields;
}

// The selected physics model is a project setting, but its detailed phase
// configuration is model-specific. Keep VOF and Eulerian setups independently
// so changing the selector never destroys the settings for the other model.
std::string serializedMultiphaseSetupForModel(
    const cfdworkbench::core::ProjectMetadata& metadata,
    cfdworkbench::physics::PhysicsModelKind model)
{
    const std::string& specific = model == cfdworkbench::physics::PhysicsModelKind::VOF
        ? metadata.vof_model_setup : metadata.eulerian_model_setup;
    if (!specific.empty()) return specific;

    // Backward compatibility: old v1 projects stored only the currently
    // selected model in multiphase_model_setup. Use it only when its embedded
    // model tag matches the request; never reinterpret VOF data as Eulerian.
    if (!metadata.multiphase_model_setup.empty()) {
        try {
            const auto legacy = cfdworkbench::physics::deserializeMultiphaseModelConfiguration(
                metadata.multiphase_model_setup);
            if (legacy.model == model) return metadata.multiphase_model_setup;
        } catch (...) {
            // Invalid legacy data is reported by configuration validation,
            // not silently assigned to a different physics model.
        }
    }
    return {};
}

void storeMultiphaseSetupForModel(
    cfdworkbench::core::ProjectMetadata& metadata,
    const cfdworkbench::physics::MultiphaseModelConfiguration& setup)
{
    const auto serialized = cfdworkbench::physics::serializeMultiphaseModelConfiguration(setup);
    if (setup.model == cfdworkbench::physics::PhysicsModelKind::VOF)
        metadata.vof_model_setup = serialized;
    else if (setup.model == cfdworkbench::physics::PhysicsModelKind::Eulerian)
        metadata.eulerian_model_setup = serialized;
    // Retain a compatibility mirror for older v1 project readers.
    metadata.multiphase_model_setup = serialized;
}

QString probeShipMesherPython(const QString& program, const QStringList& prefixArguments)
{
    if (program.isEmpty()) return {};
    QProcess process;
    QStringList arguments = prefixArguments;
    arguments << QStringLiteral("-c")
              << QStringLiteral("import struct,sys; print(f'{sys.version_info.major}.{sys.version_info.minor}'); print(struct.calcsize('P')); print(sys.executable)");
    process.start(program, arguments);
    if (!process.waitForStarted(5000) || !process.waitForFinished(10000)
        || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        if (process.state() != QProcess::NotRunning) process.kill();
        return {};
    }
    const QStringList lines = QString::fromLocal8Bit(process.readAllStandardOutput())
        .split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
    if (lines.size() < 3) return {};
    const QString version = lines[0].trimmed();
    const bool supportedVersion = version == QStringLiteral("3.10")
        || version == QStringLiteral("3.11") || version == QStringLiteral("3.12")
        || version == QStringLiteral("3.13");
    if (!supportedVersion || lines[1].trimmed() != QStringLiteral("8")) return {};
    const QString executable = lines[2].trimmed();
    const QFileInfo executableInfo(executable);
    return executableInfo.isFile() ? executableInfo.absoluteFilePath() : QString{};
}

QString discoverShipMesherPython()
{
#ifdef Q_OS_WIN
    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    if (!localAppData.isEmpty()) {
        const QString managedPython = QDir(localAppData).filePath(
            QStringLiteral("CFDWorkbench/ShipMesher/venv/Scripts/python.exe"));
        const QString validatedManaged = probeShipMesherPython(managedPython, {});
        if (!validatedManaged.isEmpty()) return validatedManaged;
    }

    // Prefer the user's installed Python 3.13: CadQuery 2.8.0 and OCP 7.9.3.1
    // have CPython 3.13 Windows x64 wheels. The requirements file selects
    // CadQuery 2.6.1 automatically for Python 3.10, where 2.8 is not supported.
    const QString launcher = QStandardPaths::findExecutable(QStringLiteral("py"));
    if (!launcher.isEmpty()) {
        for (const QString& version : {QStringLiteral("3.13"), QStringLiteral("3.12"),
                                       QStringLiteral("3.11"), QStringLiteral("3.10")}) {
            const QString discovered = probeShipMesherPython(
                launcher, {QStringLiteral("-") + version});
            if (!discovered.isEmpty()) return discovered;
        }
    }
#endif

    for (const QString& name : {QStringLiteral("python3.13"), QStringLiteral("python3.12"),
                                QStringLiteral("python3.11"), QStringLiteral("python3.10"),
                                QStringLiteral("python")}) {
        const QString candidate = QStandardPaths::findExecutable(name);
        const QString discovered = probeShipMesherPython(candidate, {});
        if (!discovered.isEmpty()) return discovered;
    }
    return {};
}

QString validateShipMesherPython(const QString& executable)
{
    static const QString probe = QStringLiteral(
        "import sys, struct\n"
        "if sys.version_info[:2] not in ((3, 10), (3, 11), (3, 12), (3, 13)):\n"
        "    raise SystemExit('ShipMesher requires 64-bit CPython 3.10, 3.11, 3.12 or 3.13; found ' + sys.version.split()[0])\n"
        "if struct.calcsize('P') != 8:\n"
        "    raise SystemExit('ShipMesher requires 64-bit Python.')\n"
        "try:\n"
        "    import cadquery as cq\n"
        "    import numpy\n"
        "    import trimesh\n"
        "    from pyparsing import DelimitedList\n"
        "except Exception as exc:\n"
        "    raise SystemExit(type(exc).__name__ + ': ' + str(exc))\n"
        "print('ShipMesher Python dependencies OK')\n");

    QProcess process;
    process.start(executable, {QStringLiteral("-c"), probe});
    if (!process.waitForStarted(5000))
        return QStringLiteral("Could not start Python: %1").arg(process.errorString());
    if (!process.waitForFinished(60000)) {
        process.kill();
        process.waitForFinished(5000);
        return QStringLiteral("Python dependency validation timed out after 60 seconds.");
    }
    const QString standardOutput = QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
    const QString standardError = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        QString detail = standardError;
        if (!standardOutput.isEmpty()) detail += (detail.isEmpty() ? QString{} : QStringLiteral("\n")) + standardOutput;
        if (detail.isEmpty()) detail = QStringLiteral("Python exited with code %1.").arg(process.exitCode());
        return detail;
    }
    return {};
}

QString lightThemeStyleSheet()
{
    return QString::fromUtf8(R"(
        QMainWindow, QDialog { background: #f3f6fa; }
        QWidget { color: #253447; }
        QMenuBar { background: #f8fafc; color: #253447; border-bottom: 1px solid #dbe3ec; }
        QMenuBar::item { padding: 6px 10px; background: transparent; }
        QMenuBar::item:selected { background: #e7eef6; }
        QMenu { background: #ffffff; color: #253447; border: 1px solid #d5dee8; padding: 5px; }
        QMenu::item { padding: 6px 28px 6px 24px; }
        QMenu::item:selected { background: #eaf2fa; color: #123a5a; }
        QToolBar { background: #f8fafc; border: none; border-bottom: 1px solid #dbe3ec; spacing: 5px; padding: 5px; }
        QToolButton { color: #26384b; padding: 6px 8px; border-radius: 5px; }
        QToolButton:hover { background: #e7eef6; }
        QDockWidget { color: #293b4f; font-weight: 600; }
        QDockWidget::title { background: #e9eff5; padding: 7px 9px; border-bottom: 1px solid #d4dee8; }
        QTreeWidget, QTableWidget, QPlainTextEdit, QComboBox, QLineEdit {
            background: #ffffff; color: #253447; border: 1px solid #d4dee8; border-radius: 3px;
            selection-background-color: #d9eafa; selection-color: #183b5a;
        }
        QTreeWidget { alternate-background-color: #f7f9fc; padding: 4px; }
        QHeaderView::section { background: #edf2f7; color: #4c6073; border: none; padding: 6px; }
        QTabBar::tab { background: #e9eff5; color: #526579; padding: 7px 13px; border: 1px solid #d4dee8; }
        QTabBar::tab:selected { background: #ffffff; color: #1c4d75; border-bottom-color: #ffffff; }
        QStatusBar { background: #e9eff5; color: #53677b; border-top: 1px solid #d4dee8; }
        QPushButton { background: #edf2f7; color: #26384b; border: 1px solid #d0dbe6; border-radius: 4px; padding: 6px 12px; }
        QPushButton:hover { background: #e0eaf4; }
        QLabel[role="panelHeading"] { color: #23374b; font-size: 14px; font-weight: 650; }
        QLabel[role="mutedText"] { color: #6e8194; }
    )");
}

QString darkThemeStyleSheet()
{
    return QString::fromUtf8(R"(
        QMainWindow, QDialog { background: #191919; color: #e6e6e6; }
        QWidget { color: #dedede; }
        QMenuBar { background: #222222; color: #e2e2e2; border-bottom: 1px solid #3a3a3a; }
        QMenuBar::item { padding: 6px 10px; background: transparent; }
        QMenuBar::item:selected { background: #3a3a3a; }
        QMenu { background: #252525; color: #e2e2e2; border: 1px solid #484848; padding: 5px; }
        QMenu::item { padding: 6px 28px 6px 24px; }
        QMenu::item:selected { background: #454545; }
        QToolBar { background: #222222; border: none; border-bottom: 1px solid #3a3a3a; spacing: 5px; padding: 5px; }
        QToolButton { color: #e2e2e2; padding: 6px 8px; border-radius: 5px; }
        QToolButton:hover { background: #3a3a3a; }
        QDockWidget { color: #e6e6e6; font-weight: 600; }
        QDockWidget::title { background: #292929; padding: 7px 9px; border-bottom: 1px solid #444444; }
        QTreeWidget, QTableWidget, QPlainTextEdit, QComboBox, QLineEdit {
            background: #1e1e1e; color: #dedede; border: 1px solid #444444; border-radius: 3px;
            selection-background-color: #555555; selection-color: #ffffff;
        }
        QTreeWidget { alternate-background-color: #242424; padding: 4px; }
        QHeaderView::section { background: #303030; color: #d0d0d0; border: none; padding: 6px; }
        QTabBar::tab { background: #292929; color: #c8c8c8; padding: 7px 13px; border: 1px solid #444444; }
        QTabBar::tab:selected { background: #1e1e1e; color: #f0f0f0; border-bottom-color: #1e1e1e; }
        QStatusBar { background: #222222; color: #c8c8c8; border-top: 1px solid #444444; }
        QPushButton { background: #303030; color: #e2e2e2; border: 1px solid #555555; border-radius: 4px; padding: 6px 12px; }
        QPushButton:hover { background: #414141; }
        QLabel[role="panelHeading"] { color: #eeeeee; font-size: 14px; font-weight: 650; }
        QLabel[role="mutedText"] { color: #aaaaaa; }
    )");
}

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    const QString appName = appString(cfdworkbench::core::application_name());
    const QString appVersion = appString(cfdworkbench::core::application_version());

    setObjectName(QStringLiteral("mainWindow"));
    setWindowTitle(QStringLiteral("%1 %2").arg(appName, appVersion));
    setWindowIcon(style()->standardIcon(QStyle::SP_ComputerIcon));
    resize(1500, 930);
    setMinimumSize(1080, 680);
    setDockNestingEnabled(true);
    setDockOptions(QMainWindow::AnimatedDocks
                   | QMainWindow::AllowNestedDocks
                   | QMainWindow::AllowTabbedDocks
                   | QMainWindow::GroupedDragging);

    createActions();
    createToolBar();
    createDockWidgets();
    createMenus();
    connectUi();

    m_autosaveTimer = new QTimer(this);
    m_autosaveTimer->setObjectName(QStringLiteral("projectAutosaveTimer"));
    m_autosaveTimer->setInterval(120000);
    connect(m_autosaveTimer, &QTimer::timeout, this, [this]() { autosaveActiveProject(); });
    m_autosaveTimer->start();

    QSettings applicationSettings;
    m_recentProjectFiles = applicationSettings.value(QStringLiteral("projects/recentFiles")).toStringList();
    m_gmshMeshingOptions.minimum_element_size = applicationSettings.value(QStringLiteral("meshing/gmsh/minimumElementSize"), 0.0).toDouble();
    m_gmshMeshingOptions.maximum_element_size = applicationSettings.value(QStringLiteral("meshing/gmsh/maximumElementSize"), 0.0).toDouble();
    m_gmshMeshingOptions.global_size_factor = applicationSettings.value(QStringLiteral("meshing/gmsh/globalSizeFactor"), 1.0).toDouble();
    m_gmshMeshingOptions.elements_per_2pi_curvature = applicationSettings.value(QStringLiteral("meshing/gmsh/elementsPer2PiCurvature"), 0.0).toDouble();
    m_gmshMeshingOptions.algorithm_3d = static_cast<cfdworkbench::mesh::GmshAlgorithm3D>(applicationSettings.value(QStringLiteral("meshing/gmsh/algorithm3D"), 1).toInt());
    m_gmshMeshingOptions.element_order = applicationSettings.value(QStringLiteral("meshing/gmsh/elementOrder"), 1).toInt();
    m_gmshMeshingOptions.optimize = applicationSettings.value(QStringLiteral("meshing/gmsh/optimize"), true).toBool();
    m_gmshMeshingOptions.inlet_outlet_axis = static_cast<cfdworkbench::mesh::GmshEndAxis>(applicationSettings.value(QStringLiteral("meshing/gmsh/inletOutletAxis"), 0).toInt());
    try { cfdworkbench::mesh::validateGmshMeshingOptions(m_gmshMeshingOptions); }
    catch (...) { m_gmshMeshingOptions = cfdworkbench::mesh::GmshMeshingOptions{}; }

    auto* statusMessage = new QLabel(QStringLiteral("Ready"), this);
    statusMessage->setObjectName(QStringLiteral("statusMessage"));
    statusBar()->addWidget(statusMessage, 1);

    m_backendStatusLabel = new QLabel(QStringLiteral("Backend: Not connected"), this);
    m_backendStatusLabel->setObjectName(QStringLiteral("backendStatus"));
    m_backendStatusLabel->setMargin(4);
    statusBar()->addPermanentWidget(m_backendStatusLabel);

    restoreWindowLayout();
    applyTheme(m_theme);
    updateRecentProjectsMenu();
    updateProjectUi();

    appendConsoleMessage(QStringLiteral("CFD Workbench %1 started.").arg(appVersion));
    appendConsoleMessage(QStringLiteral("Phase 3 WSL2 / OpenFOAM integration loaded. Use Tools > Detect WSL / OpenFOAM to inspect the backend."));
}

void MainWindow::createActions()
{
    auto* appStyle = style();
    auto* newProject = new QAction(appStyle->standardIcon(QStyle::SP_FileIcon),
                                   QStringLiteral("New Project"), this);
    newProject->setObjectName(QStringLiteral("actionNewProject"));
    newProject->setShortcut(QKeySequence::New);
    connect(newProject, &QAction::triggered, this, [this]() { createProject(); });

    auto* openProject = new QAction(appStyle->standardIcon(QStyle::SP_DialogOpenButton),
                                    QStringLiteral("Open Project"), this);
    openProject->setObjectName(QStringLiteral("actionOpenProject"));
    openProject->setShortcut(QKeySequence::Open);
    connect(openProject, &QAction::triggered, this, [this]() { this->openProject(); });

    m_saveProjectAction = new QAction(appStyle->standardIcon(QStyle::SP_DialogSaveButton),
                                      QStringLiteral("Save Project"), this);
    m_saveProjectAction->setObjectName(QStringLiteral("actionSaveProject"));
    m_saveProjectAction->setShortcut(QKeySequence::Save);
    m_saveProjectAction->setEnabled(false);
    connect(m_saveProjectAction, &QAction::triggered, this, [this]() { saveProject(); });

    m_generateCaseAction = new QAction(appStyle->standardIcon(QStyle::SP_DialogSaveButton),
                                       QStringLiteral("Generate OpenFOAM Case…"), this);
    m_generateCaseAction->setObjectName(QStringLiteral("actionGenerateOpenFoamCase"));
    m_generateCaseAction->setEnabled(false);
    connect(m_generateCaseAction, &QAction::triggered, this,
            [this]() { generateOpenFoamCase(); });

    auto* generateCavity = new QAction(QStringLiteral("Generate 2D Lid-Driven Cavity Case…"), this);
    generateCavity->setObjectName(QStringLiteral("actionGenerateLidDrivenCavityCase"));
    generateCavity->setEnabled(false);
    connect(generateCavity, &QAction::triggered, this,
            [this]() { generateLidDrivenCavityCase(); });

    auto* buildBlockMeshAction = new QAction(QStringLiteral("Run blockMesh…"), this);
    buildBlockMeshAction->setObjectName(QStringLiteral("actionBuildBlockMesh"));
    buildBlockMeshAction->setEnabled(false);
    connect(buildBlockMeshAction, &QAction::triggered, this,
            [this]() { buildBlockMesh(); });

    auto* surfaceFeatureExtractAction = new QAction(QStringLiteral("Run surfaceFeatureExtract…"), this);
    surfaceFeatureExtractAction->setObjectName(QStringLiteral("actionSurfaceFeatureExtract"));
    connect(surfaceFeatureExtractAction, &QAction::triggered, this, [this]() {
        runMeshUtility(QStringLiteral("surfaceFeatureExtract"), QStringLiteral("surfaceFeatureExtractDict"), {});
    });
    auto* snappyHexMeshAction = new QAction(QStringLiteral("Run snappyHexMesh…"), this);
    snappyHexMeshAction->setObjectName(QStringLiteral("actionSnappyHexMesh"));
    connect(snappyHexMeshAction, &QAction::triggered, this, [this]() {
        runMeshUtility(QStringLiteral("snappyHexMesh"), QStringLiteral("snappyHexMeshDict"), {});
    });
    auto* generateShipMesherAction = new QAction(QStringLiteral("Create CAD Mesh Workspace (ShipMesher — Beta)…"), this);
    generateShipMesherAction->setObjectName(QStringLiteral("actionGenerateShipMesherCase"));
    generateShipMesherAction->setToolTip(QStringLiteral("BETA: create a ship-specific CAD mesh-preparation workspace with blockMeshDict, hull STL and snappyHexMeshDict. This workflow is experimental, requires manual review of the generated mesh, and does not create a complete solver-ready CFD case."));
    generateShipMesherAction->setEnabled(false);
    connect(generateShipMesherAction, &QAction::triggered, this, [this]() { generateShipMesherCase(); });
    auto* extrudeMeshAction = new QAction(QStringLiteral("Run extrudeMesh…"), this);
    extrudeMeshAction->setObjectName(QStringLiteral("actionExtrudeMesh"));
    connect(extrudeMeshAction, &QAction::triggered, this, [this]() {
        runMeshUtility(QStringLiteral("extrudeMesh"), QStringLiteral("extrudeMeshDict"), {QStringLiteral("-overwrite")});
    });
    auto* topoSetAction = new QAction(QStringLiteral("Run topoSet…"), this);
    topoSetAction->setObjectName(QStringLiteral("actionTopoSet"));
    connect(topoSetAction, &QAction::triggered, this, [this]() {
        runMeshUtility(QStringLiteral("topoSet"), QStringLiteral("topoSetDict"), {});
    });
    auto* createPatchAction = new QAction(QStringLiteral("Run createPatch…"), this);
    createPatchAction->setObjectName(QStringLiteral("actionCreatePatch"));
    connect(createPatchAction, &QAction::triggered, this, [this]() {
        runMeshUtility(QStringLiteral("createPatch"), QStringLiteral("createPatchDict"), {QStringLiteral("-overwrite")});
    });

    auto* transformPointsAction = new QAction(QStringLiteral("Run transformPoints…"), this);
    transformPointsAction->setObjectName(QStringLiteral("actionTransformPoints"));
    connect(transformPointsAction, &QAction::triggered, this, [this]() {
        runMeshUtility(QStringLiteral("transformPoints"), QStringLiteral("transformPointsDict"), {});
    });

    auto* renumberMeshAction = new QAction(QStringLiteral("Run renumberMesh…"), this);
    renumberMeshAction->setObjectName(QStringLiteral("actionRenumberMesh"));
    connect(renumberMeshAction, &QAction::triggered, this, [this]() {
        runMeshUtility(QStringLiteral("renumberMesh"), QString(), {QStringLiteral("-overwrite")});
    });

    auto* sampleCavityAction = new QAction(QStringLiteral("Sample Cavity Centerlines…"), this);
    sampleCavityAction->setObjectName(QStringLiteral("actionSampleCavityCenterlines"));
    sampleCavityAction->setEnabled(false);
    connect(sampleCavityAction, &QAction::triggered, this,
            [this]() { sampleCavityCenterlines(); });

    m_projectPropertiesAction = new QAction(QStringLiteral("Project Properties..."), this);
    m_projectPropertiesAction->setObjectName(QStringLiteral("actionProjectProperties"));
    m_projectPropertiesAction->setEnabled(false);
    connect(m_projectPropertiesAction, &QAction::triggered, this,
            [this]() { editProjectProperties(); });

    auto* importGeometry = new QAction(appStyle->standardIcon(QStyle::SP_DirOpenIcon),
                                       QStringLiteral("Import Geometry…"), this);
    importGeometry->setObjectName(QStringLiteral("actionImportGeometry"));
    connect(importGeometry, &QAction::triggered, this, [this]() { this->importGeometry(); });

    auto* generateMesh = new QAction(appStyle->standardIcon(QStyle::SP_BrowserReload),
                                     QStringLiteral("Generate Gmsh Mesh…"), this);
    generateMesh->setObjectName(QStringLiteral("actionGenerateMesh"));
    connect(generateMesh, &QAction::triggered, this, [this]() { this->generateGmshMesh(); });
    auto* generateMeshBatch = new QAction(QStringLiteral("Generate Gmsh Mesh (Batch)…"), this);
    generateMeshBatch->setObjectName(QStringLiteral("actionGenerateMeshBatch"));
    connect(generateMeshBatch, &QAction::triggered, this, [this]() { this->generateGmshMeshBatch(); });
    auto* setup = new QAction(appStyle->standardIcon(QStyle::SP_FileDialogDetailedView),
                              QStringLiteral("Configure Physics…"), this);
    setup->setObjectName(QStringLiteral("actionSetup"));
    setup->setEnabled(false);
    connect(setup, &QAction::triggered, this, [this]() { configurePhysics(); });
    m_runSimulationAction = new QAction(appStyle->standardIcon(QStyle::SP_MediaPlay),
                                        QStringLiteral("Run Simulation…"), this);
    m_runSimulationAction->setObjectName(QStringLiteral("actionRunSimulation"));
    m_runSimulationAction->setEnabled(false);
    connect(m_runSimulationAction, &QAction::triggered, this, [this]() { runSimulation(); });
    m_stopSimulationAction = new QAction(appStyle->standardIcon(QStyle::SP_MediaStop),
                                         QStringLiteral("Stop Simulation"), this);
    m_stopSimulationAction->setObjectName(QStringLiteral("actionStopSimulation"));
    m_stopSimulationAction->setEnabled(false);
    connect(m_stopSimulationAction, &QAction::triggered, this, [this]() { stopSimulation(); });
    auto* results = new QAction(appStyle->standardIcon(QStyle::SP_DialogOpenButton),
                                QStringLiteral("Load OpenFOAM Results…"), this);
    results->setObjectName(QStringLiteral("actionResults"));
    connect(results, &QAction::triggered, this, [this]() { loadOpenFoamResults(); });
    auto* clearResults = new QAction(QStringLiteral("Clear Loaded Results"), this);
    clearResults->setObjectName(QStringLiteral("actionClearResults"));
    connect(clearResults, &QAction::triggered, this, [this]() { clearResultsView(); });

    auto* openMesh = new QAction(appStyle->standardIcon(QStyle::SP_DirOpenIcon),
                                 QStringLiteral("Import Gmsh Mesh…"), this);
    openMesh->setObjectName(QStringLiteral("actionImportMesh"));
    connect(openMesh, &QAction::triggered, this, [this]() { importGmshMesh(); });

    auto* openFoamMesh = new QAction(QStringLiteral("Import OpenFOAM polyMesh…"), this);
    openFoamMesh->setObjectName(QStringLiteral("actionImportOpenFoamMesh"));
    connect(openFoamMesh, &QAction::triggered, this, [this]() { importOpenFoamMesh(); });

    auto* convertMesh = new QAction(QStringLiteral("Convert Gmsh → OpenFOAM polyMesh…"), this);
    convertMesh->setObjectName(QStringLiteral("actionConvertGmshToOpenFoam"));
    connect(convertMesh, &QAction::triggered, this, [this]() { convertGmshToOpenFoam(); });

    auto* convertPlanarMesh = new QAction(QStringLiteral("Convert 2D Mesh to 3D Extruded Mesh…"), this);
    convertPlanarMesh->setObjectName(QStringLiteral("actionConvertPlanarMeshTo3D"));
    convertPlanarMesh->setToolTip(QStringLiteral("Perform the one-cell 2D-to-3D extrusion as a Mesh operation. Generate OpenFOAM Case consumes the saved converted mesh."));
    convertPlanarMesh->setEnabled(false);
    connect(convertPlanarMesh, &QAction::triggered, this, [this]() { convertPlanarMeshTo3D(); });

    auto* checkMesh = new QAction(QStringLiteral("Run OpenFOAM checkMesh…"), this);
    checkMesh->setObjectName(QStringLiteral("actionCheckOpenFoamMesh"));
    connect(checkMesh, &QAction::triggered, this, [this]() { checkOpenFoamMesh(); });

    auto* meshSettings = new QAction(QStringLiteral("Mesh Settings…"), this);
    meshSettings->setObjectName(QStringLiteral("actionMeshSettings"));
    connect(meshSettings, &QAction::triggered, this, [this]() { editMeshSettings(); });
    m_physicsSetupAction = new QAction(QStringLiteral("Momentum Transport (momentumTransport)…"), this);
    m_physicsSetupAction->setObjectName(QStringLiteral("actionPhysicsSetup"));
    m_physicsSetupAction->setEnabled(false);
    connect(m_physicsSetupAction, &QAction::triggered, this,
            [this]() { configurePhysics(QStringLiteral("models")); });
    auto* listVelocityBcAction = new QAction(QStringLiteral("List Foundation 14 U Boundary Conditions"), this);
    listVelocityBcAction->setObjectName(QStringLiteral("actionListVelocityBoundaryConditions"));
    connect(listVelocityBcAction, &QAction::triggered, this,
            [this]() { inspectBoundaryConditionCatalogue(true); });
    auto* listPressureBcAction = new QAction(QStringLiteral("List Foundation 14 p Boundary Conditions"), this);
    listPressureBcAction->setObjectName(QStringLiteral("actionListPressureBoundaryConditions"));
    connect(listPressureBcAction, &QAction::triggered, this,
            [this]() { inspectBoundaryConditionCatalogue(false); });
    auto* listNumericalSchemesAction = new QAction(QStringLiteral("Inspect Foundation 14 Numerical Scheme Registry"), this);
    listNumericalSchemesAction->setObjectName(QStringLiteral("actionListNumericalSchemeRegistry"));
    connect(listNumericalSchemesAction, &QAction::triggered, this,
            [this]() { inspectNumericalSchemeCatalogue(); });

    auto* materials = new QAction(QStringLiteral("Fluid Properties (physicalProperties)…"), this);
    materials->setObjectName(QStringLiteral("actionMaterials"));
    materials->setEnabled(false);
    connect(materials, &QAction::triggered, this, [this]() { configurePhysics(QStringLiteral("materials")); });

    auto* boundaryConditions = new QAction(QStringLiteral("Boundary Conditions…"), this);
    boundaryConditions->setObjectName(QStringLiteral("actionBoundaryConditions"));
    boundaryConditions->setEnabled(false);
    connect(boundaryConditions, &QAction::triggered, this, [this]() { configurePhysics(QStringLiteral("boundaries")); });

    auto* solverSettings = new QAction(QStringLiteral("fvSchemes…"), this);
    solverSettings->setObjectName(QStringLiteral("actionSolverSettings"));
    solverSettings->setEnabled(false);
    connect(solverSettings, &QAction::triggered, this, [this]() { configureNumericalSchemes(); });
    auto* solutionControls = new QAction(QStringLiteral("fvSolution…"), this);
    solutionControls->setObjectName(QStringLiteral("actionSolutionControls"));
    solutionControls->setEnabled(false);
    connect(solutionControls, &QAction::triggered, this, [this]() { configureSolutionControls(); });
    auto* projectSimulationSetup = new QAction(QStringLiteral("Project Simulation Setup…"), this);
    projectSimulationSetup->setObjectName(QStringLiteral("actionProjectSimulationSetup"));
    projectSimulationSetup->setEnabled(false);
    projectSimulationSetup->setToolTip(QStringLiteral("Configure and save Physics/Solution/Monitor intent before the OpenFOAM case is generated."));
    connect(projectSimulationSetup, &QAction::triggered, this, [this]() { configureProjectSimulationSetup(); });
    auto* runTimeControls = new QAction(QStringLiteral("controlDict…"), this);
    runTimeControls->setObjectName(QStringLiteral("actionRunTimeControls"));
    runTimeControls->setEnabled(false);
    connect(runTimeControls, &QAction::triggered, this, [this]() { configureRunTimeControls(); });
    auto* viewResults = new QAction(appStyle->standardIcon(QStyle::SP_FileDialogDetailedView),
                                    QStringLiteral("Show Results View"), this);
    viewResults->setObjectName(QStringLiteral("actionViewResults"));
    connect(viewResults, &QAction::triggered, this, [this]() { showResultsView(); });
    auto* openParaView = new QAction(appStyle->standardIcon(QStyle::SP_ComputerIcon),
                                     QStringLiteral("Open ParaView"), this);
    openParaView->setObjectName(QStringLiteral("actionOpenInParaView"));
    openParaView->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+V")));
    openParaView->setToolTip(QStringLiteral(
        "Open the active OpenFOAM case in ParaView using Foundation 14 paraFoam. "
        "Detect the WSL/OpenFOAM environment first."));
    connect(openParaView, &QAction::triggered, this, [this]() { openInParaView(); });

    Q_UNUSED(openFoamMesh);
    Q_UNUSED(convertMesh);
    Q_UNUSED(checkMesh);
    Q_UNUSED(meshSettings);
}

void MainWindow::createMenus()
{
    auto* fileMenu = menuBar()->addMenu(QStringLiteral("&File"));
    fileMenu->setObjectName(QStringLiteral("menuFile"));
    fileMenu->addAction(findChild<QAction*>(QStringLiteral("actionNewProject")));
    fileMenu->addAction(findChild<QAction*>(QStringLiteral("actionOpenProject")));
    fileMenu->addSeparator();
    fileMenu->addAction(findChild<QAction*>(QStringLiteral("actionSaveProject")));
    m_recentProjectsMenu = fileMenu->addMenu(QStringLiteral("Recent Projects"));
    m_recentProjectsMenu->setObjectName(QStringLiteral("menuRecentProjects"));
    updateRecentProjectsMenu();
    fileMenu->addAction(m_projectPropertiesAction);
    fileMenu->addSeparator();
    auto* exitAction = fileMenu->addAction(QStringLiteral("Exit"));
    exitAction->setObjectName(QStringLiteral("actionExit"));
    exitAction->setShortcut(QKeySequence::Quit);
    connect(exitAction, &QAction::triggered, this, [this]() { close(); });

    auto* editMenu = menuBar()->addMenu(QStringLiteral("&Edit"));
    editMenu->setObjectName(QStringLiteral("menuEdit"));
    auto* preferencesAction = editMenu->addAction(QStringLiteral("Preferences..."));
    preferencesAction->setObjectName(QStringLiteral("actionPreferences"));
    preferencesAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+,")));
    connect(preferencesAction, &QAction::triggered, this, [this]() { openPreferences(); });

    m_viewMenu = menuBar()->addMenu(QStringLiteral("&View"));
    m_viewMenu->setObjectName(QStringLiteral("menuView"));
    m_viewMenu->addAction(m_mainToolBar->toggleViewAction());
    m_viewMenu->addSeparator();
    auto* resetLayoutAction = m_viewMenu->addAction(QStringLiteral("Reset Window Layout"));
    resetLayoutAction->setObjectName(QStringLiteral("actionResetLayout"));
    connect(resetLayoutAction, &QAction::triggered, this, [this]() { resetWindowLayout(); });
    m_viewMenu->addSeparator();

    auto* geometryMenu = menuBar()->addMenu(QStringLiteral("&Geometry"));
    geometryMenu->setObjectName(QStringLiteral("menuGeometry"));
    geometryMenu->addAction(findChild<QAction*>(QStringLiteral("actionImportGeometry")));
    geometryMenu->addAction(findChild<QAction*>(QStringLiteral("actionGenerateMesh")));

    auto* meshMenu = menuBar()->addMenu(QStringLiteral("&Mesh"));
    meshMenu->setObjectName(QStringLiteral("menuMesh"));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionImportMesh")));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionImportOpenFoamMesh")));
    meshMenu->addSeparator();
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionGenerateMesh")));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionGenerateMeshBatch")));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionConvertGmshToOpenFoam")));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionConvertPlanarMeshTo3D")));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionBuildBlockMesh")));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionSurfaceFeatureExtract")));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionSnappyHexMesh")));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionGenerateShipMesherCase")));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionExtrudeMesh")));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionTopoSet")));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionCreatePatch")));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionTransformPoints")));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionRenumberMesh")));
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionCheckOpenFoamMesh")));
    meshMenu->addSeparator();
    meshMenu->addAction(findChild<QAction*>(QStringLiteral("actionMeshSettings")));

    auto* physicsMenu = menuBar()->addMenu(QStringLiteral("&Physics"));
    physicsMenu->setObjectName(QStringLiteral("menuPhysics"));
    physicsMenu->addAction(findChild<QAction*>(QStringLiteral("actionPhysicsSetup")));
    physicsMenu->addSeparator();
    physicsMenu->addAction(findChild<QAction*>(QStringLiteral("actionListVelocityBoundaryConditions")));
    physicsMenu->addAction(findChild<QAction*>(QStringLiteral("actionListPressureBoundaryConditions")));

    auto* materialsMenu = menuBar()->addMenu(QStringLiteral("&physicalProperties"));
    materialsMenu->setObjectName(QStringLiteral("menuMaterials"));
    materialsMenu->addAction(findChild<QAction*>(QStringLiteral("actionMaterials")));

    auto* boundaryMenu = menuBar()->addMenu(QStringLiteral("&Boundary Conditions"));
    boundaryMenu->setObjectName(QStringLiteral("menuBoundaryConditions"));
    boundaryMenu->addAction(findChild<QAction*>(QStringLiteral("actionBoundaryConditions")));

    auto* solutionMenu = menuBar()->addMenu(QStringLiteral("&Solution"));
    solutionMenu->setObjectName(QStringLiteral("menuSolution"));
    solutionMenu->addAction(findChild<QAction*>(QStringLiteral("actionSolverSettings")));
    solutionMenu->addAction(findChild<QAction*>(QStringLiteral("actionSolutionControls")));
    solutionMenu->addAction(findChild<QAction*>(QStringLiteral("actionProjectSimulationSetup")));
    solutionMenu->addAction(findChild<QAction*>(QStringLiteral("actionRunTimeControls")));
    solutionMenu->addAction(findChild<QAction*>(QStringLiteral("actionListNumericalSchemeRegistry")));
    solutionMenu->addAction(m_generateCaseAction);
    solutionMenu->addAction(findChild<QAction*>(QStringLiteral("actionGenerateLidDrivenCavityCase")));
    solutionMenu->addSeparator();
    solutionMenu->addAction(findChild<QAction*>(QStringLiteral("actionRunSimulation")));
    solutionMenu->addAction(findChild<QAction*>(QStringLiteral("actionStopSimulation")));

    auto* resultsMenu = menuBar()->addMenu(QStringLiteral("&Results"));
    resultsMenu->setObjectName(QStringLiteral("menuResults"));
    resultsMenu->addAction(findChild<QAction*>(QStringLiteral("actionResults")));
    resultsMenu->addSeparator();
    resultsMenu->addAction(findChild<QAction*>(QStringLiteral("actionOpenInParaView")));
    resultsMenu->addAction(findChild<QAction*>(QStringLiteral("actionViewResults")));
    resultsMenu->addAction(findChild<QAction*>(QStringLiteral("actionClearResults")));
    resultsMenu->addAction(findChild<QAction*>(QStringLiteral("actionSampleCavityCenterlines")));
    resultsMenu->addSeparator();
    auto* postProcessingAction = resultsMenu->addAction(QStringLiteral("Data Reports Workspace"));
    postProcessingAction->setObjectName(QStringLiteral("actionPostProcessingWorkspace"));
    postProcessingAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+P")));
    connect(postProcessingAction, &QAction::triggered, this, [this]() { showPostProcessing(); });
    auto* configureFlowRatesAction = resultsMenu->addAction(QStringLiteral("Configure Flow-Rate Reports…"));
    configureFlowRatesAction->setObjectName(QStringLiteral("actionConfigureFlowRates"));
    configureFlowRatesAction->setToolTip(QStringLiteral("Configure Foundation 14 flow-rate and mass-balance function objects; this does not open the monitor plot."));
    connect(configureFlowRatesAction, &QAction::triggered, this, [this]() {
        showPostProcessing();
        if (m_postProcessingWidget != nullptr) m_postProcessingWidget->openFlowRatesEditor();
    });

    auto* toolsMenu = menuBar()->addMenu(QStringLiteral("&Tools"));
    toolsMenu->setObjectName(QStringLiteral("menuTools"));
    toolsMenu->addAction(preferencesAction);
    toolsMenu->addSeparator();
    auto* detectBackendAction = toolsMenu->addAction(QStringLiteral("Detect WSL / OpenFOAM"));
    detectBackendAction->setObjectName(QStringLiteral("actionDetectOpenFoamBackend"));
    connect(detectBackendAction, &QAction::triggered, this, [this]() {
        if (auto* dock = findChild<QDockWidget*>(QStringLiteral("dockOpenFoamIntegration"))) {
            dock->show();
            dock->raise();
        }
        if (m_openFoamPanel != nullptr) {
            m_openFoamPanel->detectEnvironment();
        }
    });

    auto* helpMenu = menuBar()->addMenu(QStringLiteral("&Help"));
    helpMenu->setObjectName(QStringLiteral("menuHelp"));
    auto* aboutAction = helpMenu->addAction(QStringLiteral("About CFD Workbench"));
    aboutAction->setObjectName(QStringLiteral("actionAbout"));
    connect(aboutAction, &QAction::triggered, this, [this]() {
        QMessageBox::about(this,
                           QStringLiteral("About CFD Workbench"),
                           QStringLiteral("<b>CFD Workbench %1</b><br/>A Windows desktop CFD engineering environment.<br/><br/>"
                                          "Phase 5: Gmsh / OpenFOAM mesh import, patch inspection and viewport wireframe.<br/>"
                                          "Phase 6: Incompressible fluid properties, turbulence models and patch boundary setup.<br/>"
                                          "Phase 7: OpenFOAM solver launch, log streaming, run-state and safe stop/restart-from-latest controls.<br/>"
                                          "OpenFOAM is executed inside the existing Ubuntu WSL2 installation.")
                               .arg(appString(cfdworkbench::core::application_version())));
    });

    for (auto* dock : m_docks) {
        m_viewMenu->addAction(dock->toggleViewAction());
    }
}

void MainWindow::createToolBar()
{
    m_mainToolBar = addToolBar(QStringLiteral("Main Toolbar"));
    m_mainToolBar->setObjectName(QStringLiteral("topToolBar"));
    m_mainToolBar->setMovable(true);
    m_mainToolBar->setFloatable(true);
    m_mainToolBar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    m_mainToolBar->setIconSize(QSize(20, 20));

    const QStringList actionNames = {
        QStringLiteral("actionNewProject"),
        QStringLiteral("actionOpenProject"),
        QStringLiteral("actionSaveProject"),
        QStringLiteral("separator"),
        QStringLiteral("actionImportGeometry"),
        QStringLiteral("actionGenerateMesh"),
        QStringLiteral("actionSetup"),
        QStringLiteral("actionGenerateOpenFoamCase"),
        QStringLiteral("separator"),
        QStringLiteral("actionRunSimulation"),
        QStringLiteral("actionStopSimulation"),
        QStringLiteral("actionResults"),
        QStringLiteral("actionOpenInParaView")
    };

    for (const auto& name : actionNames) {
        if (name == QStringLiteral("separator")) {
            m_mainToolBar->addSeparator();
        } else {
            if (auto* action = findChild<QAction*>(name)) {
                m_mainToolBar->addAction(action);
            }
        }
    }
}

void MainWindow::createDockWidgets()
{
    m_simulationTree = new SimulationTreeWidget(this);
    auto* treeDock = createDock(QStringLiteral("Simulation Tree"),
                                QStringLiteral("dockSimulationTree"),
                                m_simulationTree,
                                Qt::LeftDockWidgetArea);

    m_propertiesPanel = new PropertiesPanel(this);
    auto* propertiesDock = createDock(QStringLiteral("Properties"),
                                      QStringLiteral("dockProperties"),
                                      m_propertiesPanel,
                                      Qt::RightDockWidgetArea);

    // The central tab bar is the only place where geometry, results and
    // engineering monitors are displayed. Several result tabs intentionally
    // share one ResultsViewport/VTK reader; switching tabs changes the view
    // mode and does not create another reader or discard the selected time.
    m_mainViewportTabs = new QTabWidget(this);
    m_mainViewportTabs->setObjectName(QStringLiteral("mainViewportTabs"));
    m_mainViewportTabs->setDocumentMode(true);
    m_mainViewportTabs->setMovable(false);
    m_mainViewportTabs->setUsesScrollButtons(true);
    m_mainViewportTabs->setElideMode(Qt::ElideRight);

    m_viewport = new ViewportPlaceholder(m_mainViewportTabs);
    m_viewport->setObjectName(QStringLiteral("viewportPlaceholder"));
    m_viewport->setProperty("workspaceKey", QStringLiteral("geometry"));
    m_mainViewportTabs->addTab(m_viewport, QStringLiteral("Geometry / Mesh"));

    const auto addResultPage = [this](const QString& key, const QString& title) {
        auto* page = new QWidget(m_mainViewportTabs);
        page->setObjectName(QStringLiteral("workspacePage_%1").arg(key));
        page->setProperty("workspaceKey", key);
        auto* layout = new QVBoxLayout(page);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        m_mainViewportTabs->addTab(page, title);
        return page;
    };

    m_resultsViewport = new ResultsViewport(this);
    // The shared ResultsViewport is reparented into the selected result tab by
    // attachResultsViewport(). Keep it hidden until then; otherwise it is an
    // unattached MainWindow child and appears as floating controls over the
    // Geometry workspace on a fresh launch.
    m_resultsViewport->hide();
    addResultPage(QStringLiteral("pressure"), QStringLiteral("Pressure"));
    addResultPage(QStringLiteral("phaseFraction"), QStringLiteral("Phase Fraction (VOF)"));
    addResultPage(QStringLiteral("velocity"), QStringLiteral("Velocity"));
    addResultPage(QStringLiteral("velocityComponents"), QStringLiteral("Velocity Components"));
    addResultPage(QStringLiteral("vectors"), QStringLiteral("Vectors (Beta)"));
    addResultPage(QStringLiteral("streamlines"), QStringLiteral("Streamlines (Beta)"));

    m_residualMonitorWidget = new ResidualMonitorWidget(m_mainViewportTabs);
    m_residualMonitorWidget->setProperty("workspaceKey", QStringLiteral("residuals"));
    m_mainViewportTabs->addTab(m_residualMonitorWidget, QStringLiteral("Residuals"));

    m_forceMonitorWidget = new ForceMonitorWidget(m_mainViewportTabs);
    m_forceMonitorWidget->setObjectName(QStringLiteral("forceMonitoringPanel"));
    m_forceMonitorWidget->setMetric(QStringLiteral("Cd"));
    m_forceMonitorWidget->setProperty("workspaceKey", QStringLiteral("drag"));
    m_mainViewportTabs->addTab(m_forceMonitorWidget, QStringLiteral("Drag"));

    m_liftMonitorWidget = new ForceMonitorWidget(m_mainViewportTabs);
    m_liftMonitorWidget->setObjectName(QStringLiteral("liftMonitoringPanel"));
    m_liftMonitorWidget->setMetric(QStringLiteral("Cl"));
    m_liftMonitorWidget->setProperty("workspaceKey", QStringLiteral("lift"));
    m_mainViewportTabs->addTab(m_liftMonitorWidget, QStringLiteral("Lift"));

    m_momentMonitorWidget = new ForceMonitorWidget(m_mainViewportTabs);
    m_momentMonitorWidget->setObjectName(QStringLiteral("momentMonitoringPanel"));
    m_momentMonitorWidget->setMetric(QStringLiteral("Cm"));
    m_momentMonitorWidget->setProperty("workspaceKey", QStringLiteral("moment"));
    m_mainViewportTabs->addTab(m_momentMonitorWidget, QStringLiteral("Moment (Cm)"));

    m_forceComponentsMonitorWidget = new ForceComponentsMonitorWidget(m_mainViewportTabs);
    m_forceComponentsMonitorWidget->setProperty("workspaceKey", QStringLiteral("forceComponents"));
    m_mainViewportTabs->addTab(m_forceComponentsMonitorWidget, QStringLiteral("Forces (N)"));

    m_massBalanceMonitorWidget = new MassBalanceMonitorWidget(m_mainViewportTabs);
    m_massBalanceMonitorWidget->setProperty("workspaceKey", QStringLiteral("massBalance"));
    m_mainViewportTabs->addTab(m_massBalanceMonitorWidget, QStringLiteral("Continuity"));

    m_flowRateMonitorWidget = new FlowRateMonitorWidget(m_mainViewportTabs);
    m_flowRateMonitorWidget->setProperty("workspaceKey", QStringLiteral("flowRates"));
    m_mainViewportTabs->addTab(m_flowRateMonitorWidget, QStringLiteral("Flow Rates"));

    m_courantMonitorWidget = new CourantMonitorWidget(m_mainViewportTabs);
    m_courantMonitorWidget->setProperty("workspaceKey", QStringLiteral("courantNumber"));
    m_mainViewportTabs->addTab(m_courantMonitorWidget, QStringLiteral("Courant Number"));

    m_openFoamPanel = new OpenFoamPanel(this);
    auto* openFoamDock = createDock(QStringLiteral("OpenFOAM Integration"),
                                    QStringLiteral("dockOpenFoamIntegration"),
                                    m_openFoamPanel,
                                    Qt::RightDockWidgetArea);
    tabifyDockWidget(propertiesDock, openFoamDock);

    m_postProcessingWidget = new PostProcessingWidget(m_resultsViewport, m_openFoamPanel, this);
    m_postProcessingWidget->setProperty("workspaceKey", QStringLiteral("dataReports"));
    m_mainViewportTabs->addTab(m_postProcessingWidget, QStringLiteral("Data Reports"));

    auto* animationPage = addResultPage(QStringLiteral("animation"), QStringLiteral("Animation"));
    if (m_postProcessingWidget->layout() != nullptr) {
        if (QWidget* playbackControls = m_postProcessingWidget->animationControlsWidget()) {
            m_postProcessingWidget->layout()->removeWidget(playbackControls);
            playbackControls->setParent(animationPage);
            if (auto* animationLayout = qobject_cast<QVBoxLayout*>(animationPage->layout())) {
                animationLayout->addWidget(playbackControls, 0);
            }
        }
    }
    setCentralWidget(m_mainViewportTabs);

    // Bottom workspace matches the user's layout sketch: Console and the
    // compact live Simulation Progress strip are visible together. All plots,
    // residuals and post-processing remain in the central tab bar.
    m_bottomPanel = new QWidget(this);
    m_bottomPanel->setObjectName(QStringLiteral("bottomConsoleProgressPanel"));
    auto* bottomLayout = new QVBoxLayout(m_bottomPanel);
    bottomLayout->setContentsMargins(4, 3, 4, 3);
    bottomLayout->setSpacing(2);

    m_simulationProgressWidget = new SimulationProgressWidget(m_bottomPanel);
    m_simulationProgressWidget->setMaximumHeight(52);
    bottomLayout->addWidget(m_simulationProgressWidget, 0);

    auto* consoleWidget = new QPlainTextEdit(m_bottomPanel);
    consoleWidget->setObjectName(QStringLiteral("consoleOutput"));
    consoleWidget->setReadOnly(true);
    consoleWidget->setMaximumBlockCount(10000);
    consoleWidget->setPlaceholderText(QStringLiteral("Workbench messages and OpenFOAM solver output will appear here."));
    m_console = consoleWidget;
    m_solverOutput = consoleWidget;
    bottomLayout->addWidget(consoleWidget, 1);

    auto* bottomDock = createDock(QStringLiteral("Console / Simulation Progress"),
                                  QStringLiteral("dockConsoleProgress"),
                                  m_bottomPanel,
                                  Qt::BottomDockWidgetArea);
    bottomDock->setMinimumHeight(145);
    bottomDock->setMaximumHeight(340);

    connect(m_mainViewportTabs, &QTabWidget::currentChanged, this,
            [this](int index) { activateWorkspaceTab(index); });

    connect(m_openFoamPanel, &OpenFoamPanel::logMessage, this,
            [this](const QString& message) { appendConsoleMessage(message); });
    connect(m_openFoamPanel, &OpenFoamPanel::backendStatusChanged, this,
            [this](const QString& message) {
                if (m_backendStatusLabel != nullptr) {
                    m_backendStatusLabel->setText(message.startsWith(QStringLiteral("Backend:"))
                        ? message : QStringLiteral("Backend: %1").arg(message));
                }
            });
    connect(m_openFoamPanel, &OpenFoamPanel::solverOutputReceived, this,
            [this](const QString& text, bool standardError) {
                if (m_solverOutput != nullptr) {
                    m_solverOutput->moveCursor(QTextCursor::End);
                    m_solverOutput->insertPlainText(standardError
                        ? QStringLiteral("[stderr] %1").arg(text) : text);
                    m_solverOutput->moveCursor(QTextCursor::End);
                }
                // Parse stdout only; interleaved stderr must never be combined
                // with an incomplete residual/time record.
                if (!standardError && !m_monitoringCaseDirectory.isEmpty()) {
                    const QByteArray utf8 = text.toUtf8();
                    m_solverLogMonitor.consumeLogText(
                        std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
                    updateMonitoringWidgets();
                }
            });
    connect(m_openFoamPanel, &OpenFoamPanel::solverTimeChanged, this,
            [this](double current, double start, double end, bool bounded) {
                if (m_simulationProgressWidget != nullptr) {
                    m_simulationProgressWidget->setTime(current, start, end, bounded);
                }
            });
    connect(m_openFoamPanel, &OpenFoamPanel::solverStateChanged, this,
            [this](const QString& state) {
                if (m_simulationProgressWidget != nullptr) m_simulationProgressWidget->setState(state);
                const bool active = state.contains(QStringLiteral("starting"), Qt::CaseInsensitive)
                    || state.contains(QStringLiteral("running"), Qt::CaseInsensitive);
                if (m_postProcessingWidget != nullptr) {
                    m_postProcessingWidget->setSolverRunning(active);
                }
                // Keep the Animation workspace accessible during a transient run.
                // Its shared ResultsViewport follows only complete, published OpenFOAM
                // snapshots, so it displays the last completed step while the next is
                // being calculated; playback controls themselves are paused by the
                // PostProcessingWidget until the solver exits.
                refreshTreePresentation();
                if (m_simulationTree != nullptr) updatePropertiesForItem(m_simulationTree->currentItem());
            });
    connect(m_openFoamPanel, &OpenFoamPanel::solverExecutionFinished, this,
            [this](int exitCode, bool normalExit, bool stoppedByUser) {
        if (m_monitoringTimer != nullptr) m_monitoringTimer->stop();
        if (m_liveResultsDiscoveryTimer != nullptr) m_liveResultsDiscoveryTimer->stop();
        ++m_liveResultsDiscoveryGeneration;
        m_liveResultsDiscoveryPending = false;
        if (m_postProcessingWidget != nullptr) m_postProcessingWidget->setSolverRunning(false);
        const bool succeeded = normalExit && exitCode == 0 && !stoppedByUser;
        if (m_resultsViewport != nullptr && ResultsViewport::vtkVisualizationAvailable()) {
            m_resultsViewport->setAutoRefresh(false);
            if (m_resultsViewport->hasOpenFoamCase()) {
                m_resultsViewport->refreshOpenFoamCase();
                m_finalLiveResultsDiscovery = false;
            } else if (!m_monitoringCaseDirectory.isEmpty()) {
                // Do one last background inspection after process exit. This
                // catches a time directory whose final field write completed
                // as foamRun was shutting down without scanning large cases on
                // the GUI thread.
                m_finalLiveResultsDiscovery = true;
                if (m_liveResultsDiscoveryTimer != nullptr) m_liveResultsDiscoveryTimer->start();
            } else {
                m_finalLiveResultsDiscovery = false;
            }
        } else {
            m_finalLiveResultsDiscovery = false;
        }
        // Preserve post-processing histories for successful, user-stopped and
        // failed runs alike; never discard the partial fields that were written.
        pollPostProcessingData(true);
        if (succeeded) {
            statusBar()->showMessage(QStringLiteral("OpenFOAM simulation completed successfully."), 10000);
        } else if (stoppedByUser) {
            statusBar()->showMessage(QStringLiteral("OpenFOAM simulation stopped by user. Partial results were retained."), 10000);
        } else {
            statusBar()->showMessage(QStringLiteral("OpenFOAM simulation FAILED (exit code %1). Staged dictionaries and failure details are retained under .cfdworkbench/failed-runs.").arg(exitCode), 15000);
            if (m_solverOutput != nullptr) {
                m_solverOutput->appendPlainText(QStringLiteral("\nCFD Workbench: solver failed; results were not marked complete. Inspect .cfdworkbench/failed-runs for the exact staged dictionaries."));
            }
        }
        refreshTreePresentation();
    });

    m_monitoringTimer = new QTimer(this);
    m_monitoringTimer->setObjectName(QStringLiteral("solverPostProcessingMonitorTimer"));
    m_monitoringTimer->setInterval(2000);
    connect(m_monitoringTimer, &QTimer::timeout, this, [this]() {
        pollPostProcessingData(false);
    });

    // Discover the first written result independently of the slower report
    // monitor. Once attached, ResultsViewport follows only real OpenFOAM time
    // directories and performs VTK reads off the GUI thread.
    m_liveResultsDiscoveryTimer = new QTimer(this);
    m_liveResultsDiscoveryTimer->setObjectName(QStringLiteral("liveResultsDiscoveryTimer"));
    m_liveResultsDiscoveryTimer->setInterval(m_resultsViewport != nullptr
        ? m_resultsViewport->autoRefreshInterval() : 1000);
    if (m_resultsViewport != nullptr) {
        connect(m_resultsViewport, &ResultsViewport::autoRefreshIntervalChanged, this,
                [this](int intervalMs) {
                    if (m_liveResultsDiscoveryTimer != nullptr)
                        m_liveResultsDiscoveryTimer->setInterval(intervalMs);
                });
    }
    connect(m_liveResultsDiscoveryTimer, &QTimer::timeout, this, [this]() {
        const bool solverActive = m_openFoamPanel != nullptr && m_openFoamPanel->solverRunning();
        const bool finalScan = m_finalLiveResultsDiscovery;
        if ((!solverActive && !finalScan) || m_resultsViewport == nullptr
            || !ResultsViewport::vtkVisualizationAvailable()
            || m_resultsViewport->hasOpenFoamCase() || m_monitoringCaseDirectory.isEmpty()) {
            if (m_resultsViewport != nullptr && m_resultsViewport->hasOpenFoamCase()
                && m_liveResultsDiscoveryTimer != nullptr)
                m_liveResultsDiscoveryTimer->stop();
            return;
        }
        if (m_liveResultsDiscoveryPending) return;
        m_liveResultsDiscoveryPending = true;
        const quint64 generation = m_liveResultsDiscoveryGeneration;
        const QString caseDirectory = m_monitoringCaseDirectory;
        const QPointer<MainWindow> guard(this);
        auto* task = QRunnable::create([guard, generation, caseDirectory, finalScan]() mutable {
            const auto inspection = cfdworkbench::openfoam::inspectVisualizationCase(
                fileSystemPath(caseDirectory));
            QCoreApplication* application = QCoreApplication::instance();
            if (application == nullptr) return;
            QMetaObject::invokeMethod(application,
                [guard, generation, caseDirectory, inspection, finalScan]() mutable {
                    if (!guard) return;
                    if (generation != guard->m_liveResultsDiscoveryGeneration
                        || caseDirectory != guard->m_monitoringCaseDirectory)
                        return;
                    guard->m_liveResultsDiscoveryPending = false;
                    const bool solverActiveNow = guard->m_openFoamPanel != nullptr
                        && guard->m_openFoamPanel->solverRunning();
                    const bool finalScanStillRequested = guard->m_finalLiveResultsDiscovery;
                    if ((!solverActiveNow && !finalScanStillRequested)
                        || guard->m_resultsViewport == nullptr
                        || guard->m_resultsViewport->hasOpenFoamCase())
                        return;

                    if (!inspection.valid || !inspection.info.complete_velocity_pressure_fields) {
                        if (finalScan && finalScanStillRequested) {
                            guard->m_finalLiveResultsDiscovery = false;
                            if (guard->m_liveResultsDiscoveryTimer != nullptr)
                                guard->m_liveResultsDiscoveryTimer->stop();
                            const QString reason = inspection.valid
                                ? QStringLiteral("No complete velocity/pressure result fields were written before the solver stopped.")
                                : QString::fromUtf8(inspection.error.c_str());
                            guard->appendConsoleMessage(QStringLiteral("Final live-result discovery: %1").arg(reason));
                        }
                        return;
                    }
                    QString error;
                    if (guard->m_resultsViewport->loadOpenFoamCase(caseDirectory, inspection.info, &error)) {
                        guard->m_resultsViewport->setAutoRefresh(solverActiveNow);
                        if (guard->m_liveResultsDiscoveryTimer != nullptr)
                            guard->m_liveResultsDiscoveryTimer->stop();
                        guard->m_finalLiveResultsDiscovery = false;
                        // Preserve the user's selected workspace. In particular,
                        // do not force the user out of Animation when first fields arrive.
                        // Live Results continues displaying the most recently completed time and following subsequent written times.
                        const QString currentWorkspace = guard->m_mainViewportTabs != nullptr
                            && guard->m_mainViewportTabs->currentWidget() != nullptr
                            ? guard->m_mainViewportTabs->currentWidget()->property("workspaceKey").toString()
                            : QString();
                        guard->setWorkspaceTab(currentWorkspace.isEmpty()
                            ? QStringLiteral("pressure") : currentWorkspace);
                        guard->appendConsoleMessage(finalScan
                            ? QStringLiteral("Final completed OpenFOAM result attached asynchronously after solver exit.")
                            : QStringLiteral("Live result reader attached at the first complete OpenFOAM write; discovery and VTK reads are running off the GUI thread."));
                    } else if (!error.isEmpty()) {
                        guard->appendConsoleMessage(QStringLiteral("Live result attachment will retry: %1").arg(error));
                        if (finalScan && finalScanStillRequested) {
                            guard->m_finalLiveResultsDiscovery = false;
                            if (guard->m_liveResultsDiscoveryTimer != nullptr)
                                guard->m_liveResultsDiscoveryTimer->stop();
                        }
                    }
                }, Qt::QueuedConnection);
        });
        QThreadPool::globalInstance()->start(task, QThread::LowPriority);
    });

    connect(m_openFoamPanel, &OpenFoamPanel::solverControlAvailabilityChanged, this,
            [this](bool ready, bool running) {
                const bool hasProject = m_activeProject.has_value();
                if (m_runSimulationAction != nullptr) m_runSimulationAction->setEnabled(ready && hasProject && !running);
                if (m_stopSimulationAction != nullptr) m_stopSimulationAction->setEnabled(running);
                if (auto* action = findChild<QAction*>(QStringLiteral("actionOpenInParaView")))
                    action->setEnabled(ready && !running);
            });

    // Default workspace exactly follows the supplied sketch. Properties and
    // OpenFOAM Integration remain available from View, but are not forced open.
    Q_UNUSED(treeDock);
    Q_UNUSED(propertiesDock);
    Q_UNUSED(bottomDock);
    openFoamDock->hide();
    propertiesDock->hide();
    activateWorkspaceTab(0);
}

void MainWindow::connectUi()
{
    if (m_simulationTree != nullptr) {
        m_simulationTree->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(m_simulationTree, &QTreeWidget::currentItemChanged,
                this, [this](QTreeWidgetItem* current, QTreeWidgetItem*) {
                    updatePropertiesForItem(current);
                });
        connect(m_simulationTree, &QTreeWidget::itemDoubleClicked, this,
                [this](QTreeWidgetItem* item, int) {
                    // Folder double-clicks are reserved for expand/collapse. Leaf
                    // double-clicks activate their supported engineering action.
                    if (item != nullptr && item->childCount() == 0) {
                        performSelectedTreeAction();
                    }
                });
        connect(m_simulationTree, &QWidget::customContextMenuRequested, this,
                [this](const QPoint& position) { showTreeContextMenu(position); });
    }
    if (m_propertiesPanel != nullptr && m_propertiesPanel->primaryActionButton() != nullptr) {
        connect(m_propertiesPanel->primaryActionButton(), &QPushButton::clicked, this,
                [this]() { performSelectedTreeAction(); });
    }
    connect(m_viewport, &ViewportPlaceholder::cadFaceSelected, this, [this](int faceId) {
        if (m_simulationTree == nullptr) return;
        if (faceId >= 0) {
            if (auto* item = m_simulationTree->findCadFaceItem(faceId)) {
                m_simulationTree->setCurrentItem(item);
                return;
            }
        }
        const auto items = m_simulationTree->findItems(QStringLiteral("Imported Geometry"),
            Qt::MatchExactly | Qt::MatchRecursive, 0);
        if (!items.isEmpty()) m_simulationTree->setCurrentItem(items.front());
    });
    connect(m_viewport, &ViewportPlaceholder::cadEdgeSelected, this, [this](int edgeId) {
        if (m_simulationTree == nullptr) return;
        if (edgeId >= 0) {
            if (auto* item = m_simulationTree->findCadEdgeItem(edgeId)) {
                m_simulationTree->setCurrentItem(item);
                return;
            }
        }
        const auto items = m_simulationTree->findItems(QStringLiteral("Imported Geometry"),
            Qt::MatchExactly | Qt::MatchRecursive, 0);
        if (!items.isEmpty()) m_simulationTree->setCurrentItem(items.front());
    });
    if (m_openFoamPanel != nullptr) {
        connect(m_openFoamPanel, &OpenFoamPanel::caseUtilityFinished, this,
            [this](const QString& caseDirectory, const QString& program, int exitCode, bool normalExit) {
                static const QSet<QString> meshWritingUtilities{
                    QStringLiteral("blockMesh"), QStringLiteral("snappyHexMesh"),
                    QStringLiteral("extrudeMesh"), QStringLiteral("createPatch"),
                    QStringLiteral("renumberMesh"), QStringLiteral("transformPoints")};
                if (!meshWritingUtilities.contains(program) || !normalExit || exitCode != 0) return;

                const QString polyMesh = QDir(caseDirectory).filePath(QStringLiteral("constant/polyMesh"));
                const QDir meshDirectory(polyMesh);
                const QStringList requiredFiles{
                    QStringLiteral("points"), QStringLiteral("faces"), QStringLiteral("owner"),
                    QStringLiteral("neighbour"), QStringLiteral("boundary")};
                for (const QString& fileName : requiredFiles) {
                    if (!QFileInfo(meshDirectory.filePath(fileName)).isFile()) {
                        appendConsoleMessage(QStringLiteral("%1 completed, but %2 is not yet a complete OpenFOAM polyMesh (missing %3). No viewport reload was attempted.")
                            .arg(program, polyMesh, fileName));
                        return;
                    }
                }
                appendConsoleMessage(QStringLiteral("%1 completed successfully. Automatically importing the updated constant/polyMesh into the CAD/mesh viewport…")
                    .arg(program));
                statusBar()->showMessage(QStringLiteral("Loading generated OpenFOAM mesh into viewport…"), 8000);
                importMeshFileAsync(polyMesh, true);
            });
        connect(m_openFoamPanel, &OpenFoamPanel::meshConversionFinished, this,
            [this](const QString& caseDirectory, int exitCode, bool normalExit,
                   const QString& checkMeshStatus, const QString& checkMeshSummary) {
                const auto clearPendingForCase = [this, &caseDirectory]() {
                    if (!m_pendingSolverRunCase.isEmpty()
                        && QDir::cleanPath(m_pendingSolverRunCase).compare(
                            QDir::cleanPath(caseDirectory), Qt::CaseInsensitive) == 0) {
                        m_pendingSolverRunCase.clear();
                    }
                };
                if (!normalExit || exitCode != 0
                    || checkMeshStatus == QStringLiteral("failed")
                    || checkMeshStatus == QStringLiteral("inconclusive")) {
                    clearPendingForCase();
                    appendConsoleMessage(QStringLiteral("M5 conversion/checkMesh was not accepted: %1. Review the complete OpenFOAM Integration output before continuing.")
                        .arg(checkMeshSummary));
                    QMessageBox::warning(this, QStringLiteral("OpenFOAM Mesh Check Not Accepted"),
                        QStringLiteral("The conversion or checkMesh operation failed, or its result could not be established.\n\n%1\n\nThe original Gmsh mesh has been preserved. Review the OpenFOAM Integration output before retrying.")
                            .arg(checkMeshSummary));
                    return;
                }
                if (!m_activeProject || m_activeProject->metadata.engineering_model.empty()) {
                    clearPendingForCase();
                    return;
                }
                try {
                    const auto model = cfdworkbench::physics::deserializeEngineeringModelConfiguration(
                        m_activeProject->metadata.engineering_model);
                    bool generatedFromPlanarMesh = m_currentMesh && m_currentMesh->topological_dimension == 2;
                    const QString modelMetadataPath = QDir(caseDirectory).filePath(QStringLiteral("system/cfdw-model.properties"));
                    QFile modelMetadata(modelMetadataPath);
                    if (modelMetadata.open(QIODevice::ReadOnly | QIODevice::Text)) {
                        const QString metadataText = QString::fromUtf8(modelMetadata.readAll());
                        generatedFromPlanarMesh = generatedFromPlanarMesh
                            || metadataText.contains(QStringLiteral("template=importedMesh2DExtruded"));
                    }
                    const auto issues = cfdworkbench::openfoam::ThreeDCaseGenerator::validateConvertedMesh(
                        fileSystemPath(caseDirectory), model, generatedFromPlanarMesh);
                    if (!issues.empty()) {
                        clearPendingForCase();
                        QString details;
                        for (const auto& issue : issues) {
                            if (!details.isEmpty()) details += QLatin1Char('\n');
                            details += QString::fromUtf8(issue.c_str());
                        }
                        appendConsoleMessage(QStringLiteral("Converted polyMesh did not satisfy the saved M4 physical-group contract: %1").arg(details));
                        QMessageBox::warning(this, QStringLiteral("Converted Mesh Validation Failed"),
                            QStringLiteral("The converted mesh does not match all configured patches/cell zones. Run the conversion again or correct the mesh/physical groups.\n\n%1").arg(details));
                        return;
                    }
                    if (checkMeshStatus == QStringLiteral("completed with warnings")) {
                        clearPendingForCase();
                        appendConsoleMessage(QStringLiteral("Converted polyMesh passed CFD Workbench patch-name, patch-type and physical cell-zone checks. checkMesh completed with quality warnings: %1")
                            .arg(checkMeshSummary));
                        QMessageBox::warning(this, QStringLiteral("Converted Mesh — Quality Warnings"),
                            QStringLiteral("Patch names/types and physical cell zones match the engineering model. However, checkMesh reported quality warnings:\n\n%1\n\nReview the full OpenFOAM output and resolve or explicitly assess each warning before solving.")
                                .arg(checkMeshSummary));
                        return;
                    }
                    appendConsoleMessage(QStringLiteral("Converted polyMesh passed CFD Workbench patch-name, patch-type and physical cell-zone checks. %1")
                        .arg(checkMeshSummary));

                    // When Run Calculation initiated this conversion, continue the
                    // exact requested solver operation only after conversion,
                    // checkMesh and the Workbench patch/cell-zone contract passed.
                    const bool resumeRequestedRun = !m_pendingSolverRunCase.isEmpty()
                        && QDir::cleanPath(m_pendingSolverRunCase).compare(
                            QDir::cleanPath(caseDirectory), Qt::CaseInsensitive) == 0;
                    const auto requestedMode = m_pendingSolverRunMode;
                    if (resumeRequestedRun) m_pendingSolverRunCase.clear();
                    if (resumeRequestedRun) {
                        appendConsoleMessage(QStringLiteral("Mesh conversion and checkMesh passed. Resuming the pending Run Calculation request."));
                        startSimulationForCase(caseDirectory, requestedMode);
                    } else {
                        QMessageBox::information(this, QStringLiteral("Converted Mesh Passed M5 Checks"),
                            QStringLiteral("All configured boundary patch names/types and physical volume cell zones were found. %1")
                                .arg(checkMeshSummary));
                    }
                } catch (const std::exception& error) {
                    clearPendingForCase();
                    appendConsoleMessage(QStringLiteral("Could not validate converted OpenFOAM mesh: %1").arg(QString::fromUtf8(error.what())));
                    QMessageBox::warning(this, QStringLiteral("Converted Mesh Validation Failed"),
                        QStringLiteral("The converted OpenFOAM mesh could not be validated. The solver was not started.\n\n%1")
                            .arg(QString::fromUtf8(error.what())));
                }
            });
    }
}

void MainWindow::raiseDock(const QString& objectName)
{
    if (auto* dock = findChild<QDockWidget*>(objectName)) {
        dock->show();
        dock->raise();
    }
}

void MainWindow::setWorkspaceTab(const QString& key)
{
    if (m_mainViewportTabs == nullptr) return;
    for (int index = 0; index < m_mainViewportTabs->count(); ++index) {
        QWidget* page = m_mainViewportTabs->widget(index);
        if (page != nullptr && page->property("workspaceKey").toString() == key) {
            m_mainViewportTabs->setCurrentIndex(index);
            activateWorkspaceTab(index);
            return;
        }
    }
}

void MainWindow::attachResultsViewport(QWidget* page, const QString& mode)
{
    if (page == nullptr || m_resultsViewport == nullptr) return;
    auto* layout = qobject_cast<QVBoxLayout*>(page->layout());
    if (layout == nullptr) return;
    QWidget* oldParent = m_resultsViewport->parentWidget();
    if (oldParent != page) {
        if (oldParent != nullptr && oldParent->layout() != nullptr) {
            oldParent->layout()->removeWidget(m_resultsViewport);
        }
        m_resultsViewport->setParent(page);
        layout->addWidget(m_resultsViewport);
    }
    m_resultsViewport->setWorkspaceMode(mode);
    m_resultsViewport->show();
}

void MainWindow::activateWorkspaceTab(int index)
{
    if (m_mainViewportTabs == nullptr || index < 0 || index >= m_mainViewportTabs->count()) return;
    QWidget* page = m_mainViewportTabs->widget(index);
    if (page == nullptr) return;
    const QString key = page->property("workspaceKey").toString();
    if (key == QStringLiteral("pressure") || key == QStringLiteral("phaseFraction")
        || key == QStringLiteral("velocity") || key == QStringLiteral("velocityComponents") || key == QStringLiteral("vectors")
        || key == QStringLiteral("streamlines")) {
        m_lastResultsViewMode = key;
        attachResultsViewport(page, key);
    } else if (key == QStringLiteral("animation")) {
        // Animation is the same central renderer at the same selected field/time,
        // with compact playback controls directly below it.
        attachResultsViewport(page, m_lastResultsViewMode);
        if (m_postProcessingWidget != nullptr && m_resultsViewport != nullptr
            && m_resultsViewport->hasOpenFoamCase()) {
            m_postProcessingWidget->setInitialCaseDirectory(m_monitoringCaseDirectory);
        }
    } else if (key == QStringLiteral("dataReports")) {
        if (m_postProcessingWidget != nullptr && !m_monitoringCaseDirectory.isEmpty()) {
            m_postProcessingWidget->setInitialCaseDirectory(m_monitoringCaseDirectory);
        }
    }
}

void MainWindow::performSelectedTreeAction()
{
    if (m_simulationTree == nullptr || m_simulationTree->currentItem() == nullptr) return;
    const QString key = m_simulationTree->currentItem()->data(0, Qt::UserRole).toString();
    auto trigger = [this](const QString& actionName) {
        if (auto* action = findChild<QAction*>(actionName)) {
            if (action->isEnabled()) action->trigger();
            else if (!action->toolTip().isEmpty()) statusBar()->showMessage(action->toolTip(), 6000);
            else statusBar()->showMessage(QStringLiteral("This workflow is unavailable until its prerequisites are configured."), 6000);
        }
    };

    if (key.startsWith(QStringLiteral("dictionary:"))) {
        openNativeOpenFoamDictionary(key.mid(QStringLiteral("dictionary:").size()));
    } else if (key == QStringLiteral("nativeDictionaryBrowser")
               || key == QStringLiteral("multiphaseNativeInputs")) {
        openNativeOpenFoamCaseBrowser();
    } else if (key == QStringLiteral("convert2DTo3DMesh")) {
        trigger(QStringLiteral("actionConvertPlanarMeshTo3D"));
    } else if (key == QStringLiteral("convertGmshToOpenFoam")) {
        trigger(QStringLiteral("actionConvertGmshToOpenFoam"));
    } else if (key == QStringLiteral("parallelProcessing")) {
        const QString selected = m_physicsConfigurationCase;
        if (!selected.isEmpty() && QFileInfo(QDir(selected).filePath(QStringLiteral("system/controlDict"))).isFile())
            openNativeOpenFoamDictionary(QStringLiteral("system/decomposeParDict"));
        else
            configureProjectSimulationSetup(4);
    } else if (key == QStringLiteral("project")) {
        trigger(m_activeProject ? QStringLiteral("actionProjectProperties") : QStringLiteral("actionNewProject"));
    } else if (key == QStringLiteral("geometry") || key == QStringLiteral("importedGeometry")
               || key == QStringLiteral("geometryParts")) {
        trigger(QStringLiteral("actionImportGeometry"));
    } else if (key == QStringLiteral("mesh")) {
        trigger(QStringLiteral("actionImportMesh"));
    } else if (key == QStringLiteral("meshSettings")) {
        trigger(QStringLiteral("actionMeshSettings"));
    } else if (key == QStringLiteral("gmshMeshing")) {
        trigger(QStringLiteral("actionGenerateMesh"));
    } else if (key == QStringLiteral("blockMesh")) {
        trigger(QStringLiteral("actionBuildBlockMesh"));
    } else if (key == QStringLiteral("snappyHexMesh")) {
        trigger(QStringLiteral("actionSnappyHexMesh"));
    } else if (key == QStringLiteral("surfaceFeatureExtract")) {
        trigger(QStringLiteral("actionSurfaceFeatureExtract"));
    } else if (key == QStringLiteral("meshStatistics") || key == QStringLiteral("checkMesh")) {
        trigger(QStringLiteral("actionCheckOpenFoamMesh"));
    } else if (key == QStringLiteral("physics")) {
        statusBar()->showMessage(QStringLiteral("Physics is a folder. Select momentumTransport, physicalProperties, Cell Zones or Boundary Conditions."), 5000);
    } else if (key == QStringLiteral("fluidModels")) {
        configurePhysics(QStringLiteral("models"));
    } else if (key == QStringLiteral("materials")) {
        configurePhysics(QStringLiteral("materials"));
    } else if (key == QStringLiteral("cellZones")) {
        configurePhysics(QStringLiteral("cellZones"));
    } else if (key == QStringLiteral("boundaryConditions")) {
        configurePhysics(QStringLiteral("boundaries"));
    } else if (key == QStringLiteral("referenceValues") || key == QStringLiteral("monitorManager")) {
        // One project-first monitor manager is used both before and after case generation.
        // After case generation, Apply/Save also synchronizes its function objects to the active case.
        configureProjectSimulationSetup(3);
    } else if (key == QStringLiteral("functionObjects")) {
        configureProjectSimulationSetup(3);
    } else if (key.startsWith(QStringLiteral("nativeCaseDirectory:"))) {
        const QString requested = key.mid(QStringLiteral("nativeCaseDirectory:").size());
        const QString relative = requested == QStringLiteral("timeDirectories") ? QString() : requested;
        openNativeOpenFoamCaseBrowser(relative);
    } else if (key == QStringLiteral("reportDefinitions")) {
        if (!m_monitoringCaseDirectory.isEmpty() && m_postProcessingWidget != nullptr) {
            showPostProcessing();
            m_postProcessingWidget->openReportDefinitionsEditor();
        } else {
            configureProjectSimulationSetup(3);
        }
    } else if (key == QStringLiteral("pressureDrop")) {
        configureProjectSimulationSetup(3);
    } else if (key == QStringLiteral("flowRates")) {
        setWorkspaceTab(QStringLiteral("flowRates"));
    } else if (key == QStringLiteral("courantNumber")) {
        setWorkspaceTab(QStringLiteral("courantNumber"));
    } else if (key == QStringLiteral("drag") || key == QStringLiteral("forceCoefficients")) {
        setWorkspaceTab(QStringLiteral("drag"));
    } else if (key == QStringLiteral("lift")) {
        setWorkspaceTab(QStringLiteral("lift"));
    } else if (key == QStringLiteral("moment")) {
        setWorkspaceTab(QStringLiteral("moment"));
    } else if (key == QStringLiteral("forceComponents")) {
        setWorkspaceTab(QStringLiteral("forceComponents"));
    } else if (key == QStringLiteral("generateCase")) {
        trigger(QStringLiteral("actionGenerateOpenFoamCase"));
    } else if (key == QStringLiteral("numericalSchemes")) {
        configureNumericalSchemes();
    } else if (key == QStringLiteral("solutionControls")) {
        configureSolutionControls();
    } else if (key == QStringLiteral("runTimeControls")) {
        configureRunTimeControls();
    } else if (key == QStringLiteral("initialization")) {
        configurePhysics(QStringLiteral("initialization"));
    } else if (key == QStringLiteral("runCalculation")) {
        if (m_openFoamPanel != nullptr && m_openFoamPanel->solverRunning()) trigger(QStringLiteral("actionStopSimulation"));
        else trigger(QStringLiteral("actionRunSimulation"));
    } else if (key == QStringLiteral("results")) {
        trigger(QStringLiteral("actionViewResults"));
    } else if (key == QStringLiteral("openInParaView")) {
        trigger(QStringLiteral("actionOpenInParaView"));
    } else if (key == QStringLiteral("pressure") || key == QStringLiteral("velocity")
               || key == QStringLiteral("velocityComponents") || key == QStringLiteral("vectors")
               || key == QStringLiteral("streamlines") || key == QStringLiteral("residuals")
               || key == QStringLiteral("massBalance") || key == QStringLiteral("flowRates")
               || key == QStringLiteral("courantNumber") || key == QStringLiteral("forceComponents")) {
        setWorkspaceTab(key);
    } else if (key == QStringLiteral("animations")) {
        showAnimationWorkspace(); // Opens the shared result viewport with playback controls.
    }
}

void MainWindow::showTreeContextMenu(const QPoint& position)
{
    if (m_simulationTree == nullptr) return;
    auto* item = m_simulationTree->itemAt(position);
    if (item == nullptr) return;
    m_simulationTree->setCurrentItem(item);
    const QString key = item->data(0, Qt::UserRole).toString();
    QMenu menu(this);
    auto add = [this, &menu](const QString& name) { if (auto* action = findChild<QAction*>(name)) menu.addAction(action); };
    auto addDock = [this, &menu](const QString& name) { if (auto* dock = findChild<QDockWidget*>(name)) menu.addAction(dock->toggleViewAction()); };
    if (key == QStringLiteral("project")) {
        add(QStringLiteral("actionNewProject")); add(QStringLiteral("actionOpenProject")); add(QStringLiteral("actionSaveProject"));
        menu.addSeparator(); add(QStringLiteral("actionProjectProperties"));
    } else if (key == QStringLiteral("geometry") || key == QStringLiteral("importedGeometry") || key == QStringLiteral("geometryParts")) {
        add(QStringLiteral("actionImportGeometry")); add(QStringLiteral("actionGenerateMesh"));
    } else if (key == QStringLiteral("mesh")) {
        add(QStringLiteral("actionImportMesh")); add(QStringLiteral("actionImportOpenFoamMesh"));
        add(QStringLiteral("actionConvertPlanarMeshTo3D"));
        add(QStringLiteral("actionGenerateShipMesherCase"));
        add(QStringLiteral("actionGenerateOpenFoamCase"));
    } else if (key == QStringLiteral("convert2DTo3DMesh")) {
        add(QStringLiteral("actionConvertPlanarMeshTo3D"));
    } else if (key == QStringLiteral("nativeDictionaryBrowser")) {
        auto* browseNative = menu.addAction(QStringLiteral("Browse / Create Native Case Files…"));
        connect(browseNative, &QAction::triggered, this, [this]() { openNativeOpenFoamCaseBrowser(); });
    } else if (key == QStringLiteral("parallelProcessing")) {
        auto* editParallel = menu.addAction(QStringLiteral("Edit system/decomposeParDict…"));
        connect(editParallel, &QAction::triggered, this, [this]() {
            if (!m_physicsConfigurationCase.isEmpty()
                && QFileInfo(QDir(m_physicsConfigurationCase).filePath(QStringLiteral("system/controlDict"))).isFile())
                openNativeOpenFoamDictionary(QStringLiteral("system/decomposeParDict"));
            else
                configureProjectSimulationSetup(4);
        });
    } else if (key == QStringLiteral("meshSettings")) {
        add(QStringLiteral("actionMeshSettings"));
    } else if (key == QStringLiteral("gmshMeshing")) {
        add(QStringLiteral("actionGenerateMesh"));
    } else if (key == QStringLiteral("meshStatistics") || key == QStringLiteral("checkMesh") || key == QStringLiteral("boundaryPatches")
               || key == QStringLiteral("blockMesh") || key == QStringLiteral("snappyHexMesh") || key == QStringLiteral("surfaceFeatureExtract")
               || key.startsWith(QStringLiteral("boundaryPatch:"))) {
        add(QStringLiteral("actionImportMesh")); add(QStringLiteral("actionImportOpenFoamMesh")); menu.addSeparator();
        add(QStringLiteral("actionGenerateMesh")); add(QStringLiteral("actionConvertGmshToOpenFoam"));
        add(QStringLiteral("actionConvertPlanarMeshTo3D")); add(QStringLiteral("actionBuildBlockMesh"));
        add(QStringLiteral("actionSurfaceFeatureExtract")); add(QStringLiteral("actionSnappyHexMesh")); add(QStringLiteral("actionCheckOpenFoamMesh"));
    } else if (key == QStringLiteral("fluidModels")) {
        add(QStringLiteral("actionPhysicsSetup"));
    } else if (key == QStringLiteral("materials")) {
        add(QStringLiteral("actionMaterials"));
    } else if (key == QStringLiteral("boundaryConditions")) {
        add(QStringLiteral("actionBoundaryConditions"));
    } else if (key == QStringLiteral("cellZones")) {
        auto* editZones = menu.addAction(QStringLiteral("Edit Cell Zones"));
        connect(editZones, &QAction::triggered, this, [this]() { configurePhysics(QStringLiteral("cellZones")); });
    } else if (key == QStringLiteral("referenceValues") || key == QStringLiteral("reportDefinitions")
               || key == QStringLiteral("monitorManager")) {
        auto* configureMonitors = menu.addAction(QStringLiteral("Configure Monitors / Reference Values…"));
        connect(configureMonitors, &QAction::triggered, this, [this]() { configureProjectSimulationSetup(3); });
    } else if (key == QStringLiteral("flowRates") || key == QStringLiteral("courantNumber")
               || key == QStringLiteral("drag") || key == QStringLiteral("lift") || key == QStringLiteral("moment")
               || key == QStringLiteral("forceComponents") || key == QStringLiteral("velocityComponents") || key == QStringLiteral("vectors")
               || key == QStringLiteral("streamlines")) {
        auto* showMonitor = menu.addAction(QStringLiteral("Show selected workspace tab"));
        connect(showMonitor, &QAction::triggered, this, [this, key]() {
            if (key == QStringLiteral("forceCoefficients")) setWorkspaceTab(QStringLiteral("drag"));
            else setWorkspaceTab(key);
        });
        if (key == QStringLiteral("flowRates")) add(QStringLiteral("actionConfigureFlowRates"));
    } else if (key == QStringLiteral("runTimeControls")) {
        add(QStringLiteral("actionRunTimeControls"));
    } else if (key == QStringLiteral("solution")) {
        add(QStringLiteral("actionGenerateOpenFoamCase"));
    } else if (key == QStringLiteral("generateCase")) {
        add(QStringLiteral("actionGenerateOpenFoamCase"));
    } else if (key == QStringLiteral("numericalSchemes")) {
        add(QStringLiteral("actionSolverSettings"));
    } else if (key == QStringLiteral("initialization")) {
        auto* editInitialFields = menu.addAction(QStringLiteral("Edit Initial Fields"));
        connect(editInitialFields, &QAction::triggered, this, [this]() { configurePhysics(QStringLiteral("initialization")); });
    } else if (key == QStringLiteral("solutionControls")) {
        add(QStringLiteral("actionSolutionControls"));
    } else if (key == QStringLiteral("runCalculation")) {
        add(QStringLiteral("actionRunSimulation")); add(QStringLiteral("actionStopSimulation"));
    } else if (key == QStringLiteral("animations")) {
        auto* openAnimation = menu.addAction(QStringLiteral("Open Animation Workspace"));
        connect(openAnimation, &QAction::triggered, this, [this]() { showAnimationWorkspace(); });
    } else if (key == QStringLiteral("results") || key == QStringLiteral("pressure") || key == QStringLiteral("velocity")) {
        add(QStringLiteral("actionResults")); add(QStringLiteral("actionViewResults"));
        add(QStringLiteral("actionOpenInParaView"));
    } else if (key == QStringLiteral("openInParaView")) {
        add(QStringLiteral("actionOpenInParaView"));
    } else if (key == QStringLiteral("residuals") || key == QStringLiteral("forceCoefficients") || key == QStringLiteral("forces")
               || key == QStringLiteral("massBalance") || key == QStringLiteral("monitors")) {
        auto* showMonitor = menu.addAction(QStringLiteral("Show selected monitor tab"));
        connect(showMonitor, &QAction::triggered, this, [this, key]() {
            if (key == QStringLiteral("residuals")) setWorkspaceTab(QStringLiteral("residuals"));
            else if (key == QStringLiteral("massBalance")) setWorkspaceTab(QStringLiteral("massBalance"));
            else if (key == QStringLiteral("flowRates")) setWorkspaceTab(QStringLiteral("flowRates"));
            else if (key == QStringLiteral("courantNumber")) setWorkspaceTab(QStringLiteral("courantNumber"));
            else setWorkspaceTab(QStringLiteral("drag"));
        });
    }
    if (!menu.actions().isEmpty()) menu.exec(m_simulationTree->mapToGlobal(position));
}

void MainWindow::refreshTreePresentation()
{
    if (m_simulationTree == nullptr) return;
    const bool hasProject = m_activeProject.has_value();
    m_simulationTree->setNodeStatus(QStringLiteral("project"), hasProject ? QStringLiteral("Open") : QStringLiteral("No project open"));
    m_simulationTree->setNodeStatus(QStringLiteral("importedGeometry"),
        m_geometryIsGmshScript ? QStringLiteral("Gmsh geometry script selected")
        : (m_cadGeometry ? QStringLiteral("CAD geometry imported") : QStringLiteral("No CAD model imported")));
    m_simulationTree->setNodeStatus(QStringLiteral("geometryParts"),
        m_cadGeometry ? QStringLiteral("%1 bodies, %2 faces")
                            .arg(static_cast<qulonglong>(m_cadGeometry->body_count))
                            .arg(static_cast<qulonglong>(m_cadGeometry->faces.size()))
                      : QStringLiteral("No CAD topology loaded"));
    m_simulationTree->setNodeStatus(QStringLiteral("mesh"),
        m_currentMesh ? QStringLiteral("Mesh loaded") : QStringLiteral("No mesh loaded"));
    m_simulationTree->setNodeStatus(QStringLiteral("meshSettings"),
        QStringLiteral("GmshMeshingDialog edits element sizes, size factor, 3D algorithm, order, optimization and inlet/outlet axis"));
    m_simulationTree->setNodeStatus(QStringLiteral("gmshMeshing"),
        m_cadGeometry ? QStringLiteral("Interactive Gmsh workflow available for imported CAD")
                      : QStringLiteral("Import CAD geometry before starting interactive Gmsh"));
    m_simulationTree->setNodeStatus(QStringLiteral("blockMesh"),
        QStringLiteral("Foundation 14 blockMesh workflow; requires a valid blockMeshDict"));
    m_simulationTree->setNodeStatus(QStringLiteral("snappyHexMesh"),
        QStringLiteral("Foundation 14 snappyHexMesh workflow; requires a background mesh and surface feature inputs"));
    m_simulationTree->setNodeStatus(QStringLiteral("surfaceFeatureExtract"),
        QStringLiteral("Foundation 14 surfaceFeatureExtract workflow; requires a configured surfaceFeatureExtractDict"));
    if (m_currentMesh) {
        const auto stats = cfdworkbench::mesh::analyse(*m_currentMesh);
        m_simulationTree->setNodeStatus(QStringLiteral("meshStatistics"),
            QStringLiteral("%1 points, %2 cells")
                .arg(static_cast<qulonglong>(stats.points))
                .arg(static_cast<qulonglong>(stats.cells)));
        m_simulationTree->setNodeStatus(QStringLiteral("boundaryPatches"),
            QStringLiteral("%1 named patches").arg(static_cast<qulonglong>(stats.boundary_patches)));
    } else {
        m_simulationTree->setNodeStatus(QStringLiteral("meshStatistics"), QStringLiteral("Import or generate a mesh to inspect statistics"));
        m_simulationTree->setNodeStatus(QStringLiteral("boundaryPatches"), QStringLiteral("Import or generate a mesh to inspect boundary patches"));
    }
    const QString physicsState = m_physicsConfigurationSummary.isEmpty()
        ? QStringLiteral("Not configured") : QStringLiteral("Configured: %1").arg(m_physicsConfigurationSummary);
    for (const QString& key : {QStringLiteral("physics"), QStringLiteral("fluidModels"),
                               QStringLiteral("materials"), QStringLiteral("boundaryConditions")}) {
        m_simulationTree->setNodeStatus(key, physicsState);
    }
    const bool hasEngineeringModel = m_activeProject && !m_activeProject->metadata.engineering_model.empty();
    const std::string selectedPhysicsModel = m_activeProject && !m_activeProject->metadata.physics_model.empty()
        ? m_activeProject->metadata.physics_model : std::string("singlePhase");
    const bool isMultiphaseProject = selectedPhysicsModel == "vof" || selectedPhysicsModel == "eulerian";
    const QString modelLabel = selectedPhysicsModel == "vof" ? QStringLiteral("VOF")
        : (selectedPhysicsModel == "eulerian" ? QStringLiteral("Eulerian multiphase") : QStringLiteral("single-phase"));
    const QString dimensionLabel = m_currentMesh && m_currentMesh->topological_dimension == 2
        ? QStringLiteral("2D (one-cell extrusion for OpenFOAM)")
        : (m_currentMesh && m_currentMesh->topological_dimension == 3 ? QStringLiteral("3D") : QStringLiteral("mesh"));
    m_simulationTree->setNodeStatus(QStringLiteral("cellZones"),
        hasEngineeringModel ? QStringLiteral("%1 physical region assignments saved").arg(dimensionLabel)
                            : QStringLiteral("Available after engineering-model setup"));
    const bool hasGeneratedCase = m_activeProject && !m_activeProject->metadata.active_case.empty();
    m_simulationTree->setNodeStatus(QStringLiteral("numericalSchemes"),
        hasGeneratedCase ? QStringLiteral("Foundation 14 schemes saved in active %1 case").arg(modelLabel)
                         : (hasEngineeringModel ? QStringLiteral("Ready for %1 Foundation 14 case generation").arg(modelLabel)
                                                : QStringLiteral("Awaiting engineering model setup")));
    m_simulationTree->setNodeStatus(QStringLiteral("solutionControls"),
        hasGeneratedCase ? (isMultiphaseProject
            ? QStringLiteral("Transient PIMPLE controls in active multiphase case")
            : QStringLiteral("Steady SIMPLE / transient PIMPLE controls in active case"))
                         : (hasEngineeringModel ? QStringLiteral("Configured during case generation")
                                                : QStringLiteral("Awaiting engineering model setup")));
    m_simulationTree->setNodeStatus(QStringLiteral("initialization"),
        hasEngineeringModel ? (isMultiphaseProject
            ? QStringLiteral("Phase fields and volume-fraction initialization saved")
            : QStringLiteral("Initial/reference conditions saved"))
        : QStringLiteral("Awaiting engineering model setup"));
    m_simulationTree->setNodeStatus(QStringLiteral("referenceValues"),
        QStringLiteral("ForceCoeffs reference values: rho, Uref, Aref, Lref, directions and moment centre — configured in Post-processing"));
    m_simulationTree->setNodeStatus(QStringLiteral("reportDefinitions"),
        QStringLiteral("Foundation 14 function-object definitions and sampling configuration"));
    m_simulationTree->setNodeStatus(QStringLiteral("monitors"),
        QStringLiteral("Central tabs: residuals, force coefficients, continuity, flow rates and Courant Number"));
    m_simulationTree->setNodeStatus(QStringLiteral("runTimeControls"),
        QStringLiteral("Foundation 14 system/controlDict — solver, start/stop, deltaT, adaptive stepping and write controls"));
    m_simulationTree->setNodeStatus(QStringLiteral("courantNumber"),
        QStringLiteral("Actual mean/max Courant Number history when present in solver output"));
    m_simulationTree->setNodeStatus(QStringLiteral("forceCoefficients"),
        QStringLiteral("Drag and Lift coefficient views; requires actual forceCoeffs output"));
    m_simulationTree->setNodeStatus(QStringLiteral("drag"),
        QStringLiteral("Cd history from actual forceCoeffs output; unavailable until configured"));
    m_simulationTree->setNodeStatus(QStringLiteral("lift"),
        QStringLiteral("Cl history from actual forceCoeffs output; unavailable until configured"));
    m_simulationTree->setNodeStatus(QStringLiteral("massBalance"),
        QStringLiteral("Inlet/outlet mass-flow imbalance monitor"));
    m_simulationTree->setNodeStatus(QStringLiteral("flowRates"),
        QStringLiteral("Patch flow-rate reports and time histories"));
    m_simulationTree->setNodeStatus(QStringLiteral("solution"),
        m_activeProject && !m_activeProject->metadata.active_case.empty()
            ? QStringLiteral("Case reference saved") : QStringLiteral("No active case saved"));
    m_simulationTree->setNodeStatus(QStringLiteral("generateCase"), QStringLiteral("Assemble current Geometry, Mesh and Physics settings into an OpenFOAM case"));
    m_simulationTree->setNodeStatus(QStringLiteral("runCalculation"),
        m_openFoamPanel && m_openFoamPanel->solverRunning() ? QStringLiteral("Solver running")
        : (m_openFoamPanel && m_openFoamPanel->isEnvironmentReady() ? QStringLiteral("Backend ready")
                                                                      : QStringLiteral("Detect WSL / OpenFOAM first")));
    const bool resultsLoaded = m_resultsViewport != nullptr && m_resultsViewport->hasOpenFoamCase();
    m_simulationTree->setNodeStatus(QStringLiteral("results"), resultsLoaded
        ? QStringLiteral("OpenFOAM case loaded in embedded Results viewport")
        : QStringLiteral("Load an OpenFOAM case to inspect actual result fields"));
    m_simulationTree->setNodeStatus(QStringLiteral("residuals"), QStringLiteral("Live solver residual and continuity monitor"));
    m_simulationTree->setNodeStatus(QStringLiteral("pressure"), resultsLoaded
        ? QStringLiteral("Pressure / p_rgh field available when present") : QStringLiteral("Load an OpenFOAM result case"));
    m_simulationTree->setNodeStatus(QStringLiteral("velocity"), resultsLoaded
        ? QStringLiteral("Velocity magnitude |U|") : QStringLiteral("Load an OpenFOAM result case"));
    for (const QString& key : {QStringLiteral("velocityComponents"), QStringLiteral("vectors"), QStringLiteral("streamlines")}) {
        m_simulationTree->setNodeStatus(key, resultsLoaded
            ? QStringLiteral("Available from the loaded U field when present") : QStringLiteral("Load an OpenFOAM result case"));
    }
    m_simulationTree->setNodeStatus(QStringLiteral("forces"), QStringLiteral("Available only when valid function-object data exists"));
    m_simulationTree->setNodeStatus(QStringLiteral("animations"), resultsLoaded ? QStringLiteral("Playback available for actual saved time directories") : QStringLiteral("Load a transient OpenFOAM case with written result times"));
}

void MainWindow::restoreWindowLayout()
{
    QSettings settings;
    m_restoreLayoutOnStartup = settings.value(QStringLiteral("ui/restoreLayoutOnStartup"), true).toBool();
    m_theme = settings.value(QStringLiteral("ui/theme"), QStringLiteral("system")).toString();

    bool restored = false;
    if (m_restoreLayoutOnStartup) {
        const QByteArray geometry = settings.value(QStringLiteral("mainWindow/geometry")).toByteArray();
        const QByteArray state = settings.value(QStringLiteral("mainWindow/state")).toByteArray();
        if (!geometry.isEmpty()) {
            restored = restoreGeometry(geometry) || restored;
        }
        if (!state.isEmpty()) {
            restored = restoreState(state, 3) || restored;
        }
    }

    if (!restored) {
        applyDefaultLayout();
    } else {
        // Older saved layouts occasionally restore utility docks as detached
        // top-level windows. Re-dock only those floating panels so normal
        // user-customised dock positions and sizing are otherwise preserved.
        const auto redockIfFloating = [this](const QString& objectName, Qt::DockWidgetArea area) {
            auto* dock = findChild<QDockWidget*>(objectName);
            if (dock != nullptr && dock->isFloating()) {
                dock->setFloating(false);
                addDockWidget(area, dock);
            }
        };
        redockIfFloating(QStringLiteral("dockSimulationTree"), Qt::LeftDockWidgetArea);
        redockIfFloating(QStringLiteral("dockProperties"), Qt::RightDockWidgetArea);
        redockIfFloating(QStringLiteral("dockOpenFoamIntegration"), Qt::RightDockWidgetArea);
        redockIfFloating(QStringLiteral("dockConsoleProgress"), Qt::BottomDockWidgetArea);
        if (auto* results = findChild<QDockWidget*>(QStringLiteral("dockResultsViewport"))) {
            if (results->isFloating()) {
                results->setFloating(false);
                addDockWidget(Qt::RightDockWidgetArea, results);
                results->hide();
            }
        }
    }
}

void MainWindow::applyDefaultLayout()
{
    resize(1500, 930);
    if (m_mainToolBar != nullptr) {
        addToolBar(Qt::TopToolBarArea, m_mainToolBar);
        m_mainToolBar->show();
    }

    auto* tree = findChild<QDockWidget*>(QStringLiteral("dockSimulationTree"));
    auto* properties = findChild<QDockWidget*>(QStringLiteral("dockProperties"));
    auto* bottom = findChild<QDockWidget*>(QStringLiteral("dockConsoleProgress"));
    auto* openFoam = findChild<QDockWidget*>(QStringLiteral("dockOpenFoamIntegration"));

    if (tree != nullptr) {
        tree->setFloating(false);
        addDockWidget(Qt::LeftDockWidgetArea, tree);
        tree->show();
    }
    if (properties != nullptr) {
        properties->setFloating(false);
        addDockWidget(Qt::RightDockWidgetArea, properties);
        properties->hide();
    }
    if (openFoam != nullptr) {
        openFoam->setFloating(false);
        addDockWidget(Qt::RightDockWidgetArea, openFoam);
        if (properties != nullptr) tabifyDockWidget(properties, openFoam);
        openFoam->hide();
    }
    if (bottom != nullptr) {
        bottom->setFloating(false);
        addDockWidget(Qt::BottomDockWidgetArea, bottom);
        bottom->show();
    }
    setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);
    if (tree != nullptr) resizeDocks({tree}, {225}, Qt::Horizontal);
    if (bottom != nullptr) resizeDocks({bottom}, {175}, Qt::Vertical);
}

void MainWindow::openPreferences()
{
    PreferencesDialog dialog(m_restoreLayoutOnStartup, m_theme, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    m_restoreLayoutOnStartup = dialog.restoreLayoutOnStartup();
    m_theme = dialog.selectedTheme();

    QSettings settings;
    settings.setValue(QStringLiteral("ui/restoreLayoutOnStartup"), m_restoreLayoutOnStartup);
    settings.setValue(QStringLiteral("ui/theme"), m_theme);
    applyTheme(m_theme);
    appendConsoleMessage(QStringLiteral("Interface preferences updated."));
    statusBar()->showMessage(QStringLiteral("Preferences saved"), 3000);
}

void MainWindow::resetWindowLayout()
{
    for (auto* dock : m_docks) {
        dock->show();
    }
    applyDefaultLayout();
    appendConsoleMessage(QStringLiteral("Window layout restored to defaults."));
    statusBar()->showMessage(QStringLiteral("Default window layout restored"), 3000);
}

void MainWindow::applyTheme(const QString& theme)
{
    bool darkViewport = false;
    if (theme == QStringLiteral("dark")) {
        qApp->setStyleSheet(darkThemeStyleSheet());
        darkViewport = true;
    } else if (theme == QStringLiteral("light")) {
        qApp->setStyleSheet(lightThemeStyleSheet());
    } else {
        qApp->setStyleSheet(QString());
        darkViewport = qApp->palette().color(QPalette::Window).lightness() < 128;
    }
    if (m_viewport != nullptr) m_viewport->setDarkTheme(darkViewport);
    if (m_resultsViewport != nullptr) m_resultsViewport->setDarkTheme(darkViewport);
    if (m_postProcessingWidget != nullptr) m_postProcessingWidget->setDarkTheme(darkViewport);
}

void MainWindow::appendConsoleMessage(const QString& message)
{
    if (m_console == nullptr) {
        return;
    }
    const QString timestamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    m_console->appendPlainText(QStringLiteral("[%1] %2").arg(timestamp, message));
}

void MainWindow::updatePropertiesForItem(QTreeWidgetItem* item)
{
    if (item == nullptr || m_propertiesPanel == nullptr) {
        return;
    }

    const QString key = item->data(0, Qt::UserRole).toString();
    const QString title = item->text(0);
    if (!key.startsWith(QStringLiteral("boundaryPatch:")) && m_viewport != nullptr) m_viewport->setSelectedPatch(-1);
    if (m_viewport != nullptr) {
        int selectedFace = -1;
        int selectedBody = -1;
        int selectedEdge = -1;
        bool valid = false;
        if (key.startsWith(QStringLiteral("cadFace:"))) {
            selectedFace = key.mid(QStringLiteral("cadFace:").size()).toInt(&valid);
            if (!valid) selectedFace = -1;
        } else if (key.startsWith(QStringLiteral("cadBody:"))) {
            selectedBody = key.mid(QStringLiteral("cadBody:").size()).toInt(&valid);
            if (!valid) selectedBody = -1;
        } else if (key.startsWith(QStringLiteral("cadEdge:"))) {
            selectedEdge = key.mid(QStringLiteral("cadEdge:").size()).toInt(&valid);
            if (!valid) selectedEdge = -1;
        }
        m_viewport->setSelectedCadTopology(selectedFace, selectedBody, selectedEdge);
    }
    QString description = QStringLiteral("This Simulation Tree entry is a navigation placeholder. It has no editable engineering object in the current build.");
    QList<QPair<QString, QString>> properties = {
        {QStringLiteral("Object"), title},
        {QStringLiteral("State"), QStringLiteral("Not configured")},
        {QStringLiteral("Availability"), QStringLiteral("Not implemented in this build")}
    };

    if (key.startsWith(QStringLiteral("dictionary:"))) {
        const QString relativePath = key.mid(QStringLiteral("dictionary:").size());
        description = QStringLiteral("Native OpenFOAM dictionary editor. This task edits only %1 and creates a timestamped backup before replacing an existing file. Foundation 14 parses and validates the selected dictionary when the case is checked or executed.").arg(relativePath);
        properties = {{QStringLiteral("Dictionary"), relativePath},
                      {QStringLiteral("Case"), m_physicsConfigurationCase.isEmpty() ? QStringLiteral("Select a case when opening") : m_physicsConfigurationCase},
                      {QStringLiteral("Editing mode"), QStringLiteral("Native OpenFOAM dictionary text")},
                      {QStringLiteral("Scope"), QStringLiteral("Selected dictionary only")}};
    } else if (key == QStringLiteral("project")) {
        description = m_activeProject
            ? QString::fromUtf8(m_activeProject->metadata.description.c_str())
            : QStringLiteral("Create or open a CFD project to begin. Project-relative geometry, mesh and case references are saved in the versioned .cfdw configuration.");
        if (m_activeProject) {
            properties = {{QStringLiteral("Project name"), QString::fromUtf8(m_activeProject->metadata.name.c_str())},
                          {QStringLiteral("Project directory"), pathString(m_activeProject->directory)},
                          {QStringLiteral("Configuration"), pathString(m_activeProject->configuration_file)},
                          {QStringLiteral("Project ID"), QString::fromUtf8(m_activeProject->metadata.id.c_str())},
                          {QStringLiteral("Autosave"), m_autosaveWritten ? QStringLiteral("Recovery snapshot available") : QStringLiteral("No pending snapshot")}};
        } else {
            properties = {{QStringLiteral("Application"), QStringLiteral("CFD Workbench")},
                          {QStringLiteral("Project"), QStringLiteral("No project open")},
                          {QStringLiteral("Project format"), QStringLiteral(".cfdw v1")}};
        }
    } else if (key == QStringLiteral("geometry") || key == QStringLiteral("importedGeometry")
               || key == QStringLiteral("geometryParts") || key == QStringLiteral("cadBodies")
               || key == QStringLiteral("cadFaces") || key == QStringLiteral("cadEdges")) {
        if (m_geometryIsGmshScript) {
            description = QStringLiteral("This .geo file is a Gmsh meshing script, not a CAD geometry model. It is passed to Gmsh only when Generate Mesh is requested.");
            properties = {{QStringLiteral("Meshing script"), m_importedGeometryFile},
                          {QStringLiteral("CAD kernel"), QStringLiteral("Not used for .geo scripts")},
                          {QStringLiteral("State"), QStringLiteral("Selected as meshing input; no CAD BREP is loaded")}};
        } else {
            description = QStringLiteral("CAD geometry is imported and retained independently of meshing. OpenCASCADE owns the BREP topology; project-local source files are copied into the project and re-imported on reopen.");
            properties = {{QStringLiteral("Geometry source"), m_importedGeometryFile.isEmpty() ? QStringLiteral("Not imported") : m_importedGeometryFile},
                          {QStringLiteral("CAD kernel"), QString::fromStdString(cfdworkbench::geometry::cadKernelVersion())},
                          {QStringLiteral("Meshing dependency"), QStringLiteral("None for CAD import and display")},
                          {QStringLiteral("State"), m_cadGeometry ? QStringLiteral("Imported") : QStringLiteral("No CAD model loaded")}};
        }
        if (m_cadGeometry) {
            properties.push_back({QStringLiteral("Source format"), QString::fromStdString(m_cadGeometry->source_format)});
            properties.push_back({QStringLiteral("Bodies"), QString::number(static_cast<qulonglong>(m_cadGeometry->body_count))});
            properties.push_back({QStringLiteral("Solids"), QString::number(static_cast<qulonglong>(m_cadGeometry->solid_count))});
            properties.push_back({QStringLiteral("Topology validity"), QStringLiteral("Validated by OpenCASCADE on import")});
            properties.push_back({QStringLiteral("Faces"), QString::number(static_cast<qulonglong>(m_cadGeometry->faces.size()))});
            properties.push_back({QStringLiteral("Topological edges"), QString::number(static_cast<qulonglong>(m_cadGeometry->edge_info.size()))});
            properties.push_back({QStringLiteral("Display polylines"), QString::number(static_cast<qulonglong>(m_cadGeometry->edges.size()))});
            properties.push_back({QStringLiteral("Display triangles"), QString::number(static_cast<qulonglong>(m_cadGeometry->triangles.size()))});
            if (m_cadGeometry->bounds.valid) {
                properties.push_back({QStringLiteral("Bounding box diagonal"), QString::number(m_cadGeometry->bounds.diagonal(), 'g', 8)});
            }
        }
    } else if (key.startsWith(QStringLiteral("cadFace:"))) {
        bool validIndex = false;
        const int faceId = key.mid(QStringLiteral("cadFace:").size()).toInt(&validIndex);
        if (m_cadGeometry && validIndex && faceId >= 0
            && faceId < static_cast<int>(m_cadGeometry->faces.size())) {
            const auto& face = m_cadGeometry->faces[static_cast<std::size_t>(faceId)];
            description = QStringLiteral("Topological CAD face retained in the native OpenCASCADE BREP. Select it to highlight the face in the 3D viewport.");
            properties = {{QStringLiteral("Face"), QString::fromStdString(face.name)},
                          {QStringLiteral("Topology ID"), QString::number(face.id)},
                          {QStringLiteral("Owning body"), face.body_id >= 0 ? QString::number(face.body_id + 1) : QStringLiteral("Unassigned")},
                          {QStringLiteral("Display triangles"), QString::number(static_cast<qulonglong>(face.triangle_count))},
                          {QStringLiteral("Source geometry"), m_importedGeometryFile}};
            if (m_viewport != nullptr) m_viewport->setSelectedCadFace(faceId);
        }
    } else if (key.startsWith(QStringLiteral("cadBody:"))) {
        bool validIndex = false;
        const int bodyId = key.mid(QStringLiteral("cadBody:").size()).toInt(&validIndex);
        if (m_cadGeometry && validIndex && bodyId >= 0
            && bodyId < static_cast<int>(m_cadGeometry->bodies.size())) {
            const auto& body = m_cadGeometry->bodies[static_cast<std::size_t>(bodyId)];
            QStringList faceLabels;
            for (const int faceId : body.face_ids) {
                if (faceId >= 0 && faceId < static_cast<int>(m_cadGeometry->faces.size()))
                    faceLabels.push_back(QString::fromStdString(m_cadGeometry->faces[static_cast<std::size_t>(faceId)].name));
            }
            description = QStringLiteral("A topological body in the imported native BREP. Selecting this object highlights all of its associated faces in the viewport.");
            properties = {{QStringLiteral("Body"), QString::fromStdString(body.name)},
                          {QStringLiteral("Topology ID"), QString::number(body.id)},
                          {QStringLiteral("Face count"), QString::number(body.face_ids.size())},
                          {QStringLiteral("Faces"), faceLabels.join(QStringLiteral(", "))},
                          {QStringLiteral("Source geometry"), m_importedGeometryFile}};
        }
    } else if (key.startsWith(QStringLiteral("cadEdge:"))) {
        bool validIndex = false;
        const int edgeId = key.mid(QStringLiteral("cadEdge:").size()).toInt(&validIndex);
        if (m_cadGeometry && validIndex && edgeId >= 0
            && edgeId < static_cast<int>(m_cadGeometry->edge_info.size())) {
            const auto& edge = m_cadGeometry->edge_info[static_cast<std::size_t>(edgeId)];
            description = QStringLiteral("A topological CAD edge retained in the native OpenCASCADE BREP. Use Shift+click in the viewport or select this tree entry to highlight it.");
            properties = {{QStringLiteral("Edge"), QString::fromStdString(edge.name)},
                          {QStringLiteral("Topology ID"), QString::number(edge.id)},
                          {QStringLiteral("Display polyline"), edge.has_display_polyline ? QStringLiteral("Available") : QStringLiteral("Unavailable")},
                          {QStringLiteral("Source geometry"), m_importedGeometryFile}};
        }
    } else if (key.startsWith(QStringLiteral("boundaryPatch:"))) {
        bool validIndex = false;
        const int patchIndex = key.mid(QStringLiteral("boundaryPatch:").size()).toInt(&validIndex);
        if (m_currentMesh && validIndex && patchIndex >= 0
            && patchIndex < static_cast<int>(m_currentMesh->boundary_patches.size())) {
            const auto& patch = m_currentMesh->boundary_patches[static_cast<std::size_t>(patchIndex)];
            description = QStringLiteral("Named boundary patch mapped from a Gmsh physical surface group or an OpenFOAM boundary patch. Select it to highlight its mesh edges in the viewport.");
            QStringList entityLabels;
            for (const int entityTag : patch.entity_tags) entityLabels.push_back(QString::number(entityTag));
            properties = {{QStringLiteral("Patch name"), QString::fromStdString(patch.name)},
                          {QStringLiteral("Patch type"), QString::fromStdString(patch.type)},
                          {QStringLiteral("Physical dimension"), patch.dimension >= 0 ? QString::number(patch.dimension) : QStringLiteral("Not applicable")},
                          {QStringLiteral("Geometric entity tags"), entityLabels.isEmpty() ? QStringLiteral("Not recorded") : entityLabels.join(QStringLiteral(", "))},
                          {QStringLiteral("Boundary faces / elements"), QString::number(static_cast<qulonglong>(patch.face_count))}};
            if (m_currentMesh->format == cfdworkbench::mesh::MeshFormat::OpenFoamPolyMesh) {
                properties.push_back({QStringLiteral("Start face"), QString::number(static_cast<qulonglong>(patch.start_face))});
            }
            properties.push_back({QStringLiteral("Physical tag"), patch.physical_tag > 0 ? QString::number(patch.physical_tag) : QStringLiteral("Not applicable")});
            if (m_viewport != nullptr) m_viewport->setSelectedPatch(patchIndex);
        }
    } else if (key == QStringLiteral("mesh") || key == QStringLiteral("meshSettings")
               || key == QStringLiteral("gmshMeshing") || key == QStringLiteral("meshStatistics")
               || key == QStringLiteral("checkMesh") || key == QStringLiteral("boundaryPatches")
               || key == QStringLiteral("blockMesh") || key == QStringLiteral("snappyHexMesh")
               || key == QStringLiteral("surfaceFeatureExtract")) {
        if (m_viewport != nullptr) m_viewport->setSelectedPatch(-1);
        description = QStringLiteral("Imported mesh, topology statistics, local geometric checks and named boundary patches.");
        if (m_currentMesh) {
            const auto stats = cfdworkbench::mesh::analyse(*m_currentMesh);
            QStringList physicalGroupDescriptions;
            for (const auto& group : m_currentMesh->physical_groups) {
                QStringList entities;
                for (const int entityTag : group.entity_tags) entities.push_back(QString::number(entityTag));
                physicalGroupDescriptions.push_back(QStringLiteral("%1 — dim %2, tag %3, entities [%4], %5 elements")
                    .arg(QString::fromStdString(group.name)).arg(group.dimension).arg(group.physical_tag)
                    .arg(entities.join(QStringLiteral(", ")))
                    .arg(static_cast<qulonglong>(group.element_count)));
            }
            properties = {{QStringLiteral("Source format"), QString::fromStdString(cfdworkbench::mesh::formatName(m_currentMesh->format))},
                          {QStringLiteral("Source"), pathString(m_currentMesh->source_path)},
                          {QStringLiteral("Topological dimension"), QString::number(m_currentMesh->topological_dimension)},
                          {QStringLiteral("Named physical groups"), QString::number(static_cast<qulonglong>(m_currentMesh->physical_groups.size()))},
                          {QStringLiteral("Physical group details"), physicalGroupDescriptions.isEmpty() ? QStringLiteral("None") : physicalGroupDescriptions.join(QLatin1Char('\n'))},
                          {QStringLiteral("Points"), QString::number(static_cast<qulonglong>(stats.points))},
                          {QStringLiteral("Cells"), QString::number(static_cast<qulonglong>(stats.cells))},
                          {QStringLiteral("Faces"), QString::number(static_cast<qulonglong>(stats.faces))},
                          {QStringLiteral("Internal faces"), QString::number(static_cast<qulonglong>(stats.internal_faces))},
                          {QStringLiteral("Boundary patches"), QString::number(static_cast<qulonglong>(stats.boundary_patches))},
                          {QStringLiteral("Physical volume groups"), QString::number(static_cast<qulonglong>(stats.physical_volume_groups))},
                          {QStringLiteral("Unassigned volume cells"), QString::number(static_cast<qulonglong>(stats.unassigned_volume_cells))},
                          {QStringLiteral("Boundary faces"), QString::number(static_cast<qulonglong>(stats.boundary_faces))},
                          {QStringLiteral("Tetrahedra"), QString::number(static_cast<qulonglong>(stats.tetrahedra))},
                          {QStringLiteral("Hexahedra"), QString::number(static_cast<qulonglong>(stats.hexahedra))},
                          {QStringLiteral("Prisms"), QString::number(static_cast<qulonglong>(stats.prisms))},
                          {QStringLiteral("Pyramids"), QString::number(static_cast<qulonglong>(stats.pyramids))},
                          {QStringLiteral("Minimum cell volume"), stats.minimum_cell_volume > 0.0 ? QString::number(stats.minimum_cell_volume, 'g', 7) : QStringLiteral("Not available")},
                          {QStringLiteral("Maximum cell volume"), stats.maximum_cell_volume > 0.0 ? QString::number(stats.maximum_cell_volume, 'g', 7) : QStringLiteral("Not available")},
                          {QStringLiteral("Degenerate volume cells"), QString::number(static_cast<qulonglong>(stats.degenerate_cells))},
                          {QStringLiteral("Non-manifold faces"), QString::number(static_cast<qulonglong>(stats.non_manifold_faces))},
                          {QStringLiteral("Unassigned boundary faces"), QString::number(static_cast<qulonglong>(stats.unassigned_boundary_faces))},
                          {QStringLiteral("Multiple-patch boundary faces"), QString::number(static_cast<qulonglong>(stats.ambiguous_boundary_faces))},
                          {QStringLiteral("Minimum edge length"), QString::number(stats.minimum_edge_length, 'g', 7)},
                          {QStringLiteral("Maximum edge length"), QString::number(stats.maximum_edge_length, 'g', 7)},
                          {QStringLiteral("Degenerate faces"), QString::number(static_cast<qulonglong>(stats.degenerate_faces))},
                          {QStringLiteral("Invalid connectivity"), QString::number(static_cast<qulonglong>(stats.invalid_connectivity))}};
            if (key == QStringLiteral("boundaryPatches")) description = QStringLiteral("Select a patch child to inspect its type and face range and highlight it in the viewport.");
        } else {
            properties = {{QStringLiteral("Mesh status"), QStringLiteral("Not imported")},
                          {QStringLiteral("Supported formats"), QStringLiteral("Gmsh 2.2 / 4.x ASCII; OpenFOAM polyMesh ASCII")},
                          {QStringLiteral("Conversion"), QStringLiteral("gmshToFoam via existing WSL OpenFOAM 14")}};
        }
    } else if (key == QStringLiteral("physics")) {
        description = QStringLiteral("Physics is a navigation folder. Select a child task to edit exactly one OpenFOAM configuration scope.");
        properties = {{QStringLiteral("Folder"), QStringLiteral("Physics")},
                      {QStringLiteral("Available tasks"), QStringLiteral("momentumTransport; physicalProperties; Cell Zones; Boundary Conditions; Reference Values")},
                      {QStringLiteral("Action"), QStringLiteral("Select a child task; this folder does not edit dictionaries")}};
    } else if (key == QStringLiteral("fluidModels") || key == QStringLiteral("materials")
               || key == QStringLiteral("cellZones") || key == QStringLiteral("boundaryConditions")
               || key == QStringLiteral("referenceValues")) {
        const QString taskName = key == QStringLiteral("materials") ? QStringLiteral("physicalProperties")
            : key == QStringLiteral("cellZones") ? QStringLiteral("Cell zones")
            : key == QStringLiteral("boundaryConditions") ? QStringLiteral("Boundary conditions")
            : key == QStringLiteral("referenceValues") ? QStringLiteral("Reference values")
            : QStringLiteral("Fluid models");
        description = QStringLiteral("%1 workspace. Select this tree item and use its primary action to open the matching task page. Settings are saved independently as part of the engineering model or post-processing configuration.").arg(taskName);
        if (m_activeProject && !m_activeProject->metadata.engineering_model.empty()) {
            properties = {{QStringLiteral("Task"), taskName},
                          {QStringLiteral("Configuration"), QStringLiteral("3D engineering model saved")},
                          {QStringLiteral("Model / properties"), m_physicsConfigurationSummary},
                          {QStringLiteral("Mesh binding"), QStringLiteral("Saved physical region and patch signature")}};
        } else if (!m_physicsConfigurationSummary.isEmpty()) {
            properties = {{QStringLiteral("Task"), taskName},
                          {QStringLiteral("Configuration"), QStringLiteral("Case-based physics configuration applied")},
                          {QStringLiteral("OpenFOAM case"), m_physicsConfigurationCase},
                          {QStringLiteral("Model / properties"), m_physicsConfigurationSummary}};
        } else {
            properties = {{QStringLiteral("Task"), taskName},
                          {QStringLiteral("Configuration"), QStringLiteral("Not configured")},
                          {QStringLiteral("Structured models"), QStringLiteral("Structured Foundation 14 incompressibleFluid models: laminar; RAS kEpsilon, RNGkEpsilon, realizableKE, kOmega, kOmega2006, kOmegaSST, kOmegaSSTSAS, SpalartAllmaras; LES Smagorinsky, WALE, kEqn, dynamicKEqn. Other Foundation 14 models remain available for native dictionary editing only until their complete field, boundary, fvSchemes and fvSolution generation is implemented and validated.")},
                          {QStringLiteral("Next action"), QStringLiteral("Open this task page to configure its settings")}};
        }
    } else if (key == QStringLiteral("solution")) {
        description = QStringLiteral("Solution is a navigation folder. Select a child dictionary or operation; this folder does not run case generation or change solver settings.");
        properties = {{QStringLiteral("Folder"), QStringLiteral("Solution")},
                      {QStringLiteral("Available tasks"), QStringLiteral("Generate OpenFOAM Case; fvSchemes; fvSolution; controlDict; Initialization; Report Definitions; Monitors; Run Calculation")},
                      {QStringLiteral("Action"), QStringLiteral("Select a child task")}};
    } else if (key == QStringLiteral("generateCase")
               || key == QStringLiteral("numericalSchemes") || key == QStringLiteral("solutionControls")
               || key == QStringLiteral("runTimeControls") || key == QStringLiteral("initialization")
               || key == QStringLiteral("openFoamDictionaries")
               || key == QStringLiteral("reportDefinitions") || key == QStringLiteral("monitors")) {
        const QString taskName = key == QStringLiteral("generateCase") ? QStringLiteral("Generate OpenFOAM Case")
            : key == QStringLiteral("numericalSchemes") ? QStringLiteral("fvSchemes (system/fvSchemes)")
            : key == QStringLiteral("solutionControls") ? QStringLiteral("fvSolution (system/fvSolution)")
            : key == QStringLiteral("runTimeControls") ? QStringLiteral("controlDict (system/controlDict)")
            : key == QStringLiteral("initialization") ? QStringLiteral("Initial Conditions")
            : key == QStringLiteral("openFoamDictionaries") ? QStringLiteral("Additional OpenFOAM Dictionaries")
            : key == QStringLiteral("reportDefinitions") ? QStringLiteral("Report Definitions")
            : key == QStringLiteral("monitors") ? QStringLiteral("Monitors") : QStringLiteral("Solution");
        description = QStringLiteral("%1 workspace. This task is kept separate from case generation and simulation execution.").arg(taskName);
        properties = {{QStringLiteral("Task"), taskName},
                      {QStringLiteral("Dictionary"), key == QStringLiteral("runTimeControls") ? QStringLiteral("system/controlDict")
                          : key == QStringLiteral("numericalSchemes") ? QStringLiteral("system/fvSchemes")
                          : key == QStringLiteral("solutionControls") ? QStringLiteral("system/fvSolution") : QStringLiteral("Task-specific")},
                      {QStringLiteral("Backend"), QStringLiteral("OpenFOAM Foundation 14")},
                      {QStringLiteral("Current case"), m_physicsConfigurationCase.isEmpty() ? QStringLiteral("Not selected") : m_physicsConfigurationCase},
                      {QStringLiteral("Editing scope"), key == QStringLiteral("runTimeControls") ? QStringLiteral("controlDict only")
                          : key == QStringLiteral("numericalSchemes") ? QStringLiteral("fvSchemes only")
                          : key == QStringLiteral("solutionControls") ? QStringLiteral("fvSolution only") : QStringLiteral("This task only")}};
    } else if (key == QStringLiteral("flowRates") || key == QStringLiteral("courantNumber")
               || key == QStringLiteral("drag") || key == QStringLiteral("lift") || key == QStringLiteral("moment")
               || key == QStringLiteral("forceComponents") || key == QStringLiteral("massBalance")) {
        const QString monitorName = key == QStringLiteral("flowRates") ? QStringLiteral("Flow Rates")
            : key == QStringLiteral("courantNumber") ? QStringLiteral("Courant Number")
            : key == QStringLiteral("drag") ? QStringLiteral("Drag coefficient (Cd)")
            : key == QStringLiteral("lift") ? QStringLiteral("Lift coefficient (Cl)")
            : key == QStringLiteral("moment") ? QStringLiteral("Moment coefficient (Cm about configured axis)")
            : key == QStringLiteral("forceComponents") ? QStringLiteral("Pressure / viscous force components")
            : QStringLiteral("Continuity / Mass Balance");
        description = QStringLiteral("Displays actual %1 history from OpenFOAM solver output and configured post-processing files. This monitor is read-only and does not alter case dictionaries.").arg(monitorName);
        properties = {{QStringLiteral("Monitor"), monitorName},
                      {QStringLiteral("Source"), key == QStringLiteral("flowRates") ? QStringLiteral("Actual patch flow-rate reports")
                          : key == QStringLiteral("courantNumber") ? QStringLiteral("Courant Number mean/max entries in solver output")
                          : (key == QStringLiteral("drag") || key == QStringLiteral("lift") || key == QStringLiteral("moment")) ? QStringLiteral("Actual forceCoeffs output")
                          : key == QStringLiteral("forceComponents") ? QStringLiteral("Actual pressure/viscous vector components from forces output")
                          : QStringLiteral("Actual continuity errors and patch flow data")},
                      {QStringLiteral("Case"), m_monitoringCaseDirectory.isEmpty() ? QStringLiteral("No active monitoring case") : m_monitoringCaseDirectory},
                      {QStringLiteral("Status"), QStringLiteral("No values are fabricated; unavailable data is shown as unavailable")}};
    } else if (key == QStringLiteral("runCalculation")) {
        description = QStringLiteral("Launches the selected OpenFOAM Foundation 14 case through the WSL process integration. The process state and output are shown in the Solver Output and Simulation Progress panels.");
        properties = {{QStringLiteral("Process state"), m_openFoamPanel ? m_openFoamPanel->solverStateText() : QStringLiteral("Unavailable")},
                      {QStringLiteral("Execution"), QStringLiteral("Run, stop and latest-time restart are implemented")},
                      {QStringLiteral("Validation"), QStringLiteral("A full 3D benchmark run remains pending")}};
    } else if (key == QStringLiteral("results") || key == QStringLiteral("residuals")
               || key == QStringLiteral("pressure") || key == QStringLiteral("velocity")
               || key == QStringLiteral("velocityComponents") || key == QStringLiteral("vectors")
               || key == QStringLiteral("streamlines") || key == QStringLiteral("forces")
               || key == QStringLiteral("animations")) {
        const bool vtkLoaded = m_resultsViewport != nullptr && m_resultsViewport->hasOpenFoamCase();
        description = QStringLiteral("Inspect actual OpenFOAM mesh and solution fields in the embedded Results tab. The original CAD/mesh viewport remains available in its own tab. Result loading is read-only apart from creating the conventional empty .foam marker required by the VTK reader.");
        properties = {{QStringLiteral("Result case"), vtkLoaded ? QStringLiteral("Loaded") : QStringLiteral("Not loaded")},
                      {QStringLiteral("Fields"), QStringLiteral("Pressure p/p_rgh, velocity U/U.<phase>, VOF/Eulerian alpha.<phase>, Eulerian e.<phase> and T.<phase>")},
                      {QStringLiteral("Visualization"), QStringLiteral("Filled contours, scalar legend, vectors, streamlines, mesh and patch visibility")},
                      {QStringLiteral("Time selection"), QStringLiteral("Numeric OpenFOAM result time directories")},
                      {QStringLiteral("2D / 3D"), QStringLiteral("2D empty-patch cases and full 3D cases supported")},
                      {QStringLiteral("Transient animation"), QStringLiteral("Playback is enabled after solver completion and uses actual saved time directories")}};
    }

    m_propertiesPanel->showSelection(title, description, properties);

    QString primaryAction;
    QString requiredActionName;
    QString unavailableReason;
    if (key == QStringLiteral("project")) {
        primaryAction = m_activeProject ? QStringLiteral("Edit Project Details") : QStringLiteral("Create Project");
        requiredActionName = m_activeProject ? QStringLiteral("actionProjectProperties")
                                              : QStringLiteral("actionNewProject");
    } else if (key == QStringLiteral("geometry") || key == QStringLiteral("importedGeometry")
               || key == QStringLiteral("geometryParts")) {
        primaryAction = m_cadGeometry ? QStringLiteral("Replace CAD Geometry") : QStringLiteral("Import CAD Geometry");
        requiredActionName = QStringLiteral("actionImportGeometry");
    } else if (key == QStringLiteral("mesh")) {
        primaryAction = QStringLiteral("Import Gmsh Mesh");
        requiredActionName = QStringLiteral("actionImportMesh");
    } else if (key == QStringLiteral("meshSettings")) {
        primaryAction = QStringLiteral("Edit Global Mesh Settings");
        requiredActionName = QStringLiteral("actionMeshSettings");
    } else if (key == QStringLiteral("gmshMeshing")) {
        primaryAction = QStringLiteral("Generate Mesh with Gmsh");
        requiredActionName = QStringLiteral("actionGenerateMesh");
    } else if (key == QStringLiteral("blockMesh")) {
        primaryAction = QStringLiteral("Run blockMesh");
        requiredActionName = QStringLiteral("actionBuildBlockMesh");
    } else if (key == QStringLiteral("snappyHexMesh")) {
        primaryAction = QStringLiteral("Run snappyHexMesh");
        requiredActionName = QStringLiteral("actionSnappyHexMesh");
    } else if (key == QStringLiteral("surfaceFeatureExtract")) {
        primaryAction = QStringLiteral("Run surfaceFeatureExtract");
        requiredActionName = QStringLiteral("actionSurfaceFeatureExtract");
    } else if (key == QStringLiteral("meshStatistics") || key == QStringLiteral("checkMesh")) {
        primaryAction = QStringLiteral("Run OpenFOAM checkMesh");
        requiredActionName = QStringLiteral("actionCheckOpenFoamMesh");
    } else if (key == QStringLiteral("fluidModels") || key == QStringLiteral("materials")
               || key == QStringLiteral("cellZones") || key == QStringLiteral("boundaryConditions")) {
        primaryAction = key == QStringLiteral("materials") ? QStringLiteral("Edit physicalProperties")
            : key == QStringLiteral("cellZones") ? QStringLiteral("Assign Cell Zones")
            : key == QStringLiteral("boundaryConditions") ? QStringLiteral("Edit Boundary Conditions")
            : QStringLiteral("Edit momentumTransport");
        requiredActionName = QStringLiteral("actionPhysicsSetup");
    } else if (key == QStringLiteral("referenceValues") || key == QStringLiteral("reportDefinitions")
               || key == QStringLiteral("monitorManager")) {
        primaryAction = QStringLiteral("Configure Monitors and Reference Values");
    } else if (key == QStringLiteral("flowRates")) {
        primaryAction = QStringLiteral("Show Flow Rates Monitor");
    } else if (key == QStringLiteral("courantNumber")) {
        primaryAction = QStringLiteral("Show Courant Number Monitor");
    } else if (key == QStringLiteral("drag")) {
        primaryAction = QStringLiteral("Show Drag Coefficient Monitor");
    } else if (key == QStringLiteral("lift")) {
        primaryAction = QStringLiteral("Show Lift Coefficient Monitor");
    } else if (key == QStringLiteral("moment")) {
        primaryAction = QStringLiteral("Show Moment Coefficient Monitor");
    } else if (key.startsWith(QStringLiteral("dictionary:"))) {
        primaryAction = QStringLiteral("Edit Native OpenFOAM Dictionary");
    } else if (key == QStringLiteral("runTimeControls")) {
        primaryAction = QStringLiteral("Edit controlDict");
        requiredActionName = QStringLiteral("actionRunTimeControls");
    } else if (key == QStringLiteral("numericalSchemes")) {
        primaryAction = QStringLiteral("Edit fvSchemes");
        requiredActionName = QStringLiteral("actionSolverSettings");
    } else if (key == QStringLiteral("solutionControls")) {
        primaryAction = QStringLiteral("Edit fvSolution");
        requiredActionName = QStringLiteral("actionSolutionControls");
    } else if (key == QStringLiteral("initialization")) {
        primaryAction = QStringLiteral("Configure Initialization");
        requiredActionName = QStringLiteral("actionPhysicsSetup");
    } else if (key == QStringLiteral("generateCase")) {
        primaryAction = QStringLiteral("Generate OpenFOAM Case");
        requiredActionName = QStringLiteral("actionGenerateOpenFoamCase");
    } else if (key == QStringLiteral("runCalculation")) {
        const bool running = m_openFoamPanel != nullptr && m_openFoamPanel->solverRunning();
        primaryAction = running ? QStringLiteral("Stop Simulation") : QStringLiteral("Run Simulation");
        requiredActionName = running ? QStringLiteral("actionStopSimulation") : QStringLiteral("actionRunSimulation");
    } else if (key == QStringLiteral("results")) {
        primaryAction = m_resultsViewport != nullptr && m_resultsViewport->hasOpenFoamCase()
            ? QStringLiteral("Show Results View") : QStringLiteral("Load OpenFOAM Results");
        requiredActionName = m_resultsViewport != nullptr && m_resultsViewport->hasOpenFoamCase()
            ? QStringLiteral("actionViewResults") : QStringLiteral("actionResults");
    } else if (key == QStringLiteral("residuals")) {
        primaryAction = QStringLiteral("Show Residual Monitor");
    } else if (key == QStringLiteral("forces") || key == QStringLiteral("forceCoefficients")) {
        primaryAction = QStringLiteral("Show Force Coefficient Monitor");
    } else if (key == QStringLiteral("massBalance")) {
        primaryAction = QStringLiteral("Show Mass Balance Monitor");
    } else if (key == QStringLiteral("pressure") || key == QStringLiteral("velocity")
               || key == QStringLiteral("velocityComponents") || key == QStringLiteral("vectors")
               || key == QStringLiteral("streamlines")) {
        primaryAction = QStringLiteral("Show Results View");
        requiredActionName = QStringLiteral("actionViewResults");
        if (m_resultsViewport == nullptr || !m_resultsViewport->hasOpenFoamCase()) {
            unavailableReason = QStringLiteral("Load an OpenFOAM result case first using Results → Load OpenFOAM Results.");
        }
    } else if (key == QStringLiteral("animations")) {
        primaryAction = QStringLiteral("Open Transient Animation Workspace");
        if (m_resultsViewport == nullptr || !m_resultsViewport->hasOpenFoamCase()
            || m_resultsViewport->timeStepCount() < 2) {
            unavailableReason = QStringLiteral("Load a transient OpenFOAM case with at least two actual saved result times.");
        }
    }

    bool actionEnabled = !primaryAction.isEmpty();
    if (!requiredActionName.isEmpty()) {
        if (auto* action = findChild<QAction*>(requiredActionName)) {
            actionEnabled = action->isEnabled();
            if (!actionEnabled) unavailableReason = action->toolTip();
        } else {
            actionEnabled = false;
            unavailableReason = QStringLiteral("The corresponding workflow action is unavailable.");
        }
    }
    m_propertiesPanel->setPrimaryAction(primaryAction, actionEnabled, unavailableReason);
}

void MainWindow::createProject()
{
    if (m_shipMesherProcess != nullptr && m_shipMesherProcess->state() != QProcess::NotRunning) {
        QMessageBox::information(this, QStringLiteral("ShipMesher Is Running"),
            QStringLiteral("Wait for ShipMesher to finish or cancel its generation before switching projects."));
        return;
    }

    QString defaultParent = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (defaultParent.isEmpty()) {
        defaultParent = QDir::homePath();
    }
    defaultParent += QStringLiteral("/CFDWorkbenchProjects");

    ProjectDialog dialog(defaultParent, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const QString name = dialog.projectName();
    const QString parent = dialog.parentDirectory();
    if (name.isEmpty() || parent.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Create Project"),
                             QStringLiteral("Enter a project name and choose a parent directory."));
        return;
    }
    if (!promptToSaveProjectChanges()) {
        return;
    }

    const auto projectDirectory = fileSystemPath(parent) / fileSystemPath(name);
    try {
        auto project = m_projectStore.create(projectDirectory,
                                             name.toUtf8().toStdString(),
                                             dialog.description().toUtf8().toStdString());
        m_activeProject = std::move(project);
        clearImportedModelState();
        m_autosaveWritten = false;
        addRecentProject(pathString(m_activeProject->configuration_file));
        updateProjectUi();
        appendConsoleMessage(QStringLiteral("Created project '%1' at %2.")
                                 .arg(name, pathString(m_activeProject->directory)));
        statusBar()->showMessage(QStringLiteral("Project created: %1").arg(name), 5000);
    } catch (const std::exception& error) {
        QMessageBox::critical(this, QStringLiteral("Project Creation Failed"),
                              QString::fromUtf8(error.what()));
        appendConsoleMessage(QStringLiteral("Project creation failed: %1").arg(QString::fromUtf8(error.what())));
    }
}

void MainWindow::openProject()
{
    const QString startDirectory = m_activeProject
        ? pathString(m_activeProject->directory)
        : QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString configuration = QFileDialog::getOpenFileName(
        this, QStringLiteral("Open CFD Workbench Project"), startDirectory,
        QStringLiteral("CFD Workbench Projects (*.cfdw);;All Files (*.*)"));
    if (!configuration.isEmpty()) {
        openProjectFile(configuration);
    }
}

void MainWindow::openProjectFile(const QString& configurationFile)
{
    if (m_shipMesherProcess != nullptr && m_shipMesherProcess->state() != QProcess::NotRunning) {
        QMessageBox::information(this, QStringLiteral("ShipMesher Is Running"),
            QStringLiteral("Wait for ShipMesher to finish or cancel its generation before switching projects."));
        return;
    }

    if (!promptToSaveProjectChanges()) {
        return;
    }
    try {
        auto opened = m_projectStore.open(fileSystemPath(configurationFile));
        handleAutosaveRecovery(opened);
        m_autosaveWritten = m_projectStore.hasRecoverableAutosave(opened.project);
        m_activeProject = std::move(opened.project);
        clearImportedModelState();
        restoreProjectWorkspace();
        addRecentProject(pathString(m_activeProject->configuration_file));
        updateProjectUi();
        for (const auto& warning : opened.warnings) {
            appendConsoleMessage(QString::fromUtf8(warning.c_str()));
        }
        appendConsoleMessage(QStringLiteral("Opened project '%1' from %2.")
                                 .arg(QString::fromUtf8(m_activeProject->metadata.name.c_str()),
                                      pathString(m_activeProject->configuration_file)));
        statusBar()->showMessage(QStringLiteral("Project opened successfully"), 5000);
    } catch (const std::exception& error) {
        QMessageBox::critical(this, QStringLiteral("Cannot Open Project"),
                              QString::fromUtf8(error.what()));
        appendConsoleMessage(QStringLiteral("Project open failed: %1").arg(QString::fromUtf8(error.what())));
    }
}

void MainWindow::saveProject()
{
    if (!m_activeProject) {
        return;
    }
    try {
        m_projectStore.save(*m_activeProject);
        m_autosaveWritten = false;
        updateProjectUi();
        appendConsoleMessage(QStringLiteral("Saved project '%1'.")
                                 .arg(QString::fromUtf8(m_activeProject->metadata.name.c_str())));
        statusBar()->showMessage(QStringLiteral("Project saved"), 3000);
    } catch (const std::exception& error) {
        QMessageBox::critical(this, QStringLiteral("Save Project Failed"),
                              QString::fromUtf8(error.what()));
        appendConsoleMessage(QStringLiteral("Project save failed: %1").arg(QString::fromUtf8(error.what())));
    }
}


void MainWindow::convertPlanarMeshTo3D()
{
    if (!m_activeProject || !m_currentMesh || m_currentMesh->topological_dimension != 2) {
        QMessageBox::information(this, QStringLiteral("2D-to-3D Mesh Conversion"),
            QStringLiteral("Load a planar 2D Gmsh mesh in an active project before running this operation."));
        return;
    }
    if (m_activeProject->metadata.engineering_model.empty()) {
        QMessageBox::information(this, QStringLiteral("Engineering Model Required"),
            QStringLiteral("Configure the fluid material, physical surface region and boundary-curve conditions first."));
        configurePhysics();
        if (!m_activeProject || m_activeProject->metadata.engineering_model.empty()) return;
    }

    try {
        const auto model = cfdworkbench::physics::deserializeEngineeringModelConfiguration(
            m_activeProject->metadata.engineering_model);
        const auto issues = cfdworkbench::physics::validateEngineeringModelConfiguration(*m_currentMesh, model);
        if (!issues.empty()) {
            QString details;
            for (const auto& issue : issues) details += QString::fromUtf8(issue.c_str()) + QLatin1Char('\n');
            QMessageBox::warning(this, QStringLiteral("2D Engineering Model Needs Attention"),
                QStringLiteral("Correct the Physics configuration before converting the mesh.\n\n%1").arg(details.trimmed()));
            return;
        }

        bool accepted = false;
        const double thickness = QInputDialog::getDouble(
            this, QStringLiteral("Convert Planar Mesh to 3D"),
            QStringLiteral("Extrusion thickness along +Z [m].\n\n"
                           "For a conventional 2D OpenFOAM case, the conversion creates one cell through this thickness and a frontAndBack empty patch."),
            1.0, 1.0e-9, 1.0e6, 9, &accepted);
        if (!accepted) return;

        const auto projectRoot = m_activeProject->directory;
        const auto meshDirectory = projectRoot / "mesh";
        std::filesystem::create_directories(meshDirectory);
        const auto convertedMesh = meshDirectory / "OpenFOAM_2D_Extruded.msh";
        const auto metadataFile = meshDirectory / ".openfoam_2d_extrusion.ini";
        const auto conversion = cfdworkbench::openfoam::TwoDMeshExtruder::extrude(
            *m_currentMesh, model, thickness, convertedMesh);

        const QString sourcePath = QFileInfo(pathString(m_currentMesh->source_path)).canonicalFilePath().isEmpty()
            ? QFileInfo(pathString(m_currentMesh->source_path)).absoluteFilePath()
            : QFileInfo(pathString(m_currentMesh->source_path)).canonicalFilePath();
        const QFileInfo sourceInfo(sourcePath);
        QSettings metadata(pathString(metadataFile), QSettings::IniFormat);
        metadata.setFallbacksEnabled(false);
        metadata.setValue(QStringLiteral("formatVersion"), 1);
        metadata.setValue(QStringLiteral("sourceMeshPath"), sourcePath);
        metadata.setValue(QStringLiteral("sourceMeshSize"), static_cast<qulonglong>(sourceInfo.size()));
        metadata.setValue(QStringLiteral("sourceMeshModifiedMs"), sourceInfo.lastModified().toUTC().toMSecsSinceEpoch());
        metadata.setValue(QStringLiteral("extrusionThickness"), thickness);
        metadata.setValue(QStringLiteral("extrudedMeshRelativePath"), QStringLiteral("mesh/OpenFOAM_2D_Extruded.msh"));
        metadata.setValue(QStringLiteral("extrudedEngineeringModel"),
            QString::fromStdString(cfdworkbench::physics::serializeEngineeringModelConfiguration(
                conversion.extrudedEngineeringModel)));
        metadata.sync();
        if (metadata.status() != QSettings::NoError || !std::filesystem::is_regular_file(convertedMesh)) {
            throw std::runtime_error("The extruded mesh was created, but its project conversion metadata could not be saved.");
        }

        appendConsoleMessage(QStringLiteral("Mesh conversion completed: planar 2D mesh extruded to %1 with one cell through %2 m. The source mesh is unchanged.")
            .arg(pathString(convertedMesh)).arg(thickness, 0, 'g', 9));
        appendConsoleMessage(QStringLiteral("The converted mesh is saved in the project Mesh directory. Generate OpenFOAM Case will consume this saved mesh and will not ask for the extrusion thickness again."));
        m_activeProject->dirty = true;
        saveProject();
        statusBar()->showMessage(QStringLiteral("2D mesh converted and saved"), 7000);
        refreshTreePresentation();
        QMessageBox::information(this, QStringLiteral("2D Mesh Conversion Complete"),
            QStringLiteral("The planar mesh has been extruded and saved.\n\nMesh: %1\nThickness: %2 m\n\nNext: configure Solution and Monitors, then Generate OpenFOAM Case.")
                .arg(pathString(convertedMesh)).arg(thickness, 0, 'g', 9));
    } catch (const std::exception& error) {
        const QString message = QString::fromUtf8(error.what());
        appendConsoleMessage(QStringLiteral("2D-to-3D mesh conversion failed: %1").arg(message));
        QMessageBox::warning(this, QStringLiteral("2D Mesh Conversion Failed"), message);
    }
}

void MainWindow::generateShipMesherCase()
{
    if (!m_activeProject) {
        QMessageBox::information(this, QStringLiteral("ShipMesher"),
            QStringLiteral("Create or open a CFD Workbench project before generating a ship mesh case."));
        return;
    }
    if (m_shipMesherProcess != nullptr && m_shipMesherProcess->state() != QProcess::NotRunning) {
        QMessageBox::information(this, QStringLiteral("ShipMesher"),
            QStringLiteral("A ShipMesher generation process is already running."));
        return;
    }
    // CAD meshing is upstream of CFD physics. Do not request or serialize
    // simulation dictionaries here; the completed polyMesh will be imported
    // into the project before the shared Physics/case-generation workflow.

    QString toolDirectory = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("tools/ShipMesher"));
    if (!QFileInfo(QDir(toolDirectory).filePath(QStringLiteral("main.py"))).isFile()) {
        toolDirectory = QDir::current().filePath(QStringLiteral("tools/ShipMesher"));
    }
    const QString mainScript = QDir(toolDirectory).filePath(QStringLiteral("main.py"));
    const QString baseConfigPath = QDir(toolDirectory).filePath(QStringLiteral("configs/current_ship.json"));
    const QString requirementsPath = QDir(toolDirectory).filePath(QStringLiteral("requirements.txt"));
    if (!QFileInfo(mainScript).isFile() || !QFileInfo(baseConfigPath).isFile()) {
        QMessageBox::critical(this, QStringLiteral("ShipMesher Not Installed"),
            QStringLiteral("The bundled ShipMesher files were not found. Expected:\n%1\n\nRebuild/reinstall CFDWorkbench with the tools/ShipMesher runtime folder deployed.")
                .arg(toolDirectory));
        return;
    }

    ShipMesherSettings initial;
    if (!m_importedGeometryFile.isEmpty()
        && (m_importedGeometryFile.endsWith(QStringLiteral(".step"), Qt::CaseInsensitive)
            || m_importedGeometryFile.endsWith(QStringLiteral(".stp"), Qt::CaseInsensitive))) {
        initial.stepFile = m_importedGeometryFile;
    } else {
        initial.stepFile = QDir(toolDirectory).filePath(QStringLiteral("test_geometry/ship_cfd.stp"));
    }
    // Keep CAD meshing inputs in a dedicated mesh workspace. The final solver
    // case is generated later under case/ by CaseGenerationWorkflow.
    QString suggestedCase = pathString(m_activeProject->directory / "mesh" / "ShipMesherWorkspace");
    if (QFileInfo::exists(suggestedCase) && !QDir(suggestedCase).isEmpty()) {
        int suffix = 2;
        do {
            suggestedCase = pathString(m_activeProject->directory / "mesh" /
                fileSystemPath(QStringLiteral("ShipMesherWorkspace_%1").arg(suffix++)));
        } while (QFileInfo::exists(suggestedCase) && suffix < 1000);
    }
    initial.outputDirectory = suggestedCase;
    initial.pythonExecutable = discoverShipMesherPython();

    ShipMesherDialog dialog(initial, this);
    if (dialog.exec() != QDialog::Accepted) return;
    const ShipMesherSettings selected = dialog.settings();
    if (selected.stepFile.isEmpty() || !QFileInfo(selected.stepFile).isFile()) {
        QMessageBox::warning(this, QStringLiteral("ShipMesher Input"),
            QStringLiteral("Select an existing STEP file."));
        return;
    }
    if (selected.outputDirectory.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("ShipMesher Output"),
            QStringLiteral("Select a new output case directory."));
        return;
    }
    if (selected.pythonExecutable.isEmpty() || !QFileInfo(selected.pythonExecutable).isFile()) {
        const QString setupScript = QDir(toolDirectory).filePath(QStringLiteral("setup_python.ps1"));
        QMessageBox::warning(this, QStringLiteral("Python Interpreter Required"),
            QStringLiteral("ShipMesher requires a clean 64-bit CPython 3.10, 3.11, 3.12 or 3.13 environment.\n\n"
                           "The setup script automatically selects an installed compatible Python; run it here:\n%1")
                .arg(setupScript));
        return;
    }
    const QString pythonEnvironmentError = validateShipMesherPython(
        QFileInfo(selected.pythonExecutable).absoluteFilePath());
    if (!pythonEnvironmentError.isEmpty()) {
        const QString setupScript = QDir(toolDirectory).filePath(QStringLiteral("setup_python.ps1"));
        QMessageBox::critical(this, QStringLiteral("ShipMesher Python Environment Is Not Ready"),
            QStringLiteral("The selected interpreter cannot run ShipMesher.\n\n%1\n\n"
                           "This check loads CadQuery, NumPy, trimesh and pyparsing before any case files are created.\n\n"
                           "Run the bundled setup script to create/repair an isolated environment with an installed compatible Python 3.10-3.13, then select its python.exe:\n%2")
                .arg(pythonEnvironmentError, setupScript));
        appendConsoleMessage(QStringLiteral("ShipMesher Python preflight failed: %1").arg(pythonEnvironmentError));
        return;
    }
    const QFileInfo outputInfo(selected.outputDirectory);
    if (outputInfo.exists() && (!outputInfo.isDir() || !QDir(selected.outputDirectory).isEmpty())) {
        QMessageBox::warning(this, QStringLiteral("Output Directory Is Not Empty"),
            QStringLiteral("ShipMesher will not overwrite an existing case. Choose a new, empty directory:\n%1")
                .arg(selected.outputDirectory));
        return;
    }
    if (!(selected.xMax > selected.xMin && selected.yMax > selected.yMin
          && selected.zMax > selected.zMin && selected.waterline > selected.zMin
          && selected.waterline < selected.zMax)) {
        QMessageBox::warning(this, QStringLiteral("Invalid Ship Domain"),
            QStringLiteral("Every domain maximum must be greater than its minimum, and the waterline must lie strictly between Z-min and Z-max."));
        return;
    }

    QFile baseConfig(baseConfigPath);
    if (!baseConfig.open(QIODevice::ReadOnly)) {
        QMessageBox::critical(this, QStringLiteral("ShipMesher Configuration"),
            QStringLiteral("Cannot read the bundled configuration: %1").arg(baseConfig.errorString()));
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument configDocument = QJsonDocument::fromJson(baseConfig.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !configDocument.isObject()) {
        QMessageBox::critical(this, QStringLiteral("ShipMesher Configuration"),
            QStringLiteral("The bundled ShipMesher configuration is invalid: %1").arg(parseError.errorString()));
        return;
    }

    QJsonObject config = configDocument.object();
    QJsonObject geometry = config.value(QStringLiteral("geometry")).toObject();
    geometry.insert(QStringLiteral("step_file"), QFileInfo(selected.stepFile).absoluteFilePath());
    geometry.insert(QStringLiteral("step_scale_to_m"), selected.stepScaleToMetres);
    config.insert(QStringLiteral("geometry"), geometry);

    QJsonObject domain = config.value(QStringLiteral("domain")).toObject();
    QJsonObject bounds = domain.value(QStringLiteral("bounds_m")).toObject();
    bounds.insert(QStringLiteral("x_min"), selected.xMin);
    bounds.insert(QStringLiteral("x_max"), selected.xMax);
    bounds.insert(QStringLiteral("y_min"), selected.yMin);
    bounds.insert(QStringLiteral("y_max"), selected.yMax);
    bounds.insert(QStringLiteral("z_min"), selected.zMin);
    bounds.insert(QStringLiteral("z_max"), selected.zMax);
    domain.insert(QStringLiteral("bounds_m"), bounds);
    domain.insert(QStringLiteral("waterline_z_m"), selected.waterline);
    config.insert(QStringLiteral("domain"), domain);

    QJsonObject mesh = config.value(QStringLiteral("mesh")).toObject();
    mesh.insert(QStringLiteral("preset"), selected.preset);
    QJsonObject layers = mesh.value(QStringLiteral("layers")).toObject();
    layers.insert(QStringLiteral("enabled"), selected.layersEnabled);
    layers.insert(QStringLiteral("n_surface_layers"), selected.layerCount);
    layers.insert(QStringLiteral("first_layer_thickness_m"), selected.firstLayerThickness);
    layers.insert(QStringLiteral("expansion_ratio"), selected.expansionRatio);
    layers.insert(QStringLiteral("min_thickness_m"), selected.minimumLayerThickness);
    mesh.insert(QStringLiteral("layers"), layers);
    config.insert(QStringLiteral("mesh"), mesh);
    config.insert(QStringLiteral("output_case_dir"), QFileInfo(selected.outputDirectory).absoluteFilePath());

    QJsonObject run = config.value(QStringLiteral("run")).toObject();
    run.insert(QStringLiteral("run_openfoam"), false);
    config.insert(QStringLiteral("run"), run);

    const QString configDirectory = pathString(m_activeProject->directory / "mesh");
    if (!QDir().mkpath(configDirectory)) {
        QMessageBox::critical(this, QStringLiteral("ShipMesher Configuration"),
            QStringLiteral("Cannot create the project's Mesh directory:\n%1").arg(configDirectory));
        return;
    }
    const QString configPath = QDir(configDirectory).filePath(
        QStringLiteral("ShipMesher_%1.json").arg(QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd_HHmmss"))));
    QSaveFile configFile(configPath);
    if (!configFile.open(QIODevice::WriteOnly)) {
        QMessageBox::critical(this, QStringLiteral("ShipMesher Configuration"),
            QStringLiteral("Cannot save the ShipMesher configuration: %1").arg(configFile.errorString()));
        return;
    }
    const QByteArray configBytes = QJsonDocument(config).toJson(QJsonDocument::Indented);
    if (configFile.write(configBytes) != configBytes.size() || !configFile.commit()) {
        QMessageBox::critical(this, QStringLiteral("ShipMesher Configuration"),
            QStringLiteral("Could not safely save the ShipMesher configuration: %1").arg(configFile.errorString()));
        return;
    }

    m_shipMesherCaseDirectory = QFileInfo(selected.outputDirectory).absoluteFilePath();
    m_shipMesherStandardError.clear();
    m_shipMesherStdoutBuffer.clear();
    auto* process = new QProcess(this);
    m_shipMesherProcess = process;
    process->setWorkingDirectory(toolDirectory);
    process->setProgram(QFileInfo(selected.pythonExecutable).absoluteFilePath());
    process->setArguments({mainScript, QStringLiteral("--config"), configPath,
                           QStringLiteral("--output-dir"), m_shipMesherCaseDirectory,
                           QStringLiteral("--json-events")});
    process->setProcessChannelMode(QProcess::SeparateChannels);

    m_shipMesherProgressDialog = new QProgressDialog(
        QStringLiteral("Preparing STEP geometry and generating ship meshing dictionaries…"),
        QStringLiteral("Cancel generation"), 0, 0, this);
    m_shipMesherProgressDialog->setWindowTitle(QStringLiteral("ShipMesher (Beta)"));
    m_shipMesherProgressDialog->setWindowModality(Qt::WindowModal);
    m_shipMesherProgressDialog->setMinimumDuration(0);
    connect(m_shipMesherProgressDialog, &QProgressDialog::canceled, this, [process]() {
        if (process->state() != QProcess::NotRunning) process->kill();
    });

    auto consumeOutput = [this, process]() {
        m_shipMesherStdoutBuffer += QString::fromUtf8(process->readAllStandardOutput());
        for (;;) {
            const qsizetype newline = m_shipMesherStdoutBuffer.indexOf(QLatin1Char('\n'));
            if (newline < 0) break;
            const QString line = m_shipMesherStdoutBuffer.left(newline).trimmed();
            m_shipMesherStdoutBuffer.remove(0, newline + 1);
            if (line.isEmpty()) continue;
            QJsonParseError lineError;
            const auto eventDocument = QJsonDocument::fromJson(line.toUtf8(), &lineError);
            if (lineError.error == QJsonParseError::NoError && eventDocument.isObject()) {
                const QJsonObject event = eventDocument.object();
                const QString eventType = event.value(QStringLiteral("event")).toString();
                if (eventType == QStringLiteral("stage")) {
                    const QString stage = event.value(QStringLiteral("name")).toString();
                    appendConsoleMessage(QStringLiteral("[ShipMesher] %1").arg(stage));
                    statusBar()->showMessage(QStringLiteral("ShipMesher: %1").arg(stage));
                    if (m_shipMesherProgressDialog != nullptr)
                        m_shipMesherProgressDialog->setLabelText(QStringLiteral("ShipMesher stage: %1").arg(stage));
                } else if (eventType == QStringLiteral("complete")) {
                    appendConsoleMessage(QStringLiteral("[ShipMesher] Geometry and OpenFOAM mesh dictionaries generated."));
                } else {
                    appendConsoleMessage(QStringLiteral("[ShipMesher] %1").arg(line));
                }
            } else {
                appendConsoleMessage(QStringLiteral("[ShipMesher] %1").arg(line));
            }
        }
    };
    connect(process, &QProcess::readyReadStandardOutput, this, consumeOutput);
    connect(process, &QProcess::readyReadStandardError, this, [this, process]() {
        const QString text = QString::fromUtf8(process->readAllStandardError());
        if (text.isEmpty()) return;
        m_shipMesherStandardError += text;
        appendConsoleMessage(QStringLiteral("[ShipMesher stderr] %1").arg(text.trimmed()));
    });
    connect(process, &QProcess::errorOccurred, this, [this, process, requirementsPath](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        const QString message = process->errorString();
        if (m_shipMesherProgressDialog != nullptr) {
            m_shipMesherProgressDialog->reset();
            m_shipMesherProgressDialog->deleteLater();
            m_shipMesherProgressDialog = nullptr;
        }
        appendConsoleMessage(QStringLiteral("ShipMesher could not start: %1").arg(message));
        QMessageBox::critical(this, QStringLiteral("ShipMesher Failed to Start"),
            QStringLiteral("Could not launch the selected Python interpreter.\n\n%1\n\nInstall the dependencies with:\npython -m pip install -r \"%2\"")
                .arg(message, requirementsPath));
        if (m_shipMesherProcess == process) m_shipMesherProcess = nullptr;
        process->deleteLater();
        if (auto* action = findChild<QAction*>(QStringLiteral("actionGenerateShipMesherCase"))) action->setEnabled(m_activeProject.has_value());
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
        [this, process, consumeOutput, requirementsPath](int exitCode, QProcess::ExitStatus exitStatus) {
            consumeOutput();
            const QString trailing = m_shipMesherStdoutBuffer.trimmed();
            if (!trailing.isEmpty()) appendConsoleMessage(QStringLiteral("[ShipMesher] %1").arg(trailing));
            m_shipMesherStdoutBuffer.clear();
            if (m_shipMesherProgressDialog != nullptr) {
                m_shipMesherProgressDialog->setValue(1);
                m_shipMesherProgressDialog->deleteLater();
                m_shipMesherProgressDialog = nullptr;
            }
            const QString caseDirectory = m_shipMesherCaseDirectory;
            const QString errorText = m_shipMesherStandardError.trimmed();
            if (m_shipMesherProcess == process) m_shipMesherProcess = nullptr;
            process->deleteLater();
            if (auto* action = findChild<QAction*>(QStringLiteral("actionGenerateShipMesherCase"))) action->setEnabled(m_activeProject.has_value());

            if (exitStatus != QProcess::NormalExit || exitCode != 0) {
                const QString detail = errorText.isEmpty()
                    ? QStringLiteral("ShipMesher exited with code %1.").arg(exitCode) : errorText;
                appendConsoleMessage(QStringLiteral("ShipMesher failed: %1").arg(detail));
                QMessageBox::critical(this, QStringLiteral("ShipMesher Generation Failed"),
                    QStringLiteral("ShipMesher could not generate the case.\n\n%1\n\nCheck the Python environment and install the bundled requirements:\npython -m pip install -r \"%2\"")
                        .arg(detail, requirementsPath));
                return;
            }

            if (!m_activeProject) {
                appendConsoleMessage(QStringLiteral("ShipMesher completed, but no project is active; the generated case remains at %1 and was not registered.").arg(caseDirectory));
                QMessageBox::warning(this, QStringLiteral("ShipMesher Case Not Registered"),
                    QStringLiteral("Generation completed, but no active project is available to register the case. The generated files remain at:\n%1").arg(caseDirectory));
                return;
            }
            const QDir generated(caseDirectory);
            const QString blockMeshDict = generated.filePath(QStringLiteral("system/blockMeshDict"));
            const QString snappyDict = generated.filePath(QStringLiteral("system/snappyHexMeshDict"));
            const QString hullStl = generated.filePath(QStringLiteral("constant/triSurface/hull.stl"));
            if (!QFileInfo(blockMeshDict).isFile() || !QFileInfo(snappyDict).isFile() || !QFileInfo(hullStl).isFile()) {
                QMessageBox::critical(this, QStringLiteral("ShipMesher Output Validation Failed"),
                    QStringLiteral("The generator returned success, but one or more required outputs are missing:\n%1\n%2\n%3")
                        .arg(blockMeshDict, snappyDict, hullStl));
                return;
            }
            try {
                // A mesh-preparation workspace contains only source-specific
                // meshing dictionaries and a minimal utility controlDict. The
                // Physics/solution settings are serialized later, once the
                // final polyMesh and its actual patches are known.
                (void)cfdworkbench::openfoam::OpenFoamCaseScaffoldGenerator::initializeMeshPreparationWorkspace(
                    fileSystemPath(caseDirectory));

                try {
                    m_activeProject->metadata.mesh_workspace =
                        cfdworkbench::core::makeWorkspaceAssetReference(
                            m_activeProject->directory, fileSystemPath(caseDirectory));
                } catch (const std::exception&) {
                    m_activeProject->metadata.mesh_workspace.clear();
                    appendConsoleMessage(QStringLiteral("ShipMesher workspace is outside the project directory; it remains selected for this session but will not be restored automatically after reopening the project."));
                }
                // A new meshing source invalidates mesh-bound Physics data and
                // must not be represented as an active solver case.
                m_activeProject->metadata.active_case.clear();
                m_activeProject->metadata.physics_case.clear();
                m_activeProject->metadata.engineering_model.clear();
                m_activeProject->metadata.physics_summary.clear();
                m_physicsConfigurationSummary.clear();
                m_currentMesh.reset();
                if (m_viewport != nullptr) m_viewport->setMesh({});
                if (m_simulationTree != nullptr) m_simulationTree->setBoundaryPatches({});
                m_physicsConfigurationCase = caseDirectory;
                m_monitoringCaseDirectory.clear();
                m_activeProject->dirty = true;
                saveProject();
                appendConsoleMessage(QStringLiteral("ShipMesher mesh-preparation workspace registered: %1").arg(caseDirectory));
                appendConsoleMessage(QStringLiteral("No CFD physics or numerical dictionaries were generated. The workspace is separate from the final solver case; project settings will be serialized by Generate OpenFOAM Case after the resulting polyMesh is imported."));
                refreshTreePresentation();
                statusBar()->showMessage(QStringLiteral("ShipMesher mesh workspace created"), 10000);
                QMessageBox::information(this, QStringLiteral("ShipMesher Mesh Workspace Created"),
                    QStringLiteral("CAD meshing workspace generated.\n\nWorkspace:\n%1\n\nNext steps:\n1. Run blockMesh.\n2. Run surfaceFeatureExtract if required.\n3. Run snappyHexMesh.\n4. Run checkMesh.\n5. The resulting polyMesh is imported into the viewport automatically.\n6. Configure Physics and Solution, then use the single Generate OpenFOAM Case action.\n\nThis workspace is not a CFD solver case; no simulation dictionaries were initialized from project settings.")
                        .arg(caseDirectory));
            } catch (const std::exception& error) {
                const QString message = QString::fromUtf8(error.what());
                appendConsoleMessage(QStringLiteral("ShipMesher mesh-workspace initialization/registration failed: %1").arg(message));
                QMessageBox::critical(this, QStringLiteral("ShipMesher Mesh Workspace Registration Failed"), message);
            }
        });

    if (auto* action = findChild<QAction*>(QStringLiteral("actionGenerateShipMesherCase"))) action->setEnabled(false);
    appendConsoleMessage(QStringLiteral("Starting ShipMesher for STEP geometry %1.").arg(selected.stepFile));
    appendConsoleMessage(QStringLiteral("ShipMesher configuration saved at %1.").arg(configPath));
    statusBar()->showMessage(QStringLiteral("Starting ShipMesher…"));
    process->start();
}

void MainWindow::generateOpenFoamCase()
{
    if (!m_activeProject) {
        QMessageBox::information(this, QStringLiteral("Generate OpenFOAM Case"),
                                 QStringLiteral("Create or open a CFD project before generating a case."));
        return;
    }

    const std::string selectedPhysicsModel = m_activeProject->metadata.physics_model.empty()
        ? std::string("singlePhase") : m_activeProject->metadata.physics_model;
    // Never silently interpret an unknown or future physics model as
    // single-phase. Adding a model must include an explicit case-workflow
    // serializer before the GUI is allowed to generate a native case.
    if (selectedPhysicsModel != "singlePhase"
        && selectedPhysicsModel != "vof"
        && selectedPhysicsModel != "eulerian") {
        QMessageBox::critical(this, QStringLiteral("Unsupported Physics Model"),
            QStringLiteral("The project selects an unsupported physics model ('%1'). No case was generated. Update the project to a supported model or install the matching case-generation module.")
                .arg(QString::fromStdString(selectedPhysicsModel)));
        return;
    }
    const bool useVofModel = selectedPhysicsModel == "vof";
    const bool useEulerianModel = selectedPhysicsModel == "eulerian";
    const bool useMultiphaseModel = useVofModel || useEulerianModel;

    if (m_activeProject->metadata.simulation_setup.empty()) {
        QMessageBox::information(this, QStringLiteral("Project Simulation Setup Required"),
            QStringLiteral("Configure the project-level runtime controls, numerical schemes, solution controls, monitors and parallel settings before generating the OpenFOAM case. These settings will be written once during case generation."));
        configureProjectSimulationSetup(-1, true);
        if (!m_activeProject || m_activeProject->metadata.simulation_setup.empty()) return;
    }

    // This action consumes a prepared project mesh and saved project settings.
    // Only source preparation remains specific: planar Gmsh input must already
    // have its 2D-to-3D extrusion, while imported Gmsh 3D/native polyMesh input
    // proceeds directly. CAD/snappyHexMesh workspaces are meshing-only folders;
    // their resulting polyMesh is imported before entering this workflow.
    if (useMultiphaseModel && (!m_currentMesh
        || (m_currentMesh->topological_dimension != 2 && m_currentMesh->topological_dimension != 3))) {
        QMessageBox::warning(this, QStringLiteral("Multiphase Mesh Required"),
            QStringLiteral("Load a supported 2D or 3D mesh. Gmsh 2D meshes require the saved 2D-to-3D extrusion; Gmsh 3D and OpenFOAM polyMesh inputs can proceed directly. The selected model will never fall back to the single-phase generator."));
        return;
    }

    const auto confirmCaseRefresh = [this](const std::filesystem::path& targetDirectory) {
        const auto marker = targetDirectory / ".cfdworkbench-generated";
        const auto vofMarker = targetDirectory / ".cfdworkbench-vof-generated";
        const auto eulerianMarker = targetDirectory / ".cfdworkbench-eulerian-generated";
        if (!std::filesystem::is_regular_file(marker)
            && !std::filesystem::is_regular_file(vofMarker)
            && !std::filesystem::is_regular_file(eulerianMarker)) return true;
        const auto answer = QMessageBox::warning(this,
            QStringLiteral("Regenerate Existing OpenFOAM Case"),
            QStringLiteral("A case already exists at this location. Explicit regeneration will rebuild the generated solver dictionaries and initial fields from the project's saved pre-generation configuration. Native edits to generated files may therefore be replaced.\n\n"
                           "User-added files and directories are preserved where possible. Existing time directories, postProcessing and processor directories are preserved only when the source mesh and physical patch/cell-zone contracts are unchanged. A changed mesh contract invalidates the old polyMesh and mesh-dependent results.\n\n"
                           "After generation, edit the native OpenFOAM case files directly. Project settings will not automatically synchronize over those native edits. Continue with this explicit regeneration?"),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        return answer == QMessageBox::Yes;
    };

    if (m_currentMesh && m_currentMesh->topological_dimension == 2) {
        if (m_activeProject->metadata.engineering_model.empty()) {
            QMessageBox::information(this, QStringLiteral("2D Engineering Model Required"),
                QStringLiteral("Configure the fluid material, physical surface regions and boundary-curve conditions before generating the OpenFOAM case."));
            configurePhysics();
            if (!m_activeProject || m_activeProject->metadata.engineering_model.empty()) return;
        }

        try {
            const auto sourceModel = cfdworkbench::physics::deserializeEngineeringModelConfiguration(
                m_activeProject->metadata.engineering_model);
            const auto modelIssues = cfdworkbench::physics::validateEngineeringModelConfiguration(*m_currentMesh, sourceModel);
            if (!modelIssues.empty()) {
                QString details;
                for (const auto& issue : modelIssues) details += QString::fromUtf8(issue.c_str()) + QLatin1Char('\n');
                QMessageBox::warning(this, QStringLiteral("2D Engineering Model Needs Attention"),
                    QStringLiteral("The saved engineering setup does not match the currently loaded 2D Gmsh mesh. Reopen Physics Setup and correct it before case generation.\n\n%1").arg(details.trimmed()));
                return;
            }

            const auto projectRoot = m_activeProject->directory;
            const auto metadataFile = projectRoot / "mesh" / ".openfoam_2d_extrusion.ini";
            const auto defaultConvertedMesh = projectRoot / "mesh" / "OpenFOAM_2D_Extruded.msh";
            if (!std::filesystem::is_regular_file(metadataFile) || !std::filesystem::is_regular_file(defaultConvertedMesh)) {
                QMessageBox::information(this, QStringLiteral("Mesh Conversion Required"),
                    QStringLiteral("The planar mesh must first be converted in the Mesh workflow.\n\nUse Mesh → Convert 2D Mesh to 3D Extruded Mesh. The conversion settings and converted mesh are saved in the project; case generation will not repeat this operation."));
                return;
            }

            QSettings conversionMetadata(pathString(metadataFile), QSettings::IniFormat);
            conversionMetadata.setFallbacksEnabled(false);
            const QString storedSource = conversionMetadata.value(QStringLiteral("sourceMeshPath")).toString();
            const QFileInfo currentSourceInfo(pathString(m_currentMesh->source_path));
            const QString currentSource = currentSourceInfo.canonicalFilePath().isEmpty()
                ? currentSourceInfo.absoluteFilePath() : currentSourceInfo.canonicalFilePath();
            const auto currentSize = static_cast<qulonglong>(currentSourceInfo.size());
            const auto currentModified = currentSourceInfo.lastModified().toUTC().toMSecsSinceEpoch();
            if (storedSource != currentSource
                || conversionMetadata.value(QStringLiteral("sourceMeshSize")).toULongLong() != currentSize
                || conversionMetadata.value(QStringLiteral("sourceMeshModifiedMs")).toLongLong() != currentModified) {
                QMessageBox::warning(this, QStringLiteral("Converted Mesh Is Out of Date"),
                    QStringLiteral("The source 2D mesh has changed since the saved extrusion was created. Re-run Mesh → Convert 2D Mesh to 3D Extruded Mesh before generating the case."));
                return;
            }

            const QString serializedExtrudedModel = conversionMetadata.value(QStringLiteral("extrudedEngineeringModel")).toString();
            if (serializedExtrudedModel.isEmpty()) {
                QMessageBox::warning(this, QStringLiteral("Mesh Conversion Metadata Missing"),
                    QStringLiteral("The saved extrusion does not contain its converted engineering model. Re-run the Mesh conversion operation."));
                return;
            }
            const auto extrudedModel = cfdworkbench::physics::deserializeEngineeringModelConfiguration(
                serializedExtrudedModel.toStdString());
            auto extrudedMeshLoad = cfdworkbench::mesh::readGmsh(defaultConvertedMesh);
            if (extrudedMeshLoad.mesh.topological_dimension != 3) {
                throw std::runtime_error("The saved 2D extrusion file is not a three-dimensional Gmsh mesh. Re-run the Mesh conversion operation.");
            }
            const double extrusionThickness = conversionMetadata.value(QStringLiteral("extrusionThickness"), 0.0).toDouble();
            if (!std::isfinite(extrusionThickness) || extrusionThickness <= 0.0)
                throw std::runtime_error("The saved 2D extrusion thickness is invalid. Re-run the Mesh conversion operation.");

            cfdworkbench::physics::MultiphaseModelConfiguration vofModel;
            cfdworkbench::physics::MultiphaseModelConfiguration eulerianModel;
            if (useMultiphaseModel) {
                const auto multiphaseKind = useVofModel
                    ? cfdworkbench::physics::PhysicsModelKind::VOF
                    : cfdworkbench::physics::PhysicsModelKind::Eulerian;
                const auto serializedModelSetup = serializedMultiphaseSetupForModel(
                    m_activeProject->metadata, multiphaseKind);
                if (serializedModelSetup.empty()) {
                    QMessageBox::warning(this,
                        useVofModel ? QStringLiteral("VOF Phase Properties Missing") : QStringLiteral("Eulerian Phase Properties Missing"),
                        useVofModel
                            ? QStringLiteral("Open Physics → Configure Physics and define both VOF phases before generating the case.")
                            : QStringLiteral("Open Physics → Configure Physics and define the Eulerian phases and interactions before generating the case."));
                    return;
                }
                auto savedMultiphase = cfdworkbench::physics::deserializeMultiphaseModelConfiguration(
                    serializedModelSetup);
                if ((useVofModel && savedMultiphase.model != cfdworkbench::physics::PhysicsModelKind::VOF)
                    || (useEulerianModel && savedMultiphase.model != cfdworkbench::physics::PhysicsModelKind::Eulerian)) {
                    QMessageBox::warning(this, QStringLiteral("Multiphase Setup Mismatch"),
                        QStringLiteral("The selected physics model does not match the saved phase configuration. Reopen Configure Physics and save the intended model."));
                    return;
                }
                // The Workbench's 2D extrusion is an XY plane with one cell in Z.
                // Migrate the legacy default gravity vector (0,0,-9.81) to the
                // physical in-plane vertical axis Y. User-specified in-plane
                // gravity is retained; a non-zero Z component is invalid for 2D.
                if (std::abs(savedMultiphase.gravity[0]) < 1.0e-12
                    && std::abs(savedMultiphase.gravity[1]) < 1.0e-12
                    && std::abs(savedMultiphase.gravity[2] + 9.81) < 1.0e-6) {
                    savedMultiphase.gravity = {{0.0, -9.81, 0.0}};
                }
                if (std::abs(savedMultiphase.gravity[2]) > 1.0e-9) {
                    QMessageBox::warning(this, QStringLiteral("Invalid 2D Gravity Direction"),
                        QStringLiteral("This planar case is in the XY plane and the extrusion is along Z. Set Gravity Z to zero and use X/Y for in-plane gravity."));
                    return;
                }
                if (useVofModel) {
                    const auto bounds = cfdworkbench::mesh::analyse(extrudedMeshLoad.mesh);
                    savedMultiphase.boxMinimum[2] = bounds.bounds_min.z;
                    savedMultiphase.boxMaximum[2] = bounds.bounds_max.z;
                    vofModel = std::move(savedMultiphase);
                } else {
                    eulerianModel = std::move(savedMultiphase);
                }
            }

            cfdworkbench::core::ProjectSimulationSetup projectSetup;
            if (!m_activeProject->metadata.simulation_setup.empty()) {
                projectSetup = cfdworkbench::core::deserializeProjectSimulationSetup(
                    m_activeProject->metadata.simulation_setup);
            }
            const auto setupIssues = cfdworkbench::core::validateProjectSimulationSetup(projectSetup);
            if (!setupIssues.empty()) {
                QString details;
                for (const auto& issue : setupIssues) details += QString::fromUtf8(issue.c_str()) + QLatin1Char('\n');
                QMessageBox::warning(this, QStringLiteral("Invalid Saved Solution Setup"), details.trimmed());
                return;
            }

            const QString projectName = QString::fromUtf8(m_activeProject->metadata.name.c_str());
            QString suggestedName;
            for (const QChar ch : projectName) {
                const ushort code = ch.unicode();
                const bool alnum = (code >= 'a' && code <= 'z') || (code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9');
                suggestedName += (alnum || ch == QLatin1Char('_') || ch == QLatin1Char('-')) ? ch : QLatin1Char('_');
                if (suggestedName.size() == 64) break;
            }
            if (suggestedName.isEmpty()) suggestedName = QStringLiteral("CFDCase2D");
            const auto defaultDirectory = projectRoot / "case" / "OpenFOAM14";
            ThreeDCaseGeneratorDialog dialog(defaultDirectory, suggestedName,
                extrudedModel, projectSetup, this, true);
            if (dialog.exec() != QDialog::Accepted) return;

            auto configuration = dialog.configuration();
            if (!confirmCaseRefresh(configuration.targetDirectory)) return;
            configuration.sourceMeshPath = defaultConvertedMesh;
            configuration.extrudedTwoDimensional = true;
            if (useMultiphaseModel) {
                configuration.timeMode = cfdworkbench::openfoam::CaseTimeMode::Transient;
                configuration.pressureVelocityCoupling = cfdworkbench::openfoam::PressureVelocityCoupling::PIMPLE;
                configuration.adjustTimeStep = true;
                configuration.maxCo = std::min(configuration.maxCo, 0.5);
                configuration.nOuterCorrectors = std::max(1U, configuration.nOuterCorrectors);
            }
            // Route every prepared 3D mesh through the same workflow contract.
            // The saved 2D extrusion remains a Gmsh-specific preparation step;
            // physics selection is deliberately independent of that mesh origin.
            cfdworkbench::openfoam::CaseGenerationRequest generationRequest;
            generationRequest.common = configuration;
            generationRequest.physicsModel = useVofModel
                ? cfdworkbench::physics::PhysicsModelKind::VOF
                : (useEulerianModel ? cfdworkbench::physics::PhysicsModelKind::Eulerian
                                    : cfdworkbench::physics::PhysicsModelKind::SinglePhase);
            generationRequest.multiphase = useVofModel ? vofModel : eulerianModel;
            generationRequest.eulerianReferencePressure = eulerianModel.referencePressure;
            // Mesh validation, the complete project-settings merge and
            // monitor-patch validation are one backend operation. Only the
            // Gmsh-specific extrusion remains in this GUI branch.
            const auto preparation = cfdworkbench::openfoam::CaseGenerationWorkflow::prepare(
                extrudedMeshLoad.mesh, generationRequest, projectSetup);
            if (!preparation.valid()) {
                QString details;
                for (const auto& issue : preparation.issues)
                    details += QString::fromUtf8(issue.c_str()) + QLatin1Char('\n');
                QMessageBox::warning(this, QStringLiteral("2D Case Configuration Needs Attention"), details.trimmed());
                return;
            }
            projectSetup = preparation.projectSetup;
            generationRequest.projectSetup = projectSetup;

            m_activeProject->metadata.simulation_setup = cfdworkbench::core::serializeProjectSimulationSetup(projectSetup);
            if (useVofModel) storeMultiphaseSetupForModel(m_activeProject->metadata, vofModel);
            else if (useEulerianModel) storeMultiphaseSetupForModel(m_activeProject->metadata, eulerianModel);
            m_activeProject->dirty = true;
            m_projectStore.save(*m_activeProject);
            updateProjectUi();

            // One workflow creates every generated solver case. The model
            // serializers remain specific to single-phase, VOF and Eulerian,
            // while the GUI no longer dispatches to separate generator classes.
            const auto result = cfdworkbench::openfoam::CaseGenerationWorkflow{}.generate(
                extrudedMeshLoad.mesh, generationRequest);

            if (!result.postProcessingWarning.empty()) {
                appendConsoleMessage(QStringLiteral("Warning: the 2D case was generated, but optional monitor dictionaries were not installed: %1")
                    .arg(QString::fromUtf8(result.postProcessingWarning.c_str())));
                QMessageBox::warning(this, QStringLiteral("Monitor Setup Not Installed"),
                    QStringLiteral("The 2D OpenFOAM case was generated, but its optional monitor setup could not be installed. The case itself is intact.\n\n%1")
                        .arg(QString::fromUtf8(result.postProcessingWarning.c_str())));
            }
            if (projectSetup.force_coefficients) {
                appendConsoleMessage(QStringLiteral("2D forceCoeffs reference note: Aref should be characteristic length multiplied by extrusion thickness; pitchAxis should be (0 0 1) for an XY-plane case."));
            }

            const QString casePath = pathString(result.caseDirectory);
            try {
                const auto caseReference = cfdworkbench::core::makeWorkspaceAssetReference(
                    m_activeProject->directory, result.caseDirectory);
                m_activeProject->metadata.active_case = caseReference;
                m_activeProject->metadata.physics_case = caseReference;
            } catch (const std::exception&) {
                m_activeProject->metadata.active_case.clear();
                m_activeProject->metadata.physics_case.clear();
            }
            m_physicsConfigurationCase = casePath;
            markProjectWorkspaceDirty();
            const QString modelLabel = useVofModel ? QStringLiteral("VOF")
                : (useEulerianModel ? QStringLiteral("Eulerian multiphase") : QStringLiteral("single-phase"));
            appendConsoleMessage(QStringLiteral("Generated Foundation 14 2D-extruded %1 case '%2' from the saved extrusion %3 at %4.")
                .arg(modelLabel, QString::fromStdString(configuration.caseName), pathString(defaultConvertedMesh), casePath));
            appendConsoleMessage(QStringLiteral("The native OpenFOAM case root contains constant/, system/, initial fields and all numeric time directories. These stay together so the case remains restartable and ParaView-readable."));
            refreshTreePresentation();
            statusBar()->showMessage(useVofModel ? QStringLiteral("2D-extruded VOF case generated")
                : (useEulerianModel ? QStringLiteral("2D-extruded Eulerian case generated") : QStringLiteral("2D Foundation 14 case generated")), 7000);
            QMessageBox::information(this, useVofModel ? QStringLiteral("2D VOF Case Generated")
                : (useEulerianModel ? QStringLiteral("2D Eulerian Case Generated") : QStringLiteral("2D OpenFOAM Case Generated")),
                QStringLiteral("The saved 2D extrusion was used for case generation.\n\nModel: %1\nCase root: %2\nExtrusion thickness: %3 m\n\nNext: convert the Gmsh mesh to OpenFOAM, review checkMesh, then run the solver.\n\nOpenFOAM time directories remain inside this native case root.")
                    .arg(modelLabel, casePath).arg(extrusionThickness, 0, 'g', 8));
        } catch (const std::exception& error) {
            const QString message = QString::fromUtf8(error.what());
            appendConsoleMessage(QStringLiteral("2D case generation failed: %1").arg(message));
            QMessageBox::warning(this, QStringLiteral("2D OpenFOAM Case Generation Failed"), message);
        }
        return;
    }

    if (m_currentMesh && m_currentMesh->topological_dimension == 3) {
        // Every prepared 3D mesh reaches the same case-generation workflow.
        // Its source adapter decides whether Gmsh conversion is still needed;
        // a native OpenFOAM polyMesh is copied directly into the case.
        try {
            if (m_activeProject->metadata.engineering_model.empty()) {
                QMessageBox::information(this, QStringLiteral("3D Engineering Model Required"),
                    QStringLiteral("Configure the fluid material, turbulence model, cell regions and physical boundary conditions before generating the case."));
                configurePhysics(QStringLiteral("models"));
                if (!m_activeProject || m_activeProject->metadata.engineering_model.empty()) return;
            }
            const auto model = cfdworkbench::physics::deserializeEngineeringModelConfiguration(
                m_activeProject->metadata.engineering_model);
            const auto modelIssues = cfdworkbench::physics::validateEngineeringModelConfiguration(*m_currentMesh, model);
            if (!modelIssues.empty()) {
                QString details;
                for (const auto& issue : modelIssues) {
                    if (!details.isEmpty()) details += QLatin1Char('\n');
                    details += QString::fromUtf8(issue.c_str());
                }
                QMessageBox::warning(this, QStringLiteral("3D Engineering Model Needs Attention"),
                    QStringLiteral("The saved Milestone 4 setup does not match the currently loaded mesh. Reopen Physics Setup and correct it before case generation.\n\n%1").arg(details));
                return;
            }
            const QString projectName = QString::fromUtf8(m_activeProject->metadata.name.c_str());
            QString suggestedName;
            for (const QChar ch : projectName) {
                const ushort code = ch.unicode();
                const bool alnum = (code >= 'a' && code <= 'z') || (code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9');
                suggestedName += (alnum || ch == QLatin1Char('_') || ch == QLatin1Char('-')) ? ch : QLatin1Char('_');
                if (suggestedName.size() == 64) break;
            }
            if (suggestedName.isEmpty()) suggestedName = QStringLiteral("CFDCase3D");
            cfdworkbench::core::ProjectSimulationSetup projectSetup;
            if (!m_activeProject->metadata.simulation_setup.empty()) {
                projectSetup = cfdworkbench::core::deserializeProjectSimulationSetup(
                    m_activeProject->metadata.simulation_setup);
            }
            cfdworkbench::physics::MultiphaseModelConfiguration vofModel;
            cfdworkbench::physics::MultiphaseModelConfiguration eulerianModel;
            if (useVofModel || useEulerianModel) {
                const auto multiphaseKind = useVofModel
                    ? cfdworkbench::physics::PhysicsModelKind::VOF
                    : cfdworkbench::physics::PhysicsModelKind::Eulerian;
                const auto serializedModelSetup = serializedMultiphaseSetupForModel(
                    m_activeProject->metadata, multiphaseKind);
                if (serializedModelSetup.empty()) {
                    QMessageBox::warning(this, useVofModel ? QStringLiteral("VOF Phase Properties Missing") : QStringLiteral("Eulerian Phase Properties Missing"),
                        useVofModel
                            ? QStringLiteral("Open Physics Setup and define both VOF phases before generating the case.")
                            : QStringLiteral("Open Physics Setup and define the Eulerian phase materials and interactions before generating the case."));
                    return;
                }
                auto savedModel = cfdworkbench::physics::deserializeMultiphaseModelConfiguration(
                    serializedModelSetup);
                if (useVofModel && savedModel.model != cfdworkbench::physics::PhysicsModelKind::VOF) {
                    QMessageBox::warning(this, QStringLiteral("Invalid VOF Project Setup"),
                        QStringLiteral("The project physics selector and saved multiphase configuration do not agree."));
                    return;
                }
                if (useEulerianModel && savedModel.model != cfdworkbench::physics::PhysicsModelKind::Eulerian) {
                    QMessageBox::warning(this, QStringLiteral("Invalid Eulerian Project Setup"),
                        QStringLiteral("The project physics selector and saved multiphase configuration do not agree."));
                    return;
                }
                if (useVofModel) vofModel = std::move(savedModel);
                else eulerianModel = std::move(savedModel);
            }
            const auto defaultDirectory = m_activeProject->directory / "case" / "OpenFOAM14";
            ThreeDCaseGeneratorDialog dialog(defaultDirectory, suggestedName, model, projectSetup, this);
            if (dialog.exec() != QDialog::Accepted) return;
            auto configuration = dialog.configuration();
            configuration.sourceMeshPath = m_currentMesh->source_path;
            if (useVofModel || useEulerianModel) {
                // Foundation 14 multiphase solvers are transient PIMPLE workflows.
                // Do not let a remembered single-phase steady/SIMPLE setting leak into VOF.
                configuration.timeMode = cfdworkbench::openfoam::CaseTimeMode::Transient;
                configuration.pressureVelocityCoupling = cfdworkbench::openfoam::PressureVelocityCoupling::PIMPLE;
                // Match the Foundation 14 transient multiphase workflow.
                // VOF adds maxAlphaCo; Eulerian uses the common maxCo control.
                configuration.adjustTimeStep = true;
                configuration.maxCo = std::min(configuration.maxCo, 0.5);
            }
            if (!confirmCaseRefresh(configuration.targetDirectory)) return;
            // Gmsh-imported and native OpenFOAM polyMesh inputs now share the
            // same case-generation validation. Their mesh readers/adapters
            // prepare the topology; this workflow validates the common physics.
            cfdworkbench::openfoam::CaseGenerationRequest generationRequest;
            generationRequest.common = configuration;
            generationRequest.physicsModel = useVofModel
                ? cfdworkbench::physics::PhysicsModelKind::VOF
                : (useEulerianModel ? cfdworkbench::physics::PhysicsModelKind::Eulerian
                                    : cfdworkbench::physics::PhysicsModelKind::SinglePhase);
            generationRequest.multiphase = useVofModel ? vofModel : eulerianModel;
            generationRequest.eulerianReferencePressure = eulerianModel.referencePressure;
            // The backend owns the complete validation and settings merge for
            // every prepared 3D mesh. This path does not distinguish Gmsh from
            // a native OpenFOAM polyMesh when configuring the solver.
            const auto preparation = cfdworkbench::openfoam::CaseGenerationWorkflow::prepare(
                *m_currentMesh, generationRequest, projectSetup);
            if (!preparation.valid()) {
                QString details;
                for (const auto& issue : preparation.issues) {
                    if (!details.isEmpty()) details += QLatin1Char('\n');
                    details += QString::fromUtf8(issue.c_str());
                }
                QMessageBox::warning(this, QStringLiteral("3D Case Configuration Needs Attention"), details);
                return;
            }
            projectSetup = preparation.projectSetup;
            generationRequest.projectSetup = projectSetup;
            m_activeProject->metadata.simulation_setup = cfdworkbench::core::serializeProjectSimulationSetup(projectSetup);
            if (useVofModel) storeMultiphaseSetupForModel(m_activeProject->metadata, vofModel);
            else if (useEulerianModel) storeMultiphaseSetupForModel(m_activeProject->metadata, eulerianModel);
            m_activeProject->dirty = true;
            m_projectStore.save(*m_activeProject);
            updateProjectUi();
            // The common case-generation service owns solver dispatch and
            // prevents mesh-origin checks from being duplicated in the GUI.
            const auto result = cfdworkbench::openfoam::CaseGenerationWorkflow{}.generate(
                *m_currentMesh, generationRequest);
            if (!result.retainedBackup.empty()) {
                appendConsoleMessage(QStringLiteral("Previous generated case was safely retained at %1")
                    .arg(pathString(result.retainedBackup)));
            }
            // Function-object installation is handled inside the shared case
            // generation workflow. The GUI only surfaces a non-fatal warning.
            if (!result.postProcessingWarning.empty()) {
                appendConsoleMessage(QStringLiteral("Warning: the case was generated, but optional monitor dictionaries were not installed: %1")
                    .arg(QString::fromUtf8(result.postProcessingWarning.c_str())));
                QMessageBox::warning(this, QStringLiteral("Monitor Setup Not Installed"),
                    QStringLiteral("The OpenFOAM case was generated, but its optional monitor setup could not be installed. The case itself is intact.\n\n%1")
                        .arg(QString::fromUtf8(result.postProcessingWarning.c_str())));
            }
            const QString casePath = pathString(result.caseDirectory);
            if (m_activeProject->metadata.engineering_model.empty()) {
                m_activeProject->metadata.engineering_model =
                    cfdworkbench::physics::serializeEngineeringModelConfiguration(model);
            }
            try {
                const auto caseReference = cfdworkbench::core::makeWorkspaceAssetReference(
                    m_activeProject->directory, result.caseDirectory);
                m_activeProject->metadata.active_case = caseReference;
                m_activeProject->metadata.physics_case = caseReference;
            } catch (const std::exception&) {
                // An externally selected case directory is valid for this
                // session but cannot be represented as a project-relative
                // workspace asset. Keep the generated case usable and avoid
                // turning a successful generation into a false failure.
                m_activeProject->metadata.active_case.clear();
                m_activeProject->metadata.physics_case.clear();
            }
            m_physicsConfigurationCase = casePath;
            markProjectWorkspaceDirty();
            appendConsoleMessage(useVofModel
                ? QStringLiteral("Generated Foundation 14 3D VOF case '%1' using foamRun / incompressibleVoF at %2.")
                    .arg(QString::fromStdString(configuration.caseName), casePath)
                : (useEulerianModel
                    ? QStringLiteral("Generated Foundation 14 3D Eulerian case '%1' using foamRun / multiphaseEuler with %2 phases at %3.")
                        .arg(QString::fromStdString(configuration.caseName))
                        .arg(static_cast<qulonglong>(eulerianModel.phases.size())).arg(casePath)
                    : QStringLiteral("Generated Foundation 14 3D single-phase case '%1' from the prepared mesh at %2.")
                        .arg(QString::fromStdString(configuration.caseName), casePath)));
            const bool requiresGmshConversion = m_currentMesh->format != cfdworkbench::mesh::MeshFormat::OpenFoamPolyMesh;
            appendConsoleMessage(requiresGmshConversion
                ? QStringLiteral("Generated %1 case files; ν = μ/ρ = %2 m²/s. The source Gmsh mesh has been copied and preserved for the later gmshToFoam conversion.")
                    .arg(static_cast<qulonglong>(result.filesWritten.size()))
                    .arg(result.kinematicViscosity, 0, 'g', 10)
                : QStringLiteral("Generated %1 case files; ν = μ/ρ = %2 m²/s. The imported native polyMesh has been copied directly into the case.")
                    .arg(static_cast<qulonglong>(result.filesWritten.size()))
                    .arg(result.kinematicViscosity, 0, 'g', 10));
            if (requiresGmshConversion) {
                appendConsoleMessage(QStringLiteral("Next: Mesh → Convert Gmsh Mesh to OpenFOAM. The M5 helper stages ASCII MSH 2.2 for Foundation 14 gmshToFoam, maps physical names, applies configured wall/symmetry patch types and runs checkMesh. Review its full output before solving."));
            } else {
                appendConsoleMessage(QStringLiteral("The imported OpenFOAM polyMesh was copied into the generated case. Run Mesh → Run OpenFOAM checkMesh before solver execution."));
            }
            refreshTreePresentation();
            statusBar()->showMessage(useVofModel
                ? QStringLiteral("3D Foundation 14 VOF case generated and structurally validated")
                : (useEulerianModel ? QStringLiteral("3D Foundation 14 Eulerian case generated and structurally validated")
                                    : QStringLiteral("3D Foundation 14 case generated and structurally validated")), 7000);
            const QString successTitle = useVofModel ? QStringLiteral("3D VOF Case Generated")
                : (useEulerianModel ? QStringLiteral("3D Eulerian Case Generated") : QStringLiteral("3D OpenFOAM Case Generated"));
            const QString meshCompletionStep = requiresGmshConversion
                ? QStringLiteral("Next: convert the Gmsh mesh to OpenFOAM and run checkMesh.")
                : QStringLiteral("Next: run Mesh → Run OpenFOAM checkMesh on the copied polyMesh.");
            // Keep case location and source-specific mesh follow-up as two
            // independent substitutions. The generated case is common; only
            // the mesh preparation/conversion step depends on the source.
            const QString successText = useVofModel
                ? QStringLiteral("The 3D Foundation 14 incompressibleVoF case has been generated and structurally validated.\n\nCase:\n%1\n\nNative command: foamRun\nSelected module: incompressibleVoF\n\n%2 No CFD simulation has been run yet.")
                : (useEulerianModel
                    ? QStringLiteral("The 3D Foundation 14 multiphaseEuler case has been generated and structurally validated.\n\nCase:\n%1\n\nNative command: foamRun\nSelected module: multiphaseEuler\nPhase fields: alpha.<phase>, U.<phase>, e.<phase>, common p_rgh\n\n%2 No CFD simulation has been run yet.")
                    : QStringLiteral("The 3D incompressibleFluid case has been generated and structurally validated.\n\nCase:\n%1\n\n%2 No CFD simulation has been run yet."));
            QMessageBox::information(this, successTitle, successText.arg(casePath, meshCompletionStep));
        } catch (const std::exception& error) {
            const QString message = QString::fromUtf8(error.what());
            appendConsoleMessage(QStringLiteral("3D OpenFOAM case generation failed: %1").arg(message));
            QMessageBox::critical(this, QStringLiteral("3D Case Generation Failed"), message);
        }
        return;
    }

    QMessageBox::information(this, QStringLiteral("Prepared Mesh Required Before Case Generation"),
        QStringLiteral("No prepared 3D mesh is currently loaded. Import a Gmsh mesh, import an OpenFOAM polyMesh, or complete the CAD/ShipMesher blockMesh and snappyHexMesh workflow first. For a planar 2D Gmsh mesh, complete the saved 2D-to-3D extrusion. All prepared 3D meshes then use the same Physics validation and OpenFOAM case-generation workflow."));
}

void MainWindow::generateLidDrivenCavityCase()
{
    if (!m_activeProject) {
        QMessageBox::information(this, QStringLiteral("Lid-Driven Cavity"),
            QStringLiteral("Create or open a CFD project before generating a cavity case."));
        return;
    }

    const auto defaultDirectory = m_activeProject->directory / "case" / "LidDrivenCavity";
    LidDrivenCavityDialog dialog(defaultDirectory, QStringLiteral("LidDrivenCavity"), this);
    if (dialog.exec() != QDialog::Accepted) return;

    const auto configuration = dialog.configuration();
    const auto issues = cfdworkbench::openfoam::LidDrivenCavityCaseGenerator::validateConfiguration(configuration);
    if (!issues.empty()) {
        QString details;
        for (const auto& issue : issues) {
            if (!details.isEmpty()) details += QLatin1Char('\n');
            details += QString::fromUtf8(issue.c_str());
        }
        QMessageBox::warning(this, QStringLiteral("Invalid Cavity Settings"), details);
        return;
    }

    try {
        const auto result = cfdworkbench::openfoam::LidDrivenCavityCaseGenerator{}.generate(configuration);
        const QString casePath = pathString(result.caseDirectory);
        m_physicsConfigurationCase = casePath;
        m_physicsConfigurationSummary = QStringLiteral("2D lid-driven cavity, Re=%1, U_lid=%2 m/s, nu=%3 m2/s")
            .arg(result.reynoldsNumber, 0, 'g', 8)
            .arg(configuration.lidVelocity, 0, 'g', 8)
            .arg(configuration.kinematicViscosity, 0, 'g', 8);
        try {
            const auto caseReference = cfdworkbench::core::makeWorkspaceAssetReference(
                m_activeProject->directory, result.caseDirectory);
            m_activeProject->metadata.active_case = caseReference;
            m_activeProject->metadata.physics_case = caseReference;
        } catch (const std::exception&) {
            m_activeProject->metadata.active_case.clear();
            m_activeProject->metadata.physics_case.clear();
            appendConsoleMessage(QStringLiteral("The cavity case is outside the project directory; it remains usable for this session but is not stored as a project-relative case reference."));
        }
        markProjectWorkspaceDirty();
        appendConsoleMessage(QStringLiteral("Generated 2D lid-driven cavity case at %1.").arg(casePath));
        if (configuration.transient) {
            appendConsoleMessage(QStringLiteral("Case parameters: %1; %2 x %3 cells; transient endTime=%4 s, deltaT=%5 s, ddt=%6.")
                .arg(m_physicsConfigurationSummary)
                .arg(configuration.cellsX).arg(configuration.cellsY)
                .arg(configuration.endTime, 0, 'g', 8)
                .arg(configuration.deltaT, 0, 'g', 8)
                .arg(QString::fromStdString(configuration.ddtScheme)));
        } else {
            appendConsoleMessage(QStringLiteral("Case parameters: %1; %2 x %3 cells; %4 SIMPLE iteration limit.")
                .arg(m_physicsConfigurationSummary)
                .arg(configuration.cellsX).arg(configuration.cellsY)
                .arg(configuration.maximumIterations));
        }
        appendConsoleMessage(QStringLiteral("Next: Mesh → Run blockMesh, then Run OpenFOAM checkMesh, Solution → Run Simulation, and Results → Sample Cavity Centerlines."));
        refreshTreePresentation();
        statusBar()->showMessage(QStringLiteral("2D lid-driven cavity case generated and structurally validated"), 7000);
        QMessageBox::information(this, QStringLiteral("Cavity Case Generated"),
            QStringLiteral("A 2D OpenFOAM Foundation 14 cavity case has been generated.\n\nCase:\n%1\n\nReynolds number: %2\n\nNext steps:\n1. Mesh → Run blockMesh\n2. Mesh → Run OpenFOAM checkMesh and inspect its output\n3. Solution → Run Simulation\n4. Results → Sample Cavity Centerlines\n5. Results → Load OpenFOAM Results\n\nThe case files were validated locally. No OpenFOAM solver run has been performed yet.")
                .arg(casePath).arg(result.reynoldsNumber, 0, 'g', 8));
    } catch (const std::exception& error) {
        const QString message = QString::fromUtf8(error.what());
        appendConsoleMessage(QStringLiteral("Lid-driven cavity generation failed: %1").arg(message));
        QMessageBox::critical(this, QStringLiteral("Cavity Generation Failed"), message);
    }
}

void MainWindow::buildBlockMesh()
{
    if (m_openFoamPanel == nullptr) return;
    if (m_meshImportActive) {
        QMessageBox::information(this, QStringLiteral("Mesh Import In Progress"),
            QStringLiteral("Wait for the current mesh validation/import to finish before running blockMesh. The viewport will update automatically when the import completes."));
        return;
    }
    QString activeCase = m_physicsConfigurationCase;
    if (activeCase.isEmpty() && m_activeProject) {
        for (const auto* reference : {&m_activeProject->metadata.physics_case,
                                      &m_activeProject->metadata.active_case,
                                      &m_activeProject->metadata.mesh_workspace}) {
            if (reference->empty()) continue;
            try { activeCase = pathString(cfdworkbench::core::resolveWorkspaceAssetReference(m_activeProject->directory, *reference)); }
            catch (...) { }
            if (!activeCase.isEmpty()) break;
        }
    }
    const bool activeHasBlockMesh = !activeCase.isEmpty()
        && QFileInfo(QDir(activeCase).filePath(QStringLiteral("system/blockMeshDict"))).isFile();
    const QString caseDirectory = activeHasBlockMesh ? activeCase : QFileDialog::getExistingDirectory(
        this, QStringLiteral("Select OpenFOAM Case for blockMesh"),
        !activeCase.isEmpty() ? activeCase : (m_activeProject ? pathString(m_activeProject->directory / "case" / "LidDrivenCavity") : QDir::homePath()));
    if (caseDirectory.isEmpty()) return;
    const QDir caseRoot(caseDirectory);
    const QString blockMeshDict = caseRoot.filePath(QStringLiteral("system/blockMeshDict"));
    if (!QFileInfo(blockMeshDict).isFile()) {
        QMessageBox::warning(this, QStringLiteral("blockMesh Dictionary Required"),
            QStringLiteral("The selected directory must contain system/blockMeshDict."));
        return;
    }
    if (QFileInfo(caseRoot.filePath(QStringLiteral("constant/polyMesh"))).exists()) {
        const auto answer = QMessageBox::question(this, QStringLiteral("Replace Existing Mesh?"),
            QStringLiteral("A constant/polyMesh already exists. Running blockMesh will replace the existing mesh in this case. Continue?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) return;
    }
    if (!m_openFoamPanel->isEnvironmentReady()) {
        QMessageBox::warning(this, QStringLiteral("OpenFOAM Not Ready"),
            QStringLiteral("Detect WSL / OpenFOAM Foundation 14 in the OpenFOAM Integration panel before running blockMesh."));
        raiseDock(QStringLiteral("dockOpenFoamIntegration"));
        return;
    }
    raiseDock(QStringLiteral("dockOpenFoamIntegration"));
    m_physicsConfigurationCase = caseDirectory;
    if (m_activeProject) {
        try {
            const auto reference = cfdworkbench::core::makeWorkspaceAssetReference(
                m_activeProject->directory, fileSystemPath(caseDirectory));
            if (isMeshPreparationWorkspace(caseDirectory)) {
                // Mesh utilities must not promote a meshing workspace into an
                // active solver case. The final case is created after Physics
                // and numerical settings have been collected.
                m_activeProject->metadata.mesh_workspace = reference;
                m_activeProject->metadata.active_case.clear();
                m_activeProject->metadata.physics_case.clear();
            } else {
                m_activeProject->metadata.active_case = reference;
                m_activeProject->metadata.physics_case = reference;
                m_activeProject->metadata.mesh_workspace.clear();
            }
            m_activeProject->dirty = true;
            saveProject();
        } catch (...) { /* An external case is session-active only. */ }
    }
    appendConsoleMessage(QStringLiteral("Starting blockMesh for active case %1.").arg(caseDirectory));
    // Foundation 14 blockMesh has no -overwrite option. It replaces the
    // constant/polyMesh by default; -no-clean is the supported preservation
    // switch, so do not pass the obsolete option here.
    if (m_openFoamPanel->runCaseUtility(caseDirectory, QStringLiteral("blockMesh"), {}))
        statusBar()->showMessage(QStringLiteral("blockMesh started. Review the OpenFOAM Integration output."), 7000);
}

void MainWindow::runMeshUtility(const QString& program, const QString& requiredDictionary,
                                const QStringList& arguments)
{
    if (m_openFoamPanel == nullptr) return;
    if (m_meshImportActive) {
        QMessageBox::information(this, QStringLiteral("Mesh Import In Progress"),
            QStringLiteral("Wait for the current mesh validation/import to finish before starting another mesh utility. The viewport will update automatically when the import completes."));
        return;
    }
    QString activeCase = m_physicsConfigurationCase;
    if (activeCase.isEmpty() && m_activeProject) {
        for (const auto* reference : {&m_activeProject->metadata.physics_case,
                                      &m_activeProject->metadata.active_case,
                                      &m_activeProject->metadata.mesh_workspace}) {
            if (reference->empty()) continue;
            try { activeCase = pathString(cfdworkbench::core::resolveWorkspaceAssetReference(m_activeProject->directory, *reference)); }
            catch (...) { }
            if (!activeCase.isEmpty()) break;
        }
    }
    auto hasRequiredInputs = [&](const QString& candidate) {
        if (candidate.isEmpty()) return false;
        const QDir root(candidate);
        return requiredDictionary.isEmpty()
            || QFileInfo(root.filePath(QStringLiteral("system/%1").arg(requiredDictionary))).isFile();
    };
    const QString caseDirectory = hasRequiredInputs(activeCase) ? activeCase : QFileDialog::getExistingDirectory(
        this, QStringLiteral("Select OpenFOAM Case for %1").arg(program),
        !activeCase.isEmpty() ? activeCase : (m_activeProject ? pathString(m_activeProject->directory / "case") : QDir::homePath()));
    if (caseDirectory.isEmpty()) return;
    const QDir caseRoot(caseDirectory);
    if (!requiredDictionary.isEmpty()
        && !QFileInfo(caseRoot.filePath(QStringLiteral("system/%1").arg(requiredDictionary))).isFile()) {
        QMessageBox::warning(this, QStringLiteral("Mesh Dictionary Required"),
            QStringLiteral("The selected case is missing system/%1. Create/configure that dictionary before running %2.")
                .arg(requiredDictionary, program));
        return;
    }
    const QString polyMesh = caseRoot.filePath(QStringLiteral("constant/polyMesh"));
    if ((program == QStringLiteral("snappyHexMesh") || program == QStringLiteral("topoSet")
         || program == QStringLiteral("renumberMesh")) && !QFileInfo(polyMesh).isDir()) {
        QMessageBox::warning(this, QStringLiteral("Base Mesh Required"),
            QStringLiteral("Run blockMesh or another base-mesh workflow first so constant/polyMesh exists."));
        return;
    }
    if (program == QStringLiteral("snappyHexMesh")) {
        const QString triSurface = caseRoot.filePath(QStringLiteral("constant/triSurface"));
        if (!QFileInfo(triSurface).isDir()) {
            QMessageBox::warning(this, QStringLiteral("Snappy Geometry Required"),
                QStringLiteral("snappyHexMesh requires surface geometry in constant/triSurface. Export/copy STL or OBJ surfaces there and configure system/snappyHexMeshDict."));
            return;
        }
        const QDir surfaceDirectory(triSurface);
        const QFileInfoList surfaceFiles = surfaceDirectory.entryInfoList(
            QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
        const bool hasTriangulatedSurface = std::any_of(surfaceFiles.begin(), surfaceFiles.end(),
            [](const QFileInfo& file) {
                const QString extension = file.suffix().toLower();
                return file.isFile() && (extension == QStringLiteral("stl")
                    || extension == QStringLiteral("obj") || extension == QStringLiteral("vtk"));
            });
        if (!hasTriangulatedSurface) {
            QMessageBox::warning(this, QStringLiteral("Snappy Surface Missing"),
                QStringLiteral("No triangulated surface file was found in constant/triSurface. Add at least one STL, OBJ or VTK surface used by system/snappyHexMeshDict, then retry."));
            return;
        }

        // OpenFOAM's snappyHexMesh implementation explicitly requires a fully
        // 3-D background mesh. A planar 2-D case with an 'empty' front/back
        // patch (for example the generated lid-driven cavity) is unsupported.
        const QString boundaryPath = caseRoot.filePath(QStringLiteral("constant/polyMesh/boundary"));
        QFile boundaryFile(boundaryPath);
        if (!boundaryFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QMessageBox::warning(this, QStringLiteral("Base Mesh Incomplete"),
                QStringLiteral("snappyHexMesh requires a completed 3-D background mesh. The file constant/polyMesh/boundary could not be read. Run blockMesh and checkMesh first."));
            return;
        }
        QString boundaryText = QString::fromUtf8(boundaryFile.readAll());
        boundaryText.remove(QRegularExpression(QStringLiteral(R"(/\*[\s\S]*?\*/|//[^\r\n]*)")));
        const QRegularExpression emptyPatchPattern(
            QStringLiteral(R"(\btype\s+empty\s*;)"), QRegularExpression::CaseInsensitiveOption);
        if (emptyPatchPattern.match(boundaryText).hasMatch()) {
            QMessageBox::warning(this, QStringLiteral("snappyHexMesh Requires a 3-D Mesh"),
                QStringLiteral("The selected mesh contains an 'empty' patch and is therefore a 2-D OpenFOAM mesh. Foundation 14 snappyHexMesh requires a fully 3-D background mesh and cannot refine this case. Use a genuine 3-D background mesh (a thin one-cell slab is acceptable only when its front/back patches are 3-D patch types, not 'empty')."));
            return;
        }
    }
    if (program == QStringLiteral("surfaceFeatureExtract")) {
        const QString triSurface = caseRoot.filePath(QStringLiteral("constant/triSurface"));
        if (!QFileInfo(triSurface).isDir()) {
            QMessageBox::warning(this, QStringLiteral("Surface Geometry Required"),
                QStringLiteral("surfaceFeatureExtract requires source surface files in constant/triSurface."));
            return;
        }
    }
    if (arguments.contains(QStringLiteral("-overwrite")) || program == QStringLiteral("snappyHexMesh")) {
        const auto answer = QMessageBox::question(this, QStringLiteral("Replace Existing Mesh Data?"),
            program == QStringLiteral("snappyHexMesh")
                ? QStringLiteral("Foundation 14 snappyHexMesh overwrites the existing mesh by default. Continue?")
                : QStringLiteral("%1 may overwrite mesh data in this case. Continue?").arg(program),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) return;
    }
    if (!m_openFoamPanel->isEnvironmentReady()) {
        QMessageBox::warning(this, QStringLiteral("OpenFOAM Not Ready"),
            QStringLiteral("Detect WSL / OpenFOAM Foundation 14 in the OpenFOAM Integration panel first."));
        raiseDock(QStringLiteral("dockOpenFoamIntegration"));
        return;
    }
    m_physicsConfigurationCase = caseDirectory;
    if (m_activeProject) {
        try {
            const auto reference = cfdworkbench::core::makeWorkspaceAssetReference(
                m_activeProject->directory, fileSystemPath(caseDirectory));
            if (isMeshPreparationWorkspace(caseDirectory)) {
                // Keep CAD meshing separate from simulation case ownership.
                m_activeProject->metadata.mesh_workspace = reference;
                m_activeProject->metadata.active_case.clear();
                m_activeProject->metadata.physics_case.clear();
            } else {
                m_activeProject->metadata.active_case = reference;
                m_activeProject->metadata.physics_case = reference;
                m_activeProject->metadata.mesh_workspace.clear();
            }
            m_activeProject->dirty = true;
            saveProject();
        } catch (...) { /* External case remains selected for this session. */ }
    }
    raiseDock(QStringLiteral("dockOpenFoamIntegration"));
    appendConsoleMessage(QStringLiteral("Starting OpenFOAM mesh utility %1 in active case %2.").arg(program, caseDirectory));
    if (m_openFoamPanel->runCaseUtility(caseDirectory, program, arguments))
        statusBar()->showMessage(QStringLiteral("%1 started. Review the OpenFOAM Integration output.").arg(program), 7000);
}

void MainWindow::sampleCavityCenterlines()
{
    if (m_openFoamPanel == nullptr) return;
    QString suggested = !m_physicsConfigurationCase.isEmpty()
        ? m_physicsConfigurationCase
        : (m_activeProject ? pathString(m_activeProject->directory / "case" / "LidDrivenCavity") : QDir::homePath());
    const QString caseDirectory = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Select Lid-Driven Cavity Case"), suggested);
    if (caseDirectory.isEmpty()) return;
    const QDir caseRoot(caseDirectory);
    const QString sampleDict = caseRoot.filePath(QStringLiteral("system/cfdworkbenchPostProcessingDict"));
    const QString meshBoundary = caseRoot.filePath(QStringLiteral("constant/polyMesh/boundary"));
    if (!QFileInfo(sampleDict).isFile() || !QFileInfo(meshBoundary).isFile()) {
        QMessageBox::warning(this, QStringLiteral("Cavity Case Not Ready"),
            QStringLiteral("The selected case must contain system/cfdworkbenchPostProcessingDict and a completed constant/polyMesh. Generate the cavity case and run blockMesh first."));
        return;
    }
    if (!m_openFoamPanel->isEnvironmentReady()) {
        QMessageBox::warning(this, QStringLiteral("OpenFOAM Not Ready"),
            QStringLiteral("Detect WSL / OpenFOAM Foundation 14 in the OpenFOAM Integration panel before sampling."));
        raiseDock(QStringLiteral("dockOpenFoamIntegration"));
        return;
    }
    raiseDock(QStringLiteral("dockOpenFoamIntegration"));
    m_physicsConfigurationCase = caseDirectory;
    appendConsoleMessage(QStringLiteral("Sampling cavity centreline profiles at the latest written time in %1.").arg(caseDirectory));
    const bool started = m_openFoamPanel->runCaseUtility(caseDirectory, QStringLiteral("foamPostProcess"),
        {QStringLiteral("-dict"), QStringLiteral("system/cfdworkbenchPostProcessingDict"), QStringLiteral("-latestTime")});
    if (started)
        statusBar()->showMessage(QStringLiteral("Cavity centerline sampling started. Check postProcessing/cfdwLineSamples."), 7000);
}

void MainWindow::inspectBoundaryConditionCatalogue(bool vectorField)
{
    if (m_openFoamPanel == nullptr || !m_openFoamPanel->isEnvironmentReady()) {
        QMessageBox::warning(this, QStringLiteral("OpenFOAM Not Ready"),
            QStringLiteral("Detect the Ubuntu-24.04 / OpenFOAM Foundation 14 environment first."));
        raiseDock(QStringLiteral("dockOpenFoamIntegration"));
        return;
    }
    QString suggested = !m_physicsConfigurationCase.isEmpty()
        ? m_physicsConfigurationCase
        : (m_activeProject ? pathString(m_activeProject->directory / "case") : QDir::homePath());
    const QString caseDirectory = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Select OpenFOAM Case for Boundary-Condition Catalogue"), suggested);
    if (caseDirectory.isEmpty()) return;
    const QStringList arguments{
        QStringLiteral("-solver"), QStringLiteral("incompressibleFluid"),
        vectorField ? QStringLiteral("-vectorBCs") : QStringLiteral("-scalarBCs")};
    m_physicsConfigurationCase = caseDirectory;
    raiseDock(QStringLiteral("dockOpenFoamIntegration"));
    const QString fieldName = vectorField ? QStringLiteral("U (vector)") : QStringLiteral("p (scalar)");
    appendConsoleMessage(QStringLiteral("Querying the installed Foundation 14 incompressibleFluid %1 boundary-condition selection table with foamToC.").arg(fieldName));
    if (m_openFoamPanel->runCaseUtility(caseDirectory, QStringLiteral("foamToC"), arguments))
        statusBar()->showMessage(QStringLiteral("foamToC %1 catalogue started; inspect OpenFOAM Integration output.").arg(fieldName), 8000);
}

void MainWindow::inspectNumericalSchemeCatalogue()
{
    if (m_openFoamPanel == nullptr || !m_openFoamPanel->isEnvironmentReady()) {
        QMessageBox::warning(this, QStringLiteral("OpenFOAM Not Ready"),
            QStringLiteral("Detect the Ubuntu-24.04 / OpenFOAM Foundation 14 environment first."));
        raiseDock(QStringLiteral("dockOpenFoamIntegration"));
        return;
    }
    QString suggested = !m_physicsConfigurationCase.isEmpty()
        ? m_physicsConfigurationCase
        : (m_activeProject ? pathString(m_activeProject->directory / "case") : QDir::homePath());
    const QString caseDirectory = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Select OpenFOAM Case for Numerical-Scheme Catalogue"), suggested);
    if (caseDirectory.isEmpty()) return;
    if (!QFileInfo(QDir(caseDirectory).filePath(QStringLiteral("system/controlDict"))).isFile()) {
        QMessageBox::warning(this, QStringLiteral("OpenFOAM Case Required"),
            QStringLiteral("The selected directory does not contain system/controlDict."));
        return;
    }
    m_physicsConfigurationCase = caseDirectory;
    raiseDock(QStringLiteral("dockOpenFoamIntegration"));
    appendConsoleMessage(QStringLiteral("Inspecting the Foundation 14 incompressibleFluid runtime selection tables. foamToC -all lists compiled scheme and other selection-table entries for the selected solver environment."));
    if (m_openFoamPanel->runCaseUtility(caseDirectory, QStringLiteral("foamToC"),
        {QStringLiteral("-solver"), QStringLiteral("incompressibleFluid"), QStringLiteral("-all")})) {
        statusBar()->showMessage(QStringLiteral("Foundation 14 runtime registry started; inspect the OpenFOAM Integration output for compiled scheme types."), 9000);
    }
}

void MainWindow::configurePhysics()
{
    if (!m_activeProject) {
        QMessageBox::information(this, QStringLiteral("Physics Setup"),
            QStringLiteral("Create or open a CFD project before configuring physics."));
        return;
    }

    if (!isGeneratedOpenFoamCaseRoot(m_physicsConfigurationCase)) {
        m_physicsConfigurationCase.clear();
        for (const auto* reference : {&m_activeProject->metadata.physics_case,
                                      &m_activeProject->metadata.active_case,
                                      &m_activeProject->metadata.mesh_workspace}) {
            if (reference->empty()) continue;
            try {
                const QString candidate = pathString(cfdworkbench::core::resolveWorkspaceAssetReference(
                    m_activeProject->directory, *reference));
                if (isGeneratedOpenFoamCaseRoot(candidate)) { m_physicsConfigurationCase = candidate; break; }
            } catch (...) { }
        }
    }
    if (isGeneratedOpenFoamCaseRoot(m_physicsConfigurationCase)) {
        openNativeOpenFoamCaseBrowser(QString());
        return;
    }

    // Physics model selection is project-level metadata. It is deliberately
    // separate from the existing engineering model editor so old single-phase
    // projects retain their original engineering setup and generator path.
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Physics Model Selection"));
    const bool planarTwoDimensionalMesh = m_currentMesh && m_currentMesh->topological_dimension == 2;
    QScreen* physicsScreen = screen();
    if (physicsScreen == nullptr) physicsScreen = QApplication::primaryScreen();
    const QRect physicsAvailable = physicsScreen != nullptr
        ? physicsScreen->availableGeometry() : QRect(0, 0, 1280, 800);
    const int physicsWidth = std::max(520, std::min(1120, physicsAvailable.width() - 32));
    const int physicsHeight = std::max(480, std::min(900, physicsAvailable.height() - 32));
    dialog.setMinimumSize(std::min(820, physicsWidth), std::min(640, physicsHeight));
    dialog.setMaximumSize(physicsWidth, physicsHeight);
    dialog.resize(physicsWidth, physicsHeight);
    dialog.move(physicsAvailable.x() + (physicsAvailable.width() - physicsWidth) / 2,
                physicsAvailable.y() + (physicsAvailable.height() - physicsHeight) / 2);
    dialog.setSizeGripEnabled(true);
    auto* root = new QVBoxLayout(&dialog);
    auto* scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    auto* content = new QWidget(scroll);
    auto* contentLayout = new QVBoxLayout(content);
    scroll->setWidget(content);
    root->addWidget(scroll, 1);
    auto* form = new QFormLayout;
    auto* modelSelector = new QComboBox(&dialog);
    modelSelector->addItem(QStringLiteral("Single-phase incompressible"), QStringLiteral("singlePhase"));
    modelSelector->addItem(QStringLiteral("VOF — Volume of Fluid (two incompressible phases)"), QStringLiteral("vof"));
    modelSelector->addItem(QStringLiteral("Eulerian multiphase (compressible phases, common pressure)"), QStringLiteral("eulerian"));
    const int currentModel = modelSelector->findData(QString::fromStdString(
        m_activeProject->metadata.physics_model.empty() ? "singlePhase" : m_activeProject->metadata.physics_model));
    if (currentModel < 0) {
        QMessageBox::critical(this, QStringLiteral("Unsupported Physics Model"),
            QStringLiteral("The project selects an unknown physics model ('%1'). No settings were changed.")
                .arg(QString::fromStdString(m_activeProject->metadata.physics_model)));
        return;
    }
    modelSelector->setCurrentIndex(currentModel);
    form->addRow(QStringLiteral("Physics model:"), modelSelector);
    contentLayout->addLayout(form);

    auto* phaseGroup = new QGroupBox(QStringLiteral("VOF phase material definitions"), &dialog);
    auto* phaseForm = new QFormLayout(phaseGroup);
    auto* vofGroup = new QGroupBox(QStringLiteral("VOF interface and initialisation settings"), &dialog);
    auto* vofForm = new QFormLayout(vofGroup);
    auto* eulerianGroup = new QGroupBox(QStringLiteral("Eulerian multiphase phase and interaction setup"), &dialog);
    auto* eulerianForm = new QFormLayout(eulerianGroup);
    auto* gravityGroup = new QGroupBox(QStringLiteral("Gravity vector [m/s²]"), &dialog);
    auto* gravityForm = new QFormLayout(gravityGroup);
    auto* eulerianPhaseCount = new QSpinBox(eulerianGroup);
    eulerianPhaseCount->setRange(2, 8);
    eulerianPhaseCount->setValue(2);
    auto* eulerianPhaseTable = new QTableWidget(2, 17, eulerianGroup);
    eulerianPhaseTable->setHorizontalHeaderLabels({
        QStringLiteral("Phase"), QStringLiteral("rho [kg/m3]"), QStringLiteral("mu [Pa.s]"),
        QStringLiteral("alpha0"), QStringLiteral("d [m]"), QStringLiteral("residualAlpha"),
        QStringLiteral("alphaMax"), QStringLiteral("MW [kg/kmol]"), QStringLiteral("Cp [J/kgK]"),
        QStringLiteral("Pr"), QStringLiteral("EOS"), QStringLiteral("e0 [J/kg]"), QStringLiteral("hf [J/kg]"),
        QStringLiteral("minFullyContinuousAlpha"), QStringLiteral("minPartlyContinuousAlpha"),
        QStringLiteral("heat minFullyAlpha"), QStringLiteral("heat minPartlyAlpha")});
    eulerianPhaseTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    eulerianPhaseTable->setMinimumHeight(150);
    auto* eulerianDragModel = new QComboBox(eulerianGroup);
    eulerianDragModel->addItem(QStringLiteral("SchillerNaumann"), QStringLiteral("SchillerNaumann"));
    auto* eulerianVirtualMass = new QComboBox(eulerianGroup);
    eulerianVirtualMass->addItem(QStringLiteral("constantCoefficient"), QStringLiteral("constantCoefficient"));
    auto makeNumber = [&dialog](double value, double minimum, double maximum, int decimals, const QString& suffix) {
        auto* spin = new QDoubleSpinBox(&dialog);
        spin->setRange(minimum, maximum);
        spin->setDecimals(decimals);
        spin->setValue(value);
        spin->setSuffix(suffix);
        spin->setKeyboardTracking(false);
        return spin;
    };
    auto* eulerianCvm = makeNumber(0.5, 0.0, 10.0, 6, QString());
    auto* eulerianSegregatedDragM = makeNumber(0.5, 1.0e-9, 1.0e6, 6, QString());
    auto* eulerianSegregatedDragN = makeNumber(8.0, 1.0e-9, 1.0e6, 6, QString());
    auto* eulerianHeatResidualAlpha = makeNumber(1.0e-4, 1.0e-12, 0.999999, 10, QString());
    auto* eulerianAlphaCorrectors = new QSpinBox(eulerianGroup);
    eulerianAlphaCorrectors->setRange(1, 100);
    eulerianAlphaCorrectors->setValue(1);
    auto* eulerianReferencePressure = makeNumber(101325.0, 1.0e-9, 1.0e12, 4, QStringLiteral(" Pa"));
    auto* eulerianAlphaSubCycles = new QSpinBox(eulerianGroup);
    eulerianAlphaSubCycles->setRange(1, 100);
    eulerianAlphaSubCycles->setValue(2);
    auto* eulerianMulesCorrection = new QCheckBox(QStringLiteral("Enable semi-implicit MULESCorr"), eulerianGroup);
    auto* eulerianMulesCorrRelax = makeNumber(0.5, 0.0, 1.0, 6, QString());
    auto* eulerianVDotResidualAlpha = makeNumber(1.0e-4, 0.0, 1.0, 10, QString());
    auto* eulerianMulesIterations = new QSpinBox(eulerianGroup);
    eulerianMulesIterations->setRange(1, 1000);
    eulerianMulesIterations->setValue(3);
    auto* eulerianMulesTolerance = makeNumber(0.0, 0.0, 1.0, 10, QString());
    auto* eulerianMulesGlobalBounds = new QCheckBox(QStringLiteral("Use global MULES bounds only"), eulerianGroup);
    auto* eulerianMulesExtremaCoeff = makeNumber(0.0, 0.0, 1.0, 6, QString());
    auto* eulerianMulesBoundaryExtremaCoeff = makeNumber(0.0, 0.0, 1.0, 6, QString());
    auto* eulerianMulesSmoothingCoeff = makeNumber(0.0, 0.0, 1.0, 6, QString());
    auto* eulerianClip = new QCheckBox(QStringLiteral("Clip phase fractions to physical bounds"), eulerianGroup);
    eulerianClip->setChecked(true);
    auto* eulerianEnergySolver = new QComboBox(eulerianGroup);
    for (const auto& solver : {QStringLiteral("smoothSolver"), QStringLiteral("PBiCGStab"),
                               QStringLiteral("PBiCG"), QStringLiteral("PCG"), QStringLiteral("GAMG")})
        eulerianEnergySolver->addItem(solver, solver);
    auto* eulerianEnergySmoother = new QComboBox(eulerianGroup);
    for (const auto& smoother : {QStringLiteral("symGaussSeidel"), QStringLiteral("GaussSeidel"),
                                 QStringLiteral("DIC"), QStringLiteral("DILU"), QStringLiteral("Jacobi")})
        eulerianEnergySmoother->addItem(smoother, smoother);
    auto* eulerianEnergyTolerance = makeNumber(1.0e-8, 1.0e-14, 1.0, 12, QString());
    auto* eulerianEnergyRelTol = makeNumber(0.1, 0.0, 1.0, 8, QString());
    auto* eulerianPredictMomentum = new QCheckBox(QStringLiteral("Enable momentumPredictor"), eulerianGroup);
    auto* eulerianFaceMomentum = new QCheckBox(QStringLiteral("Enable faceMomentum"), eulerianGroup);
    auto* eulerianEnergyCorrectors = new QSpinBox(eulerianGroup);
    eulerianEnergyCorrectors->setRange(1, 100);
    eulerianEnergyCorrectors->setValue(1);
    auto* eulerianDragCorrection = new QCheckBox(QStringLiteral("Enable dragCorrection"), eulerianGroup);
    eulerianDragCorrection->setChecked(true);
    auto* eulerianHeatModel = new QComboBox(eulerianGroup);
    eulerianHeatModel->addItem(QStringLiteral("RanzMarshall"), QStringLiteral("RanzMarshall"));
    auto* eulerianHeatEnabled = new QCheckBox(QStringLiteral("Enable interphase heat transfer"), eulerianGroup);
    eulerianHeatEnabled->setChecked(true);
    auto* eulerianSurfaceTension = new QCheckBox(QStringLiteral("Enable phase-pair surface tension"), eulerianGroup);
    auto* eulerianSigma = makeNumber(0.07, 0.0, 1.0e6, 8, QStringLiteral(" N/m"));
    eulerianForm->addRow(QStringLiteral("Number of phases:"), eulerianPhaseCount);
    eulerianForm->addRow(eulerianPhaseTable);
    eulerianForm->addRow(QStringLiteral("Drag model:"), eulerianDragModel);
    eulerianForm->addRow(QStringLiteral("Virtual mass model:"), eulerianVirtualMass);
    eulerianForm->addRow(QStringLiteral("Virtual mass coefficient Cvm:"), eulerianCvm);
    eulerianForm->addRow(QStringLiteral("Segregated-drag blending coefficient m:"), eulerianSegregatedDragM);
    eulerianForm->addRow(QStringLiteral("Segregated-drag blending coefficient n:"), eulerianSegregatedDragN);
    eulerianForm->addRow(QStringLiteral("Heat-transfer residualAlpha:"), eulerianHeatResidualAlpha);
    eulerianForm->addRow(QStringLiteral("Alpha correctors (nCorrectors):"), eulerianAlphaCorrectors);
    eulerianForm->addRow(QStringLiteral("Alpha sub-cycles (nSubCycles):"), eulerianAlphaSubCycles);
    eulerianForm->addRow(eulerianMulesCorrection);
    eulerianForm->addRow(QStringLiteral("MULESCorr relaxation (0-1):"), eulerianMulesCorrRelax);
    eulerianForm->addRow(QStringLiteral("vDotResidualAlpha:"), eulerianVDotResidualAlpha);
    eulerianForm->addRow(QStringLiteral("MULES iterations (nIter):"), eulerianMulesIterations);
    eulerianForm->addRow(QStringLiteral("MULES tolerance (tol; 0 disables early stop):"), eulerianMulesTolerance);
    eulerianForm->addRow(eulerianMulesGlobalBounds);
    eulerianForm->addRow(QStringLiteral("MULES extremaCoeff:"), eulerianMulesExtremaCoeff);
    eulerianForm->addRow(QStringLiteral("MULES boundaryExtremaCoeff:"), eulerianMulesBoundaryExtremaCoeff);
    eulerianForm->addRow(QStringLiteral("MULES smoothingCoeff:"), eulerianMulesSmoothingCoeff);
    eulerianForm->addRow(eulerianClip);
    eulerianForm->addRow(QStringLiteral("Energy equation linear solver:"), eulerianEnergySolver);
    eulerianForm->addRow(QStringLiteral("Energy equation smoother:"), eulerianEnergySmoother);
    eulerianForm->addRow(QStringLiteral("Energy equation tolerance:"), eulerianEnergyTolerance);
    eulerianForm->addRow(QStringLiteral("Energy equation relative tolerance:"), eulerianEnergyRelTol);
    eulerianForm->addRow(eulerianPredictMomentum);
    eulerianForm->addRow(eulerianFaceMomentum);
    eulerianForm->addRow(QStringLiteral("Energy correctors (nEnergyCorrectors):"), eulerianEnergyCorrectors);
    eulerianForm->addRow(eulerianDragCorrection);
    eulerianForm->addRow(QStringLiteral("Initial/reference common p_rgh pressure:"), eulerianReferencePressure);
    eulerianForm->addRow(eulerianHeatEnabled);
    eulerianForm->addRow(QStringLiteral("Heat-transfer model:"), eulerianHeatModel);
    eulerianForm->addRow(eulerianSurfaceTension);
    eulerianForm->addRow(QStringLiteral("Surface tension coefficient:"), eulerianSigma);

    const QStringList eulerianHeaders = {
        QStringLiteral("water"), QStringLiteral("1000"), QStringLiteral("0.001"), QStringLiteral("0.2"),
        QStringLiteral("0.0001"), QStringLiteral("1e-6"), QStringLiteral("1"), QStringLiteral("18.015"),
        QStringLiteral("4195"), QStringLiteral("2.289"), QStringLiteral("rhoConst"), QStringLiteral("0"), QStringLiteral("0"),
        QStringLiteral("0.7"), QStringLiteral("0.3"), QStringLiteral("1.0"), QStringLiteral("0.0")};
    const QStringList eulerianAir = {
        QStringLiteral("air"), QStringLiteral("1.2"), QStringLiteral("1.8e-5"), QStringLiteral("0.8"),
        QStringLiteral("0.003"), QStringLiteral("1e-6"), QStringLiteral("1"), QStringLiteral("28.97"),
        QStringLiteral("1007"), QStringLiteral("0.7"), QStringLiteral("perfectGas"), QStringLiteral("0"), QStringLiteral("0"),
        QStringLiteral("0.7"), QStringLiteral("0.3"), QStringLiteral("1.0"), QStringLiteral("0.0")};
    auto setEulerianRow = [eulerianPhaseTable](int row, const QStringList& values) {
        for (int col = 0; col < values.size(); ++col) {
            if (!eulerianPhaseTable->item(row, col))
                eulerianPhaseTable->setItem(row, col, new QTableWidgetItem(values[col]));
            else
                eulerianPhaseTable->item(row, col)->setText(values[col]);
        }
    };
    setEulerianRow(0, eulerianHeaders);
    setEulerianRow(1, eulerianAir);
    for (int row = 2; row < eulerianPhaseTable->rowCount(); ++row) {
        setEulerianRow(row, {QStringLiteral("phase%1").arg(row + 1), QStringLiteral("1000"),
            QStringLiteral("0.001"), QStringLiteral("0"), QStringLiteral("0.001"), QStringLiteral("1e-6"),
            QStringLiteral("0.62"), QStringLiteral("50"), QStringLiteral("1000"), QStringLiteral("1"),
            QStringLiteral("rhoConst"), QStringLiteral("0"), QStringLiteral("0"), QStringLiteral("0.7"),
            QStringLiteral("0.3"), QStringLiteral("1.0"), QStringLiteral("0.0")});
    }
    QObject::connect(eulerianPhaseCount, qOverload<int>(&QSpinBox::valueChanged), eulerianGroup,
        [eulerianPhaseTable, setEulerianRow](int count) {
            const int oldCount = eulerianPhaseTable->rowCount();
            eulerianPhaseTable->setRowCount(count);
            for (int row = oldCount; row < count; ++row) {
                setEulerianRow(row, {QStringLiteral("phase%1").arg(row + 1), QStringLiteral("1000"),
                    QStringLiteral("0.001"), QStringLiteral("0"), QStringLiteral("0.001"), QStringLiteral("1e-6"),
                    QStringLiteral("0.62"), QStringLiteral("50"), QStringLiteral("1000"), QStringLiteral("1"),
                    QStringLiteral("rhoConst"), QStringLiteral("0"), QStringLiteral("0"), QStringLiteral("0.7"),
                    QStringLiteral("0.3"), QStringLiteral("1.0"), QStringLiteral("0.0")});
            }
        });
    auto* phase1Name = new QLineEdit(QStringLiteral("water"), phaseGroup);
    auto* phase2Name = new QLineEdit(QStringLiteral("air"), phaseGroup);
    auto* rho1 = makeNumber(1000.0, 1.0e-9, 1.0e9, 6, QStringLiteral(" kg/m³"));
    auto* mu1 = makeNumber(1.0e-3, 1.0e-12, 1.0e6, 9, QStringLiteral(" Pa·s"));
    auto* rho2 = makeNumber(1.2, 1.0e-9, 1.0e9, 6, QStringLiteral(" kg/m³"));
    auto* mu2 = makeNumber(1.8e-5, 1.0e-12, 1.0e6, 9, QStringLiteral(" Pa·s"));
    auto* sigma = makeNumber(0.07, 0.0, 1.0e6, 8, QStringLiteral(" N/m"));
    auto* vofInitialPressurePa = makeNumber(0.0, -1.0e12, 1.0e12, 8, QStringLiteral(" Pa"));
    auto* gx = makeNumber(0.0, -1.0e6, 1.0e6, 6, QStringLiteral(" m/s²"));
    auto* gy = makeNumber(planarTwoDimensionalMesh ? -9.81 : 0.0, -1.0e6, 1.0e6, 6, QStringLiteral(" m/s²"));
    auto* gz = makeNumber(planarTwoDimensionalMesh ? 0.0 : -9.81, -1.0e6, 1.0e6, 6, QStringLiteral(" m/s²"));
    auto* initialMode = new QComboBox(vofGroup);
    initialMode->addItem(QStringLiteral("Uniform"), QStringLiteral("uniform"));
    initialMode->addItem(QStringLiteral("Box region"), QStringLiteral("box"));
    initialMode->addItem(QStringLiteral("Horizontal free-surface level"), QStringLiteral("horizontalLevel"));
    initialMode->addItem(QStringLiteral("Arbitrary plane"), QStringLiteral("plane"));
    auto* initialAlpha = makeNumber(1.0, 0.0, 1.0, 6, QString());
    auto* backgroundAlpha = makeNumber(0.0, 0.0, 1.0, 6, QString());
    auto* boxAlpha = makeNumber(1.0, 0.0, 1.0, 6, QString());
    auto* freeSurfaceLevel = makeNumber(0.0, -1.0e9, 1.0e9, 9, QStringLiteral(" m"));
    auto* planePointX = makeNumber(0.0, -1.0e9, 1.0e9, 9, QStringLiteral(" m"));
    auto* planePointY = makeNumber(0.0, -1.0e9, 1.0e9, 9, QStringLiteral(" m"));
    auto* planePointZ = makeNumber(0.0, -1.0e9, 1.0e9, 9, QStringLiteral(" m"));
    auto* planeNormalX = makeNumber(0.0, -1.0e9, 1.0e9, 9, QString());
    auto* planeNormalY = makeNumber(0.0, -1.0e9, 1.0e9, 9, QString());
    auto* planeNormalZ = makeNumber(1.0, -1.0e9, 1.0e9, 9, QString());
    auto* waterSide = new QComboBox(vofGroup);
    waterSide->addItem(QStringLiteral("Negative plane side = water"), QStringLiteral("negative"));
    waterSide->addItem(QStringLiteral("Positive plane side = water"), QStringLiteral("positive"));
    auto* initialisationPreview = new QLabel(vofGroup);
    initialisationPreview->setWordWrap(true);
    initialisationPreview->setText(QStringLiteral("Water is initialised on the negative side of the plane; air is on the other side."));
    auto* alphaCorrectors = new QSpinBox(vofGroup);
    alphaCorrectors->setRange(1, 100);
    alphaCorrectors->setValue(2);
    auto* alphaSubCycles = new QSpinBox(vofGroup);
    alphaSubCycles->setRange(1, 100);
    alphaSubCycles->setValue(1);
    auto* mulesIterations = new QSpinBox(vofGroup);
    mulesIterations->setRange(1, 1000);
    mulesIterations->setValue(10);
    auto* mulesTolerance = makeNumber(1.0e-2, 0.0, 1.0e3, 10, QString());
    auto* mulesCorrection = new QCheckBox(QStringLiteral("Enable MULESCorr"), vofGroup);
    mulesCorrection->setChecked(true);
    auto* alphaApplyPrevCorr = new QCheckBox(QStringLiteral("Apply previous alpha compression correction"), vofGroup);
    auto* mulesGlobalBounds = new QCheckBox(QStringLiteral("Use global MULES bounds only"), vofGroup);
    auto* mulesExtremaCoeff = makeNumber(0.0, 0.0, 1.0, 6, QString());
    auto* mulesBoundaryExtremaCoeff = makeNumber(0.0, 0.0, 1.0, 6, QString());
    auto* mulesSmoothingCoeff = makeNumber(0.0, 0.0, 1.0, 6, QString());
    auto* maxAlphaCo = makeNumber(1.0, 1.0e-12, 1.0e3, 8, QString());
    auto* interfaceCompression = makeNumber(1.0, 0.0, 10.0, 6, QString());
    auto* vofAlphaSolver = new QComboBox(vofGroup);
    for (const auto& solver : {QStringLiteral("smoothSolver"), QStringLiteral("PBiCGStab"),
                               QStringLiteral("PBiCG"), QStringLiteral("PCG"), QStringLiteral("GAMG")})
        vofAlphaSolver->addItem(solver, solver);
    auto* vofAlphaSmoother = new QComboBox(vofGroup);
    for (const auto& smoother : {QStringLiteral("symGaussSeidel"), QStringLiteral("GaussSeidel"),
                                 QStringLiteral("DIC"), QStringLiteral("DILU"), QStringLiteral("Jacobi")})
        vofAlphaSmoother->addItem(smoother, smoother);
    auto* vofAlphaTolerance = makeNumber(1.0e-8, 1.0e-14, 1.0, 12, QString());
    auto* vofAlphaRelTol = makeNumber(0.0, 0.0, 1.0, 8, QString());
    auto* alphaBoundaryTable = new QTableWidget(0, 7, vofGroup);
    alphaBoundaryTable->setObjectName(QStringLiteral("vofAlphaBoundaryConditionTable"));
    alphaBoundaryTable->setHorizontalHeaderLabels({QStringLiteral("Mesh patch"), QStringLiteral("Patch role"),
        QStringLiteral("alpha BC override"), QStringLiteral("value"), QStringLiteral("inletValue"),
        QStringLiteral("lowerBound"), QStringLiteral("upperBound")});
    alphaBoundaryTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    alphaBoundaryTable->setMinimumHeight(130);
    alphaBoundaryTable->setMaximumHeight(230);
    auto* xMin = makeNumber(0.0, -1.0e9, 1.0e9, 6, QStringLiteral(" m"));
    auto* yMin = makeNumber(0.0, -1.0e9, 1.0e9, 6, QStringLiteral(" m"));
    auto* zMin = makeNumber(0.0, -1.0e9, 1.0e9, 6, QStringLiteral(" m"));
    auto* xMax = makeNumber(1.0, -1.0e9, 1.0e9, 6, QStringLiteral(" m"));
    auto* yMax = makeNumber(1.0, -1.0e9, 1.0e9, 6, QStringLiteral(" m"));
    auto* zMax = makeNumber(1.0, -1.0e9, 1.0e9, 6, QStringLiteral(" m"));
    phaseForm->addRow(QStringLiteral("Phase 1 (VOF alpha field):"), phase1Name);
    phaseForm->addRow(QStringLiteral("Phase 1 density:"), rho1);
    phaseForm->addRow(QStringLiteral("Phase 1 dynamic viscosity:"), mu1);
    phaseForm->addRow(QStringLiteral("Phase 2:"), phase2Name);
    phaseForm->addRow(QStringLiteral("Phase 2 density:"), rho2);
    phaseForm->addRow(QStringLiteral("Phase 2 dynamic viscosity:"), mu2);
    gravityForm->addRow(QStringLiteral("Gravity X:"), gx);
    gravityForm->addRow(QStringLiteral("Gravity Y:"), gy);
    gravityForm->addRow(QStringLiteral("Gravity Z:"), gz);
    vofForm->addRow(QStringLiteral("Surface tension:"), sigma);
    vofForm->addRow(QStringLiteral("Initial p_rgh [Pa]:"), vofInitialPressurePa);
    vofForm->addRow(QStringLiteral("Initialisation method:"), initialMode);
    vofForm->addRow(QStringLiteral("Uniform / water-side alpha:"), initialAlpha);
    vofForm->addRow(QStringLiteral("Air-side / background alpha:"), backgroundAlpha);
    vofForm->addRow(QStringLiteral("Box region alpha:"), boxAlpha);
    vofForm->addRow(QStringLiteral("Horizontal free-surface Z [m]:"), freeSurfaceLevel);
    vofForm->addRow(QStringLiteral("Plane point X [m]:"), planePointX);
    vofForm->addRow(QStringLiteral("Plane point Y [m]:"), planePointY);
    vofForm->addRow(QStringLiteral("Plane point Z [m]:"), planePointZ);
    vofForm->addRow(QStringLiteral("Plane normal X:"), planeNormalX);
    vofForm->addRow(QStringLiteral("Plane normal Y:"), planeNormalY);
    vofForm->addRow(QStringLiteral("Plane normal Z:"), planeNormalZ);
    vofForm->addRow(QStringLiteral("Water side:"), waterSide);
    vofForm->addRow(initialisationPreview);
    vofForm->addRow(QStringLiteral("Alpha correctors (nCorrectors):"), alphaCorrectors);
    vofForm->addRow(QStringLiteral("Alpha sub-cycles (nAlphaSubCycles):"), alphaSubCycles);
    vofForm->addRow(QStringLiteral("MULES iterations (nIter):"), mulesIterations);
    vofForm->addRow(QStringLiteral("MULES tolerance (tol; 0 disables early stop):"), mulesTolerance);
    vofForm->addRow(mulesCorrection);
    vofForm->addRow(alphaApplyPrevCorr);
    vofForm->addRow(mulesGlobalBounds);
    vofForm->addRow(QStringLiteral("MULES extremaCoeff:"), mulesExtremaCoeff);
    vofForm->addRow(QStringLiteral("MULES boundaryExtremaCoeff:"), mulesBoundaryExtremaCoeff);
    vofForm->addRow(QStringLiteral("MULES smoothingCoeff:"), mulesSmoothingCoeff);
    vofForm->addRow(QStringLiteral("Maximum alpha Courant number (maxAlphaCo):"), maxAlphaCo);
    vofForm->addRow(QStringLiteral("Interface compression coefficient (cAlpha):"), interfaceCompression);
    vofForm->addRow(QStringLiteral("Alpha linear solver:"), vofAlphaSolver);
    vofForm->addRow(QStringLiteral("Alpha linear solver smoother:"), vofAlphaSmoother);
    vofForm->addRow(QStringLiteral("Alpha linear solver tolerance:"), vofAlphaTolerance);
    vofForm->addRow(QStringLiteral("Alpha linear solver relative tolerance:"), vofAlphaRelTol);
    vofForm->addRow(QStringLiteral("Alpha boundary conditions (per mesh patch):"), alphaBoundaryTable);
    vofForm->addRow(QStringLiteral("Box minimum X [m]:"), xMin);
    vofForm->addRow(QStringLiteral("Box minimum Y [m]:"), yMin);
    vofForm->addRow(QStringLiteral("Box minimum Z [m] (3D only):"), zMin);
    vofForm->addRow(QStringLiteral("Box maximum X [m]:"), xMax);
    vofForm->addRow(QStringLiteral("Box maximum Y [m]:"), yMax);
    vofForm->addRow(QStringLiteral("Box maximum Z [m] (3D only):"), zMax);
    // Create a row for every named boundary patch from the current mesh/engineering setup.
    // Values remain phase-specific alpha settings and do not alter U or p_rgh boundaries.
    std::vector<std::string> alphaPatchNames;
    try {
        if (!m_activeProject->metadata.engineering_model.empty()) {
            const auto configured = cfdworkbench::physics::deserializeEngineeringModelConfiguration(
                m_activeProject->metadata.engineering_model);
            for (const auto& patch : configured.boundaryConditions) alphaPatchNames.push_back(patch.name);
        }
    } catch (...) { /* Fall through to mesh-derived defaults. */ }
    if (alphaPatchNames.empty() && m_currentMesh) {
        try {
            const auto defaults = cfdworkbench::physics::makeDefaultEngineeringModelConfiguration(*m_currentMesh);
            for (const auto& patch : defaults.boundaryConditions) alphaPatchNames.push_back(patch.name);
        } catch (...) { /* Native 0/ editor remains available without loaded mesh metadata. */ }
    }
    // A mesh import can clear mesh-bound engineering metadata. In an existing
    // snappy/polyMesh case, the native boundary file is then the reliable patch
    // source; use it to keep the VOF alpha table populated after reopening.
    if (alphaPatchNames.empty()) {
        QString patchCase = m_physicsConfigurationCase;
        if (!isOpenFoamCaseRoot(patchCase)) {
            patchCase.clear();
            for (const auto* reference : {&m_activeProject->metadata.physics_case, &m_activeProject->metadata.active_case}) {
                if (reference->empty()) continue;
                try {
                    const QString candidate = pathString(cfdworkbench::core::resolveWorkspaceAssetReference(
                        m_activeProject->directory, *reference));
                    if (isOpenFoamCaseRoot(candidate)) { patchCase = candidate; break; }
                } catch (...) { }
            }
        }
        if (isOpenFoamCaseRoot(patchCase)) {
            try {
                const auto nativePatches = cfdworkbench::openfoam::PhysicsConfigurationService::discoverPatches(
                    fileSystemPath(patchCase));
                for (const auto& patch : nativePatches) alphaPatchNames.push_back(patch.name);
            } catch (...) { /* Keep model selection available; report patch errors on Apply. */ }
        }
    }
    auto addAlphaBoundaryRow = [alphaBoundaryTable](const QString& patchName,
                                                     const QString& role,
                                                     const QString& type,
                                                     double value, double inletValue,
                                                     double lowerBound, double upperBound) {
        const int row = alphaBoundaryTable->rowCount();
        alphaBoundaryTable->insertRow(row);
        auto* patchItem = new QTableWidgetItem(patchName);
        patchItem->setFlags(patchItem->flags() & ~Qt::ItemIsEditable);
        alphaBoundaryTable->setItem(row, 0, patchItem);
        auto* roleCombo = new QComboBox(alphaBoundaryTable);
        const std::vector<std::pair<QString, QString>> roles = {
            {QStringLiteral("Automatic / mesh-derived"), QStringLiteral("automatic")},
            {QStringLiteral("Water-only inlet"), QStringLiteral("waterInlet")},
            {QStringLiteral("Air-only inlet"), QStringLiteral("airInlet")},
            {QStringLiteral("Mixed-height inlet"), QStringLiteral("mixedInlet")},
            {QStringLiteral("Outlet"), QStringLiteral("outlet")},
            {QStringLiteral("Atmosphere / open top"), QStringLiteral("atmosphere")},
            {QStringLiteral("Wall"), QStringLiteral("wall")},
            {QStringLiteral("Symmetry"), QStringLiteral("symmetry")},
            {QStringLiteral("Wedge"), QStringLiteral("wedge")},
            {QStringLiteral("Empty (2D)"), QStringLiteral("empty")},
            {QStringLiteral("Cyclic"), QStringLiteral("cyclic")},
            {QStringLiteral("Generic patch"), QStringLiteral("generic")}
        };
        for (const auto& item : roles) roleCombo->addItem(item.first, item.second);
        roleCombo->setCurrentIndex(std::max(0, roleCombo->findData(role)));
        alphaBoundaryTable->setCellWidget(row, 1, roleCombo);
        auto* typeCombo = new QComboBox(alphaBoundaryTable);
        const QStringList types = {QStringLiteral("automatic"), QStringLiteral("zeroGradient"),
            QStringLiteral("fixedValue"), QStringLiteral("inletOutlet"), QStringLiteral("variableHeightFlowRate"),
            QStringLiteral("planeProfile"), QStringLiteral("symmetry"), QStringLiteral("wedge"),
            QStringLiteral("empty"), QStringLiteral("cyclic")};
        for (const auto& item : types) typeCombo->addItem(item, item);
        typeCombo->setCurrentIndex(std::max(0, typeCombo->findData(type)));
        alphaBoundaryTable->setCellWidget(row, 2, typeCombo);
        alphaBoundaryTable->setItem(row, 3, new QTableWidgetItem(QString::number(value, 'g', 12)));
        alphaBoundaryTable->setItem(row, 4, new QTableWidgetItem(QString::number(inletValue, 'g', 12)));
        alphaBoundaryTable->setItem(row, 5, new QTableWidgetItem(QString::number(lowerBound, 'g', 12)));
        alphaBoundaryTable->setItem(row, 6, new QTableWidgetItem(QString::number(upperBound, 'g', 12)));
    };
    for (const auto& patchName : alphaPatchNames)
        addAlphaBoundaryRow(QString::fromStdString(patchName), QStringLiteral("automatic"),
            QStringLiteral("automatic"), 1.0, 0.0, 0.0, 1.0);

    if (planarTwoDimensionalMesh) {
        auto* planarNote = new QLabel(QStringLiteral("Planar XY mesh: enter only X/Y coordinates. The Workbench will derive the hidden Z bounds from the saved one-cell extrusion; Gravity Z is fixed to zero."), vofGroup);
        planarNote->setWordWrap(true);
        vofForm->addRow(planarNote);
    }
    contentLayout->addWidget(phaseGroup);
    contentLayout->addWidget(vofGroup);
    contentLayout->addWidget(eulerianGroup);
    contentLayout->addWidget(gravityGroup);
    auto* explanation = new QLabel(&dialog);
    explanation->setWordWrap(true);
    contentLayout->addWidget(explanation);

    // Each multiphase model has its own saved configuration. The selector may
    // switch between VOF and Eulerian without carrying one model's hidden
    // controls into the other model or overwriting the inactive configuration.
    auto restoreMultiphaseForm = [&](const cfdworkbench::physics::MultiphaseModelConfiguration& saved) {
        // Rebuild the alpha patch table from the current mesh every time the
        // model selector changes. This prevents rows from a previous mesh or
        // previously selected model from leaking into the active configuration.
        alphaBoundaryTable->setRowCount(0);
        for (const auto& patchName : alphaPatchNames)
            addAlphaBoundaryRow(QString::fromStdString(patchName), QStringLiteral("automatic"),
                QStringLiteral("automatic"), 1.0, 0.0, 0.0, 1.0);

        if (saved.phases.size() >= 2) {
            phase1Name->setText(QString::fromStdString(saved.phases[0].name));
            phase2Name->setText(QString::fromStdString(saved.phases[1].name));
            rho1->setValue(saved.phases[0].density); mu1->setValue(saved.phases[0].dynamicViscosity);
            rho2->setValue(saved.phases[1].density); mu2->setValue(saved.phases[1].dynamicViscosity);
            if (saved.model == cfdworkbench::physics::PhysicsModelKind::Eulerian) {
                eulerianPhaseCount->setValue(static_cast<int>(saved.phases.size()));
                for (int row = 0; row < static_cast<int>(saved.phases.size()) && row < eulerianPhaseTable->rowCount(); ++row) {
                    const auto& phase = saved.phases[static_cast<std::size_t>(row)];
                    const QStringList values = {
                        QString::fromStdString(phase.name), QString::number(phase.density, 'g', 12),
                        QString::number(phase.dynamicViscosity, 'g', 12), QString::number(phase.initialVolumeFraction, 'g', 12),
                        QString::number(phase.diameter, 'g', 12), QString::number(phase.residualAlpha, 'g', 12),
                        QString::number(phase.alphaMax, 'g', 12), QString::number(phase.molecularWeight, 'g', 12),
                        QString::number(phase.specificHeat, 'g', 12), QString::number(phase.prandtl, 'g', 12),
                        QString::fromStdString(phase.equationOfState), QString::number(phase.initialEnergy, 'g', 12),
                        QString::number(phase.formationEnthalpy, 'g', 12),
                        QString::number(phase.minFullyContinuousAlpha, 'g', 12),
                        QString::number(phase.minPartlyContinuousAlpha, 'g', 12),
                        QString::number(phase.heatMinFullyContinuousAlpha, 'g', 12),
                        QString::number(phase.heatMinPartlyContinuousAlpha, 'g', 12)};
                    setEulerianRow(row, values);
                }
                eulerianDragModel->setCurrentIndex(eulerianDragModel->findData(QString::fromStdString(saved.dragModel)));
                eulerianVirtualMass->setCurrentIndex(eulerianVirtualMass->findData(QString::fromStdString(saved.virtualMassModel)));
                eulerianCvm->setValue(saved.virtualMassCoefficient);
                eulerianSegregatedDragM->setValue(saved.segregatedDragM);
                eulerianSegregatedDragN->setValue(saved.segregatedDragN);
                eulerianHeatResidualAlpha->setValue(saved.heatTransferResidualAlpha);
                eulerianAlphaCorrectors->setValue(static_cast<int>(saved.eulerianAlphaCorrectors));
                eulerianAlphaSubCycles->setValue(static_cast<int>(saved.eulerianAlphaSubCycles));
                eulerianMulesCorrection->setChecked(saved.eulerianMulesCorrection);
                eulerianMulesCorrRelax->setValue(saved.eulerianMulesCorrRelax);
                eulerianVDotResidualAlpha->setValue(saved.eulerianVDotResidualAlpha);
                eulerianMulesIterations->setValue(static_cast<int>(saved.eulerianMulesIterations));
                eulerianMulesTolerance->setValue(saved.eulerianMulesTolerance);
                eulerianMulesGlobalBounds->setChecked(saved.eulerianMulesGlobalBounds);
                eulerianMulesExtremaCoeff->setValue(saved.eulerianMulesExtremaCoeff);
                eulerianMulesBoundaryExtremaCoeff->setValue(saved.eulerianMulesBoundaryExtremaCoeff);
                eulerianMulesSmoothingCoeff->setValue(saved.eulerianMulesSmoothingCoeff);
                eulerianClip->setChecked(saved.eulerianClip);
                eulerianEnergySolver->setCurrentIndex(eulerianEnergySolver->findData(QString::fromStdString(saved.energySolver)));
                eulerianEnergySmoother->setCurrentIndex(eulerianEnergySmoother->findData(QString::fromStdString(saved.energySmoother)));
                eulerianEnergyTolerance->setValue(saved.energyTolerance);
                eulerianEnergyRelTol->setValue(saved.energyRelTol);
                eulerianPredictMomentum->setChecked(saved.predictMomentum);
                eulerianFaceMomentum->setChecked(saved.faceMomentum);
                eulerianEnergyCorrectors->setValue(static_cast<int>(saved.nEnergyCorrectors));
                eulerianDragCorrection->setChecked(saved.dragCorrection);
                eulerianReferencePressure->setValue(saved.referencePressure);
                eulerianHeatModel->setCurrentIndex(eulerianHeatModel->findData(QString::fromStdString(saved.heatTransferModel)));
                eulerianHeatEnabled->setChecked(saved.enableHeatTransfer);
                eulerianSurfaceTension->setChecked(saved.enableSurfaceTension);
                eulerianSigma->setValue(saved.surfaceTension);
            }
        }

        sigma->setValue(saved.surfaceTension);
        vofInitialPressurePa->setValue(saved.vofInitialPressure);
        auto restoredGravity = saved.gravity;
        if (planarTwoDimensionalMesh
            && std::abs(restoredGravity[0]) < 1.0e-12
            && std::abs(restoredGravity[1]) < 1.0e-12
            && std::abs(restoredGravity[2] + 9.81) < 1.0e-6) {
            restoredGravity = {{0.0, -9.81, 0.0}};
        }
        gx->setValue(restoredGravity[0]);
        gy->setValue(restoredGravity[1]);
        gz->setValue(planarTwoDimensionalMesh ? 0.0 : restoredGravity[2]);
        const QString restoredMode = saved.initialFieldMode == cfdworkbench::physics::VofInitialFieldMode::Box
            ? QStringLiteral("box") : saved.initialFieldMode == cfdworkbench::physics::VofInitialFieldMode::HorizontalLevel
            ? QStringLiteral("horizontalLevel") : saved.initialFieldMode == cfdworkbench::physics::VofInitialFieldMode::Plane
            ? QStringLiteral("plane") : QStringLiteral("uniform");
        initialMode->setCurrentIndex(std::max(0, initialMode->findData(restoredMode)));
        initialAlpha->setValue(saved.initialAlpha);
        backgroundAlpha->setValue(saved.backgroundAlpha);
        boxAlpha->setValue(saved.boxAlpha);
        freeSurfaceLevel->setValue(saved.freeSurfaceLevel);
        planePointX->setValue(saved.planePoint[0]); planePointY->setValue(saved.planePoint[1]);
        planePointZ->setValue(saved.planePoint[2]);
        planeNormalX->setValue(saved.planeNormal[0]); planeNormalY->setValue(saved.planeNormal[1]);
        planeNormalZ->setValue(saved.planeNormal[2]);
        waterSide->setCurrentIndex(waterSide->findData(saved.waterOnNegativePlaneSide
            ? QStringLiteral("negative") : QStringLiteral("positive")));
        alphaCorrectors->setValue(static_cast<int>(saved.alphaCorrectors));
        alphaSubCycles->setValue(static_cast<int>(saved.alphaSubCycles));
        mulesIterations->setValue(static_cast<int>(saved.mulesIterations));
        mulesTolerance->setValue(saved.mulesTolerance);
        mulesCorrection->setChecked(saved.mulesCorrection);
        alphaApplyPrevCorr->setChecked(saved.alphaApplyPrevCorr);
        mulesGlobalBounds->setChecked(saved.mulesGlobalBounds);
        mulesExtremaCoeff->setValue(saved.mulesExtremaCoeff);
        mulesBoundaryExtremaCoeff->setValue(saved.mulesBoundaryExtremaCoeff);
        mulesSmoothingCoeff->setValue(saved.mulesSmoothingCoeff);
        maxAlphaCo->setValue(saved.maxAlphaCo);
        interfaceCompression->setValue(saved.interfaceCompressionCoefficient);
        vofAlphaSolver->setCurrentIndex(vofAlphaSolver->findData(QString::fromStdString(saved.vofAlphaSolver)));
        vofAlphaSmoother->setCurrentIndex(vofAlphaSmoother->findData(QString::fromStdString(saved.vofAlphaSmoother)));
        vofAlphaTolerance->setValue(saved.vofAlphaTolerance);
        vofAlphaRelTol->setValue(saved.vofAlphaRelTol);
        for (const auto& patch : saved.alphaBoundaryConditions) {
            int row = -1;
            for (int candidate = 0; candidate < alphaBoundaryTable->rowCount(); ++candidate) {
                const auto* nameItem = alphaBoundaryTable->item(candidate, 0);
                if (nameItem && nameItem->text().toStdString() == patch.patchName) { row = candidate; break; }
            }
            if (row < 0) {
                addAlphaBoundaryRow(QString::fromStdString(patch.patchName),
                    QString::fromLatin1(cfdworkbench::physics::vofAlphaPatchRoleName(patch.role)),
                    QString::fromLatin1(cfdworkbench::physics::vofAlphaBoundaryName(patch.type)),
                    patch.value, patch.inletValue, patch.lowerBound, patch.upperBound);
            } else {
                if (auto* roleCombo = qobject_cast<QComboBox*>(alphaBoundaryTable->cellWidget(row, 1)))
                    roleCombo->setCurrentIndex(std::max(0, roleCombo->findData(
                        QString::fromLatin1(cfdworkbench::physics::vofAlphaPatchRoleName(patch.role)))));
                if (auto* typeCombo = qobject_cast<QComboBox*>(alphaBoundaryTable->cellWidget(row, 2)))
                    typeCombo->setCurrentIndex(std::max(0, typeCombo->findData(
                        QString::fromLatin1(cfdworkbench::physics::vofAlphaBoundaryName(patch.type)))));
                if (alphaBoundaryTable->item(row, 3)) alphaBoundaryTable->item(row, 3)->setText(QString::number(patch.value, 'g', 12));
                if (alphaBoundaryTable->item(row, 4)) alphaBoundaryTable->item(row, 4)->setText(QString::number(patch.inletValue, 'g', 12));
                if (alphaBoundaryTable->item(row, 5)) alphaBoundaryTable->item(row, 5)->setText(QString::number(patch.lowerBound, 'g', 12));
                if (alphaBoundaryTable->item(row, 6)) alphaBoundaryTable->item(row, 6)->setText(QString::number(patch.upperBound, 'g', 12));
            }
        }
        xMin->setValue(saved.boxMinimum[0]); yMin->setValue(saved.boxMinimum[1]); zMin->setValue(saved.boxMinimum[2]);
        xMax->setValue(saved.boxMaximum[0]); yMax->setValue(saved.boxMaximum[1]); zMax->setValue(saved.boxMaximum[2]);
    };

    auto restoreSelectedModelSetup = [&]() {
        const auto selected = modelSelector->currentData().toString();
        // Single-phase has its own Engineering Model editor. Do not interpret
        // its empty multiphase cache as Eulerian defaults or mutate hidden
        // multiphase controls while the single-phase model is selected.
        if (selected != QStringLiteral("vof") && selected != QStringLiteral("eulerian")) return;
        const auto model = selected == QStringLiteral("vof")
            ? cfdworkbench::physics::PhysicsModelKind::VOF
            : cfdworkbench::physics::PhysicsModelKind::Eulerian;
        const auto serialized = serializedMultiphaseSetupForModel(m_activeProject->metadata, model);
        if (!serialized.empty()) {
            try {
                const auto saved = cfdworkbench::physics::deserializeMultiphaseModelConfiguration(serialized);
                if (saved.model != model)
                    throw std::runtime_error("The saved multiphase setup model does not match the selected physics model.");
                restoreMultiphaseForm(saved);
            } catch (const std::exception& error) {
                appendConsoleMessage(QStringLiteral("Saved %1 settings could not be restored: %2")
                    .arg(selected.toUpper(), QString::fromUtf8(error.what())));
            }
            return;
        }

        // A model with no saved configuration starts from model defaults rather
        // than inheriting hidden values from whichever model was previously shown.
        cfdworkbench::physics::MultiphaseModelConfiguration defaults;
        defaults.model = model;
        defaults.phases = {{"water", 1000.0, 1.0e-3}, {"air", 1.2, 1.8e-5}};
        restoreMultiphaseForm(defaults);
    };
    restoreSelectedModelSetup();
    const auto setPhysicsFieldVisible = [](QFormLayout* layout, QWidget* field, bool visible) {
        if (field == nullptr) return;
        field->setVisible(visible);
        if (layout != nullptr) {
            if (QWidget* label = layout->labelForField(field)) label->setVisible(visible);
        }
    };
    auto updateRegionVisibility = [vofForm, initialMode, initialAlpha, backgroundAlpha, boxAlpha,
                                   freeSurfaceLevel, planePointX, planePointY, planePointZ,
                                   planeNormalX, planeNormalY, planeNormalZ, waterSide, initialisationPreview,
                                   xMin, yMin, zMin, xMax, yMax, zMax,
                                   meshForPreview = m_currentMesh,
                                   planarTwoDimensionalMesh, setPhysicsFieldVisible]() {
        const QString mode = initialMode->currentData().toString();
        const bool boxMode = mode == QStringLiteral("box");
        const bool horizontalMode = mode == QStringLiteral("horizontalLevel");
        const bool planeMode = mode == QStringLiteral("plane");
        const bool planeInitialisation = horizontalMode || planeMode;
        setPhysicsFieldVisible(vofForm, initialAlpha, !boxMode);
        setPhysicsFieldVisible(vofForm, backgroundAlpha, boxMode || planeInitialisation);
        setPhysicsFieldVisible(vofForm, boxAlpha, boxMode);
        setPhysicsFieldVisible(vofForm, freeSurfaceLevel, horizontalMode);
        setPhysicsFieldVisible(vofForm, planePointX, planeMode);
        setPhysicsFieldVisible(vofForm, planePointY, planeMode);
        setPhysicsFieldVisible(vofForm, planePointZ, planeMode);
        setPhysicsFieldVisible(vofForm, planeNormalX, planeMode);
        setPhysicsFieldVisible(vofForm, planeNormalY, planeMode);
        setPhysicsFieldVisible(vofForm, planeNormalZ, planeMode);
        setPhysicsFieldVisible(vofForm, waterSide, planeInitialisation);
        setPhysicsFieldVisible(vofForm, initialisationPreview, planeInitialisation);
        setPhysicsFieldVisible(vofForm, xMin, boxMode);
        setPhysicsFieldVisible(vofForm, yMin, boxMode);
        setPhysicsFieldVisible(vofForm, xMax, boxMode);
        setPhysicsFieldVisible(vofForm, yMax, boxMode);
        setPhysicsFieldVisible(vofForm, zMin, boxMode && !planarTwoDimensionalMesh);
        setPhysicsFieldVisible(vofForm, zMax, boxMode && !planarTwoDimensionalMesh);
        if (horizontalMode || planeMode) {
            const bool negativeWater = waterSide->currentData().toString() == QStringLiteral("negative");
            const double pointX = horizontalMode ? 0.0 : planePointX->value();
            const double pointY = horizontalMode ? 0.0 : planePointY->value();
            const double pointZ = horizontalMode ? freeSurfaceLevel->value() : planePointZ->value();
            std::array<double, 3> normal = horizontalMode
                ? std::array<double, 3>{{0.0, 0.0, 1.0}}
                : std::array<double, 3>{{planeNormalX->value(), planeNormalY->value(), planeNormalZ->value()}};
            const double magnitude = std::sqrt(normal[0]*normal[0] + normal[1]*normal[1] + normal[2]*normal[2]);
            bool cutsMesh = false;
            bool hasMeshPoints = false;
            if (meshForPreview && !meshForPreview->points.empty() && magnitude > 1.0e-24) {
                double minimumDistance = std::numeric_limits<double>::max();
                double maximumDistance = -std::numeric_limits<double>::max();
                for (const auto& point : meshForPreview->points) {
                    const double distance = ((point.x-pointX)*normal[0] + (point.y-pointY)*normal[1]
                        + (point.z-pointZ)*normal[2])/magnitude;
                    minimumDistance = std::min(minimumDistance, distance);
                    maximumDistance = std::max(maximumDistance, distance);
                }
                constexpr double planeTolerance = 1.0e-10;
                cutsMesh = minimumDistance < -planeTolerance && maximumDistance > planeTolerance;
                hasMeshPoints = true;
            }
            QString preview;
            if (horizontalMode) {
                preview = negativeWater
                    ? QStringLiteral("Water is below Z = %1 m and air is above it.")
                        .arg(freeSurfaceLevel->value(), 0, 'g', 9)
                    : QStringLiteral("Water is above Z = %1 m and air is below it.")
                        .arg(freeSurfaceLevel->value(), 0, 'g', 9);
            } else {
                const QString water = negativeWater ? QStringLiteral("negative") : QStringLiteral("positive");
                preview = QStringLiteral("Plane through (%1, %2, %3) m, normal (%4, %5, %6). Water occupies the %7 signed-distance side.")
                    .arg(pointX, 0, 'g', 6).arg(pointY, 0, 'g', 6).arg(pointZ, 0, 'g', 6)
                    .arg(normal[0], 0, 'g', 6).arg(normal[1], 0, 'g', 6).arg(normal[2], 0, 'g', 6).arg(water);
            }
            if (hasMeshPoints && !cutsMesh)
                preview += QStringLiteral(" Warning: this plane does not cross the mesh point bounds, so the initial field may contain only one phase. Check the mesh coordinate units and plane position.");
            else
                preview += QStringLiteral(" Intersected cells receive geometric fractional alpha values.");
            initialisationPreview->setText(preview);
        }
    };
    connect(initialMode, qOverload<int>(&QComboBox::currentIndexChanged), &dialog,
        [updateRegionVisibility](int) { updateRegionVisibility(); });
    for (QDoubleSpinBox* control : {freeSurfaceLevel, planePointX, planePointY, planePointZ,
                                   planeNormalX, planeNormalY, planeNormalZ})
        connect(control, qOverload<double>(&QDoubleSpinBox::valueChanged), &dialog,
            [updateRegionVisibility](double) { updateRegionVisibility(); });
    connect(waterSide, qOverload<int>(&QComboBox::currentIndexChanged), &dialog,
        [updateRegionVisibility](int) { updateRegionVisibility(); });

    auto updateVisibility = [phaseGroup, vofGroup, eulerianGroup, gravityGroup, explanation,
                             alphaBoundaryTable, modelSelector, planarTwoDimensionalMesh, gz,
                             updateRegionVisibility, setPhysicsFieldVisible, gravityForm,
                             vofAlphaSolver, vofAlphaSmoother, eulerianEnergySolver, eulerianEnergySmoother]() {
        const QString selected = modelSelector->currentData().toString();
        const bool vof = selected == QStringLiteral("vof");
        const bool eulerian = selected == QStringLiteral("eulerian");
        phaseGroup->setVisible(vof);
        vofGroup->setVisible(vof);
        alphaBoundaryTable->setVisible(vof);
        eulerianGroup->setVisible(eulerian);
        gravityGroup->setVisible(vof || eulerian);
        setPhysicsFieldVisible(gravityForm, gz, !planarTwoDimensionalMesh);
        updateRegionVisibility();
        vofAlphaSmoother->setEnabled(vofAlphaSolver->currentData().toString() == QStringLiteral("smoothSolver")
                                     || vofAlphaSolver->currentData().toString() == QStringLiteral("GAMG"));
        eulerianEnergySmoother->setEnabled(eulerianEnergySolver->currentData().toString() == QStringLiteral("smoothSolver")
                                            || eulerianEnergySolver->currentData().toString() == QStringLiteral("GAMG"));
        explanation->setText(vof
            ? (planarTwoDimensionalMesh
                ? QStringLiteral("Foundation 14 incompressibleVoF: two incompressible phases, transported alpha.<phase1>, native p_rgh/U fields, surface tension, initial-region settings, alpha correctors/sub-cycles, MULES iterations/tolerance/bounds coefficients, previous-correction switch, cAlpha, alpha linear solver/tolerances and maxAlphaCo. This XY mesh is extruded internally by one cell through Z; enter only X/Y region bounds. The default gravity is in-plane -Y. Initial p_rgh is specified in Pa; legacy saved kinematic values are converted during migration. Per-patch pressure entries are converted from the Engineering Model kinematic-pressure inputs to Pa. VOF uses the Foundation 14 mixture momentum-transport model with supported Laminar, RAS, or LES selections.")
                : QStringLiteral("Foundation 14 incompressibleVoF: two incompressible phases, transported alpha.<phase1>, native p_rgh/U fields, surface tension, initial-region settings, alpha correctors/sub-cycles, MULES iterations/tolerance/bounds coefficients, previous-correction switch, cAlpha, alpha linear solver/tolerances and maxAlphaCo. Define the initial box with X/Y/Z bounds. Initial p_rgh is specified in Pa; legacy saved kinematic values are converted during migration. Per-patch pressure entries are converted from the Engineering Model kinematic-pressure inputs to Pa. VOF uses the Foundation 14 mixture momentum-transport model with supported Laminar, RAS, or LES selections."))
            : eulerian
                ? QStringLiteral("Foundation 14 multiphaseEuler uses common p_rgh and phase-specific alpha.<phase>, U.<phase> and e.<phase> fields. Edit each phase material (including initial e and formation enthalpy), diameter, residualAlpha, alphaMax, EOS, Cp, Pr, phase/heat blending, drag, virtual-mass, heat-transfer, surface-tension, alpha/MULES controls, momentum predictor, face momentum, drag correction, energy correctors/solver and common p_rgh reference pressure here. Advanced interaction coefficients, boundary fields, schemes, PIMPLE and runtime controls are in the Multiphase Simulation Inputs native directories. The selected supported turbulence model is instantiated independently for each phase using native constant/momentumTransport.<phase> dictionaries and phase-grouped turbulence fields.")
                : QStringLiteral("Single-phase incompressible remains the existing default workflow. Its engineering model, case generation, solver launch, monitoring, and result pipeline are kept on their original path."));
    };
    connect(modelSelector, qOverload<int>(&QComboBox::currentIndexChanged), &dialog,
            [updateVisibility](int) { updateVisibility(); });
    connect(modelSelector, qOverload<int>(&QComboBox::currentIndexChanged), &dialog,
            [restoreSelectedModelSetup](int) { restoreSelectedModelSetup(); });
    connect(vofAlphaSolver, qOverload<int>(&QComboBox::currentIndexChanged), &dialog,
            [updateVisibility](int) { updateVisibility(); });
    connect(eulerianEnergySolver, qOverload<int>(&QComboBox::currentIndexChanged), &dialog,
            [updateVisibility](int) { updateVisibility(); });
    updateVisibility();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;

    const QString selectedModel = modelSelector->currentData().toString();
    try {
        if (selectedModel == QStringLiteral("singlePhase")) {
            m_activeProject->metadata.physics_model = "singlePhase";
            // Keep the VOF and Eulerian configurations cached independently.
            // Only clear the legacy active-model mirror used by older code.
            m_activeProject->metadata.multiphase_model_setup.clear();
        } else {
            cfdworkbench::physics::MultiphaseModelConfiguration setup;
            setup.model = cfdworkbench::physics::physicsModelFromName(selectedModel.toStdString());
            if (setup.model == cfdworkbench::physics::PhysicsModelKind::Eulerian) {
                setup.phases.clear();
                for (int row = 0; row < eulerianPhaseTable->rowCount(); ++row) {
                    auto cell = [eulerianPhaseTable, row](int column) -> QString {
                        const auto* item = eulerianPhaseTable->item(row, column);
                        return item ? item->text().trimmed() : QString();
                    };
                    cfdworkbench::physics::PhaseMaterialProperties phase;
                    phase.name = cell(0).toStdString();
                    bool numericOk = true;
                    auto numberCell = [&](int column) {
                        bool ok = false;
                        const double value = cell(column).toDouble(&ok);
                        numericOk = numericOk && ok;
                        return value;
                    };
                    phase.density = numberCell(1);
                    phase.dynamicViscosity = numberCell(2);
                    phase.initialVolumeFraction = numberCell(3);
                    phase.diameter = numberCell(4);
                    phase.residualAlpha = numberCell(5);
                    phase.alphaMax = numberCell(6);
                    phase.molecularWeight = numberCell(7);
                    phase.specificHeat = numberCell(8);
                    phase.prandtl = numberCell(9);
                    phase.equationOfState = cell(10).toStdString();
                    phase.initialEnergy = numberCell(11);
                    phase.formationEnthalpy = numberCell(12);
                    phase.minFullyContinuousAlpha = numberCell(13);
                    phase.minPartlyContinuousAlpha = numberCell(14);
                    phase.heatMinFullyContinuousAlpha = numberCell(15);
                    phase.heatMinPartlyContinuousAlpha = numberCell(16);
                    if (!numericOk)
                        throw std::runtime_error("Every numeric Eulerian phase-table value must be a valid number. Check rho, mu, alpha0, diameter, residualAlpha, alphaMax, MW, Cp, Pr, initial e, hf, phase blending and heat blending thresholds.");
                    setup.phases.push_back(std::move(phase));
                }
                setup.dragModel = eulerianDragModel->currentData().toString().toStdString();
                setup.virtualMassModel = eulerianVirtualMass->currentData().toString().toStdString();
                setup.virtualMassCoefficient = eulerianCvm->value();
                setup.segregatedDragM = eulerianSegregatedDragM->value();
                setup.segregatedDragN = eulerianSegregatedDragN->value();
                setup.heatTransferResidualAlpha = eulerianHeatResidualAlpha->value();
                setup.eulerianAlphaCorrectors = static_cast<unsigned>(eulerianAlphaCorrectors->value());
                setup.eulerianAlphaSubCycles = static_cast<unsigned>(eulerianAlphaSubCycles->value());
                setup.eulerianMulesCorrection = eulerianMulesCorrection->isChecked();
                setup.eulerianMulesCorrRelax = eulerianMulesCorrRelax->value();
                setup.eulerianVDotResidualAlpha = eulerianVDotResidualAlpha->value();
                setup.eulerianMulesIterations = static_cast<unsigned>(eulerianMulesIterations->value());
                setup.eulerianMulesTolerance = eulerianMulesTolerance->value();
                setup.eulerianMulesGlobalBounds = eulerianMulesGlobalBounds->isChecked();
                setup.eulerianMulesExtremaCoeff = eulerianMulesExtremaCoeff->value();
                setup.eulerianMulesBoundaryExtremaCoeff = eulerianMulesBoundaryExtremaCoeff->value();
                setup.eulerianMulesSmoothingCoeff = eulerianMulesSmoothingCoeff->value();
                setup.eulerianClip = eulerianClip->isChecked();
                setup.energySolver = eulerianEnergySolver->currentData().toString().toStdString();
                setup.energySmoother = eulerianEnergySmoother->currentData().toString().toStdString();
                setup.energyTolerance = eulerianEnergyTolerance->value();
                setup.energyRelTol = eulerianEnergyRelTol->value();
                setup.predictMomentum = eulerianPredictMomentum->isChecked();
                setup.faceMomentum = eulerianFaceMomentum->isChecked();
                setup.nEnergyCorrectors = static_cast<unsigned>(eulerianEnergyCorrectors->value());
                setup.dragCorrection = eulerianDragCorrection->isChecked();
                setup.referencePressure = eulerianReferencePressure->value();
                setup.heatTransferModel = eulerianHeatModel->currentData().toString().toStdString();
                setup.enableHeatTransfer = eulerianHeatEnabled->isChecked();
                setup.enableSurfaceTension = eulerianSurfaceTension->isChecked();
                setup.surfaceTension = eulerianSigma->value();
            } else {
                setup.phases = {
                    {phase1Name->text().trimmed().toStdString(), rho1->value(), mu1->value()},
                    {phase2Name->text().trimmed().toStdString(), rho2->value(), mu2->value()}
                };
                setup.surfaceTension = sigma->value();
                setup.vofInitialPressure = vofInitialPressurePa->value();
                const QString initialisationMode = initialMode->currentData().toString();
                setup.initialFieldMode = initialisationMode == QStringLiteral("box")
                    ? cfdworkbench::physics::VofInitialFieldMode::Box
                    : initialisationMode == QStringLiteral("horizontalLevel")
                    ? cfdworkbench::physics::VofInitialFieldMode::HorizontalLevel
                    : initialisationMode == QStringLiteral("plane")
                    ? cfdworkbench::physics::VofInitialFieldMode::Plane
                    : cfdworkbench::physics::VofInitialFieldMode::Uniform;
                setup.initialAlpha = initialAlpha->value();
                setup.backgroundAlpha = backgroundAlpha->value();
                setup.boxAlpha = boxAlpha->value();
                setup.freeSurfaceLevel = freeSurfaceLevel->value();
                setup.planePoint = {{planePointX->value(), planePointY->value(), planePointZ->value()}};
                setup.planeNormal = {{planeNormalX->value(), planeNormalY->value(), planeNormalZ->value()}};
                setup.waterOnNegativePlaneSide = waterSide->currentData().toString() == QStringLiteral("negative");
                setup.alphaCorrectors = static_cast<unsigned>(alphaCorrectors->value());
                setup.alphaSubCycles = static_cast<unsigned>(alphaSubCycles->value());
                setup.mulesIterations = static_cast<unsigned>(mulesIterations->value());
                setup.mulesTolerance = mulesTolerance->value();
                setup.mulesCorrection = mulesCorrection->isChecked();
                setup.alphaApplyPrevCorr = alphaApplyPrevCorr->isChecked();
                setup.mulesGlobalBounds = mulesGlobalBounds->isChecked();
                setup.mulesExtremaCoeff = mulesExtremaCoeff->value();
                setup.mulesBoundaryExtremaCoeff = mulesBoundaryExtremaCoeff->value();
                setup.mulesSmoothingCoeff = mulesSmoothingCoeff->value();
                setup.maxAlphaCo = maxAlphaCo->value();
                setup.interfaceCompressionCoefficient = interfaceCompression->value();
                setup.vofAlphaSolver = vofAlphaSolver->currentData().toString().toStdString();
                setup.vofAlphaSmoother = vofAlphaSmoother->currentData().toString().toStdString();
                setup.vofAlphaTolerance = vofAlphaTolerance->value();
                setup.vofAlphaRelTol = vofAlphaRelTol->value();
                for (int row = 0; row < alphaBoundaryTable->rowCount(); ++row) {
                    const auto* nameItem = alphaBoundaryTable->item(row, 0);
                    auto* roleCombo = qobject_cast<QComboBox*>(alphaBoundaryTable->cellWidget(row, 1));
                    auto* typeCombo = qobject_cast<QComboBox*>(alphaBoundaryTable->cellWidget(row, 2));
                    const auto* valueItem = alphaBoundaryTable->item(row, 3);
                    const auto* inletItem = alphaBoundaryTable->item(row, 4);
                    const auto* lowerItem = alphaBoundaryTable->item(row, 5);
                    const auto* upperItem = alphaBoundaryTable->item(row, 6);
                    if (!nameItem || !roleCombo || !typeCombo || !valueItem || !inletItem || !lowerItem || !upperItem) continue;
                    bool valueOk = false, inletOk = false, lowerOk = false, upperOk = false;
                    const double boundaryValue = valueItem->text().toDouble(&valueOk);
                    const double inletValue = inletItem->text().toDouble(&inletOk);
                    const double lowerBound = lowerItem->text().toDouble(&lowerOk);
                    const double upperBound = upperItem->text().toDouble(&upperOk);
                    if (!valueOk || !inletOk || !lowerOk || !upperOk)
                        throw std::runtime_error("VOF alpha boundary values and bounds must be numeric for every mesh patch.");
                    cfdworkbench::physics::VofPatchBoundaryCondition patch;
                    patch.patchName = nameItem->text().toStdString();
                    const QString role = roleCombo->currentData().toString();
                    if (role == QStringLiteral("waterInlet")) patch.role = cfdworkbench::physics::VofAlphaPatchRole::WaterInlet;
                    else if (role == QStringLiteral("airInlet")) patch.role = cfdworkbench::physics::VofAlphaPatchRole::AirInlet;
                    else if (role == QStringLiteral("mixedInlet")) patch.role = cfdworkbench::physics::VofAlphaPatchRole::MixedInlet;
                    else if (role == QStringLiteral("outlet")) patch.role = cfdworkbench::physics::VofAlphaPatchRole::Outlet;
                    else if (role == QStringLiteral("atmosphere")) patch.role = cfdworkbench::physics::VofAlphaPatchRole::Atmosphere;
                    else if (role == QStringLiteral("wall")) patch.role = cfdworkbench::physics::VofAlphaPatchRole::Wall;
                    else if (role == QStringLiteral("symmetry")) patch.role = cfdworkbench::physics::VofAlphaPatchRole::Symmetry;
                    else if (role == QStringLiteral("wedge")) patch.role = cfdworkbench::physics::VofAlphaPatchRole::Wedge;
                    else if (role == QStringLiteral("empty")) patch.role = cfdworkbench::physics::VofAlphaPatchRole::Empty;
                    else if (role == QStringLiteral("cyclic")) patch.role = cfdworkbench::physics::VofAlphaPatchRole::Cyclic;
                    else if (role == QStringLiteral("generic")) patch.role = cfdworkbench::physics::VofAlphaPatchRole::Generic;
                    else patch.role = cfdworkbench::physics::VofAlphaPatchRole::Automatic;
                    const QString type = typeCombo->currentData().toString();
                    if (type == QStringLiteral("zeroGradient")) patch.type = cfdworkbench::physics::VofAlphaBoundaryType::ZeroGradient;
                    else if (type == QStringLiteral("fixedValue")) patch.type = cfdworkbench::physics::VofAlphaBoundaryType::FixedValue;
                    else if (type == QStringLiteral("inletOutlet")) patch.type = cfdworkbench::physics::VofAlphaBoundaryType::InletOutlet;
                    else if (type == QStringLiteral("variableHeightFlowRate")) patch.type = cfdworkbench::physics::VofAlphaBoundaryType::VariableHeightFlowRate;
                    else if (type == QStringLiteral("planeProfile")) patch.type = cfdworkbench::physics::VofAlphaBoundaryType::PlaneProfile;
                    else if (type == QStringLiteral("symmetry")) patch.type = cfdworkbench::physics::VofAlphaBoundaryType::Symmetry;
                    else if (type == QStringLiteral("wedge")) patch.type = cfdworkbench::physics::VofAlphaBoundaryType::Wedge;
                    else if (type == QStringLiteral("empty")) patch.type = cfdworkbench::physics::VofAlphaBoundaryType::Empty;
                    else if (type == QStringLiteral("cyclic")) patch.type = cfdworkbench::physics::VofAlphaBoundaryType::Cyclic;
                    else patch.type = cfdworkbench::physics::VofAlphaBoundaryType::Automatic;
                    patch.value = boundaryValue;
                    patch.inletValue = inletValue;
                    patch.lowerBound = lowerBound;
                    patch.upperBound = upperBound;
                    setup.alphaBoundaryConditions.push_back(std::move(patch));
                }
                setup.boxMinimum = {{xMin->value(), yMin->value(), zMin->value()}};
                setup.boxMaximum = {{xMax->value(), yMax->value(), zMax->value()}};
            }
            setup.gravity = {{gx->value(), gy->value(), planarTwoDimensionalMesh ? 0.0 : gz->value()}};
            const auto issues = cfdworkbench::physics::validateMultiphaseModelConfiguration(setup);
            if (!issues.empty()) {
                QMessageBox::warning(this, QStringLiteral("Invalid Multiphase Model"),
                    QString::fromStdString(issues.front()));
                return;
            }
            m_activeProject->metadata.physics_model = selectedModel.toStdString();
            storeMultiphaseSetupForModel(m_activeProject->metadata, setup);
        }
        markProjectWorkspaceDirty();
        m_projectStore.save(*m_activeProject);
        updateProjectUi();

    } catch (const std::exception& error) {
        QMessageBox::warning(this, QStringLiteral("Could Not Save Physics Model"),
            QString::fromUtf8(error.what()));
        return;
    }

    // Retain the existing Engineering Model editor for mesh-bound material,
    // velocity, turbulence and physical-patch setup.
    configurePhysics(QStringLiteral("models"));
}

void MainWindow::configureNumericalSchemes()
{
    if (!m_activeProject) {
        QMessageBox::information(this, QStringLiteral("fvSchemes"),
            QStringLiteral("Create or open a CFD Workbench project first."));
        return;
    }
    if (isGeneratedOpenFoamCaseRoot(m_physicsConfigurationCase)) {
        openNativeOpenFoamCaseBrowser(QStringLiteral("system"));
        return;
    }
    configureProjectSimulationSetup(1);
}

void MainWindow::configurePhysics(const QString& initialPage)
{
    if (m_openFoamPanel != nullptr && m_openFoamPanel->solverRunning()) {
        QMessageBox::warning(this, QStringLiteral("OpenFOAM Case Is Running"),
            QStringLiteral("Stop the active solver before changing physics, material properties or boundary conditions. Case dictionaries are not modified while foamRun is active."));
        return;
    }
    if (!m_activeProject) {
        QMessageBox::information(this, QStringLiteral("Physics Setup"),
                                 QStringLiteral("Create or open a CFD project before configuring physics."));
        return;
    }

    if (!isGeneratedOpenFoamCaseRoot(m_physicsConfigurationCase)) {
        m_physicsConfigurationCase.clear();
        for (const auto* reference : {&m_activeProject->metadata.physics_case,
                                      &m_activeProject->metadata.active_case,
                                      &m_activeProject->metadata.mesh_workspace}) {
            if (reference->empty()) continue;
            try {
                const QString candidate = pathString(cfdworkbench::core::resolveWorkspaceAssetReference(
                    m_activeProject->directory, *reference));
                if (isOpenFoamCaseRoot(candidate)) {
                    m_physicsConfigurationCase = candidate;
                    break;
                }
            } catch (...) { }
        }
    }

    const bool hasUsableCaseForPatchSetup = isGeneratedOpenFoamCaseRoot(m_physicsConfigurationCase);
    if (hasUsableCaseForPatchSetup && initialPage != QStringLiteral("cellZones")) {
        const QString nativeDirectory = initialPage == QStringLiteral("models")
            ? QStringLiteral("constant") : (initialPage == QStringLiteral("boundaries")
                || initialPage == QStringLiteral("initialConditions") ? QStringLiteral("0") : QString());
        openNativeOpenFoamCaseBrowser(nativeDirectory);
        return;
    }

    if (m_currentMesh
        && (m_currentMesh->topological_dimension == 2 || m_currentMesh->topological_dimension == 3)
        && (!hasUsableCaseForPatchSetup || initialPage == QStringLiteral("cellZones"))) {
        try {
            auto seed = cfdworkbench::physics::makeDefaultEngineeringModelConfiguration(*m_currentMesh);
            bool restoredModel = false;
            if (!m_activeProject->metadata.engineering_model.empty()) {
                try {
                    auto saved = cfdworkbench::physics::deserializeEngineeringModelConfiguration(
                        m_activeProject->metadata.engineering_model);
                    const auto savedIssues = cfdworkbench::physics::validateEngineeringModelConfiguration(*m_currentMesh, saved);
                    if (savedIssues.empty()) {
                        seed = std::move(saved);
                        restoredModel = true;
                    } else {
                        appendConsoleMessage(QStringLiteral("Saved engineering model does not match the current mesh; defaults are shown and the previous saved data is retained until a new configuration is accepted."));
                    }
                } catch (const std::exception& error) {
                    appendConsoleMessage(QStringLiteral("Saved engineering model could not be read: %1").arg(QString::fromUtf8(error.what())));
                }
            }

            const bool eulerianTurbulenceChoices = m_activeProject->metadata.physics_model == "eulerian";
            EngineeringModelSetupDialog dialog(*m_currentMesh, restoredModel ? &seed : nullptr,
                                                this, initialPage, eulerianTurbulenceChoices);
            if (dialog.exec() != QDialog::Accepted) return;
            const auto configuration = dialog.configuration();
            const auto issues = cfdworkbench::physics::validateEngineeringModelConfiguration(*m_currentMesh, configuration);
            if (!issues.empty()) {
                QString message;
                for (const auto& issue : issues) {
                    if (!message.isEmpty()) message += QLatin1Char('\n');
                    message += QString::fromUtf8(issue.c_str());
                }
                QMessageBox::warning(this, QStringLiteral("Invalid Engineering Model"), message);
                return;
            }

            m_activeProject->metadata.engineering_model =
                cfdworkbench::physics::serializeEngineeringModelConfiguration(configuration);
            m_activeProject->metadata.physics_summary =
                cfdworkbench::physics::summarizeEngineeringModelConfiguration(configuration);
            m_physicsConfigurationSummary = QString::fromUtf8(m_activeProject->metadata.physics_summary.c_str());
            markProjectWorkspaceDirty();
            appendConsoleMessage(QStringLiteral("Saved the engineering model against the prepared mesh signature."));
            appendConsoleMessage(QStringLiteral("Material: %1; density: %2 kg/m3; dynamic viscosity: %3 Pa.s; kinematic viscosity: %4 m2/s.")
                .arg(QString::fromStdString(configuration.materialName))
                .arg(configuration.density, 0, 'g', 8)
                .arg(configuration.dynamicViscosity, 0, 'g', 8)
                .arg(configuration.dynamicViscosity / configuration.density, 0, 'g', 8));
            appendConsoleMessage(QStringLiteral("Saved %1 physical domain region(s) and %2 physical boundary patch(es) as mesh-bound engineering metadata. Generate the OpenFOAM case and convert the mesh before using the unified case physics editor to write native dictionaries.")
                .arg(static_cast<qulonglong>(configuration.cellZones.size()))
                .arg(static_cast<qulonglong>(configuration.boundaryConditions.size())));
            refreshTreePresentation();
            if (m_simulationTree != nullptr) updatePropertiesForItem(m_simulationTree->currentItem());
            statusBar()->showMessage(QStringLiteral("Engineering model saved with the project"), 7000);
            QMessageBox::information(this, QStringLiteral("Engineering Model Saved"),
                QStringLiteral("The incompressible engineering model was validated against the prepared mesh and saved in project.cfdw.\n\n"
                               "Material: %1\nDomain regions: %2\nBoundary patches: %3\n\n"
                               "Physics and boundary settings are stored in the project first. Generate OpenFOAM Case creates the case afterward; mesh conversion, checkMesh and solver execution are separate steps.")
                    .arg(QString::fromStdString(configuration.materialName))
                    .arg(static_cast<qulonglong>(configuration.cellZones.size()))
                    .arg(static_cast<qulonglong>(configuration.boundaryConditions.size())));
        } catch (const std::exception& error) {
            const QString message = QString::fromUtf8(error.what());
            appendConsoleMessage(QStringLiteral("Engineering setup failed: %1").arg(message));
            QMessageBox::warning(this, QStringLiteral("Engineering Setup Unavailable"), message);
        }
        return;
    }

    // A project without a mesh or generated case is a valid pre-processing
    // state. Do not turn a Simulation Tree click into an implicit request to
    // browse for an OpenFOAM case. Patch-dependent physics requires a mesh;
    // editing an existing case remains available when one is explicitly active.
    if (!m_currentMesh && !hasUsableCaseForPatchSetup) {
        QMessageBox::information(this, QStringLiteral("Physics Setup"),
            QStringLiteral("No geometry or mesh is loaded yet. Import geometry and generate a mesh before configuring patch-dependent physics.\n\n"
                           "You do not need an OpenFOAM case at this stage. The project will retain its engineering configuration, and Generate OpenFOAM Case will create the case later."));
        return;
    }

    std::filesystem::path defaultCase = m_activeProject->directory / "case" / "OpenFOAM14";
    if (!m_physicsConfigurationCase.isEmpty()) {
        const auto sessionCase = fileSystemPath(m_physicsConfigurationCase);
        if (std::filesystem::is_directory(sessionCase)) defaultCase = sessionCase;
    }
    if (m_currentMesh
        && m_currentMesh->format == cfdworkbench::mesh::MeshFormat::OpenFoamPolyMesh
        && !m_currentMesh->source_path.empty()) {
        // An imported polyMesh file lives under <case>/constant/polyMesh.
        const auto possibleCase = m_currentMesh->source_path.parent_path().parent_path();
        if (std::filesystem::exists(possibleCase / "constant" / "polyMesh" / "boundary")
            || std::filesystem::exists(possibleCase / "system")) defaultCase = possibleCase;
    }

    QString caseDirectory = m_physicsConfigurationCase;
    const bool activeCaseUsable = isGeneratedOpenFoamCaseRoot(caseDirectory);
    if (!activeCaseUsable) {
        caseDirectory = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Select OpenFOAM Case to Configure"), pathString(defaultCase),
            QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    }
    if (caseDirectory.isEmpty()) return;
    m_physicsConfigurationCase = caseDirectory;

    const auto casePath = fileSystemPath(caseDirectory);
    std::vector<cfdworkbench::openfoam::CasePatchDefinition> patches;
    try {
        patches = cfdworkbench::openfoam::PhysicsConfigurationService::discoverPatches(casePath);
    } catch (const std::exception& error) {
        const QString message = QString::fromUtf8(error.what());
        appendConsoleMessage(QStringLiteral("Physics setup could not inspect the selected case: %1").arg(message));
        QMessageBox::warning(this, QStringLiteral("Cannot Read Mesh Patches"),
                             QStringLiteral("The selected directory does not contain readable OpenFOAM patch definitions.\n\n"
                                            "Generate the case with the Phase 4 case generator or convert a Gmsh mesh to OpenFOAM first.\n\n%1")
                                 .arg(message));
        return;
    }
    if (patches.empty()) {
        QMessageBox::warning(this, QStringLiteral("No Boundary Patches"),
                             QStringLiteral("No boundary patches were found in constant/polyMesh/boundary or system/blockMeshDict."));
        return;
    }
    if (initialPage == QStringLiteral("cellZones")) {
        QMessageBox::information(this, QStringLiteral("Cell Zones"),
            QStringLiteral("Cell-zone assignment is owned by the Engineering Model / Mesh workflow. This converted-case Physics editor does not modify cell-zone dictionaries. Select the Engineering Model before generating the OpenFOAM case."));
        return;
    }

    cfdworkbench::openfoam::PhysicsConfigurationScope scope = cfdworkbench::openfoam::PhysicsConfigurationScope::All;
    if (initialPage == QStringLiteral("materials")) scope = cfdworkbench::openfoam::PhysicsConfigurationScope::Materials;
    else if (initialPage == QStringLiteral("models")) scope = cfdworkbench::openfoam::PhysicsConfigurationScope::FluidModels;
    else if (initialPage == QStringLiteral("schemes") || initialPage == QStringLiteral("numericalSchemes"))
        scope = cfdworkbench::openfoam::PhysicsConfigurationScope::NumericalSchemes;
    else if (initialPage == QStringLiteral("boundaries") || initialPage == QStringLiteral("boundaryConditions"))
        scope = cfdworkbench::openfoam::PhysicsConfigurationScope::BoundaryConditions;
    else if (initialPage == QStringLiteral("initialization"))
        scope = cfdworkbench::openfoam::PhysicsConfigurationScope::Initialization;

    PhysicsSetupDialog dialog(casePath, std::move(patches), this, initialPage);
    const auto applyPhysicsConfiguration = [this, &dialog, scope](
        const cfdworkbench::openfoam::PhysicsConfiguration& configuration, bool showSuccess) -> bool {
        if (dialog.hasUnsupportedTransportModel()
            && (scope == cfdworkbench::openfoam::PhysicsConfigurationScope::FluidModels
                || scope == cfdworkbench::openfoam::PhysicsConfigurationScope::All)) {
            QMessageBox::warning(this, QStringLiteral("Unsupported Existing Momentum Transport Model"),
                QStringLiteral("The case currently uses '%1', which this structured editor does not yet model. No files were changed. Use Native OpenFOAM Dictionaries to preserve/edit the model, or convert it explicitly to a supported model.")
                    .arg(dialog.unsupportedTransportModel()));
            return false;
        }

        try {
            cfdworkbench::openfoam::PhysicsConfigurationService service;
            const auto result = service.apply(configuration, scope);
            const QString model = QString::fromUtf8(
                cfdworkbench::openfoam::turbulenceModelName(configuration.turbulenceModel));
            m_physicsConfigurationCase = pathString(result.caseDirectory);
            m_physicsConfigurationSummary = QStringLiteral("%1; rho=%2 kg/m³; mu=%3 Pa·s; nu=%4 m²/s")
                .arg(model)
                .arg(configuration.density, 0, 'g', 7)
                .arg(configuration.dynamicViscosity, 0, 'g', 7)
                .arg(result.kinematicViscosity, 0, 'g', 7);
            try {
                m_activeProject->metadata.physics_case = cfdworkbench::core::makeWorkspaceAssetReference(m_activeProject->directory, result.caseDirectory);
                m_activeProject->metadata.physics_summary = m_physicsConfigurationSummary.toUtf8().toStdString();
                m_activeProject->metadata.active_case = m_activeProject->metadata.physics_case;
                markProjectWorkspaceDirty();
            } catch (const std::exception&) {
                m_activeProject->metadata.physics_case.clear();
                m_activeProject->metadata.physics_summary.clear();
                m_activeProject->metadata.active_case.clear();
                markProjectWorkspaceDirty();
                appendConsoleMessage(QStringLiteral("Physics was applied to a case outside this project; its settings reference will not travel with the project."));
            }

            appendConsoleMessage(QStringLiteral("Applied Foundation 14 physics configuration to %1.").arg(m_physicsConfigurationCase));
            appendConsoleMessage(QStringLiteral("Model: %1; density: %2 kg/m3; dynamic viscosity: %3 Pa.s; derived kinematic viscosity: %4 m2/s.")
                .arg(model)
                .arg(configuration.density, 0, 'g', 8)
                .arg(configuration.dynamicViscosity, 0, 'g', 8)
                .arg(result.kinematicViscosity, 0, 'g', 8));
            appendConsoleMessage(QStringLiteral("Wrote %1 files. Automatic safety backup: %2")
                .arg(static_cast<qulonglong>(result.filesWritten.size()))
                .arg(pathString(result.backupDirectory)));
            if (configuration.turbulenceModel != cfdworkbench::openfoam::TurbulenceModel::Laminar) {
                appendConsoleMessage(QStringLiteral("Derived turbulence values: k=%1 m2/s2, epsilon=%2 m2/s3, omega=%3 1/s.")
                    .arg(result.turbulenceValues.k, 0, 'g', 8)
                    .arg(result.turbulenceValues.epsilon, 0, 'g', 8)
                    .arg(result.turbulenceValues.omega, 0, 'g', 8));
            }
            // The Physics dialog is modal. Do not rebuild the Simulation Tree
            // from inside its Apply callback; refresh after the dialog returns
            // to avoid re-entrant widget/model destruction.
            statusBar()->showMessage(QStringLiteral("Physics configuration applied. Validate dictionaries with Foundation 14 foamDictionary."), 8000);
            if (showSuccess) {
                QMessageBox::information(this, QStringLiteral("Physics Configuration Applied"),
                    QStringLiteral("The incompressible physics configuration was written successfully.\n\n"
                                   "Case: %1\nModel: %2\nKinematic viscosity: %3 m²/s\nFiles written: %4\n\n"
                                   "Original files were backed up in:\n%5\n\n"
                                   "Next validation: run the Phase 6 Foundation 14 dictionary validation script, then checkMesh. "
                                   "This action does not start or benchmark the solver.")
                        .arg(m_physicsConfigurationCase, model)
                        .arg(result.kinematicViscosity, 0, 'g', 9)
                        .arg(static_cast<qulonglong>(result.filesWritten.size()))
                        .arg(pathString(result.backupDirectory)));
            }
            return true;
        } catch (const std::exception& error) {
            const QString message = QString::fromUtf8(error.what());
            appendConsoleMessage(QStringLiteral("Physics configuration failed: %1").arg(message));
            QMessageBox::critical(this, QStringLiteral("Physics Configuration Failed"), message);
            return false;
        } catch (...) {
            const QString message = QStringLiteral("An unexpected non-standard error occurred while applying Physics settings. The application has retained the previous native dictionary files where the transaction could be rolled back; see the application log for details.");
            appendConsoleMessage(QStringLiteral("Physics configuration failed: unexpected non-standard exception."));
            QMessageBox::critical(this, QStringLiteral("Physics Configuration Failed"), message);
            return false;
        }
    };
    dialog.setApplyHandler([&applyPhysicsConfiguration](const auto& configuration) {
        return applyPhysicsConfiguration(configuration, false);
    });
    const int dialogResult = dialog.exec();
    if (dialogResult == QDialog::Accepted)
        (void)applyPhysicsConfiguration(dialog.configuration(), true);
    // Apply may already have written one or more configurations while the
    // dialog remained open. Refresh project/tree presentation only after the
    // modal dialog has returned to the main event loop.
    refreshTreePresentation();
    if (m_simulationTree != nullptr) updatePropertiesForItem(m_simulationTree->currentItem());
}

void MainWindow::importGeometry()
{
    const QString startDirectory = m_activeProject
        ? pathString(m_activeProject->directory / "geometry") : QDir::homePath();
    const QString file = QFileDialog::getOpenFileName(
        this, QStringLiteral("Import CAD Geometry"), startDirectory,
        QStringLiteral("CAD Geometry (*.step *.stp *.iges *.igs *.brep *.stl);;STEP Files (*.step *.stp);;IGES Files (*.iges *.igs);;BREP Files (*.brep);;STL Files (*.stl);;All Files (*.*)"));
    if (file.isEmpty()) return;

    const QFileInfo geometryInfo(file);
    if (!geometryInfo.isFile() || !geometryInfo.isReadable()) {
        QMessageBox::warning(this, QStringLiteral("Geometry Import Failed"),
                             QStringLiteral("The selected geometry file does not exist or cannot be read."));
        return;
    }
    const auto sourcePath = fileSystemPath(file);
    if (!cfdworkbench::geometry::isSupportedCadFile(sourcePath)) {
        QMessageBox::warning(this, QStringLiteral("Unsupported CAD Format"),
            QStringLiteral("Supported CAD formats are STEP, IGES, BREP and STL. A Gmsh .geo file is a meshing script, not a CAD model; select it from Generate Mesh instead."));
        return;
    }
    if (!cfdworkbench::geometry::cadKernelAvailable()) {
        const QString message = QStringLiteral(
            "Native CAD import requires OpenCASCADE. Geometry import and display do not require a mesher.\n\n"
            "Install an OpenCASCADE build compatible with MSVC 2022 x64, then configure CMake with:\n"
            "-DOpenCASCADE_DIR=<folder containing OpenCASCADEConfig.cmake>\n\n"
            "Gmsh is not launched during CAD import.");
        appendConsoleMessage(QStringLiteral("CAD import unavailable: OpenCASCADE is not linked into this build."));
        QMessageBox::information(this, QStringLiteral("OpenCASCADE Required"), message);
        return;
    }

    QApplication::setOverrideCursor(Qt::WaitCursor);
    try {
        cfdworkbench::geometry::CadImportOptions options;
        // Relative deflection keeps display tessellation appropriate for the
        // source scale (e.g. millimetres or metres) without invoking a mesher.
        options.linear_deflection = 0.001;
        options.angular_deflection_radians = 0.35;
        options.relative_linear_deflection = true;
        auto imported = cfdworkbench::geometry::importCadGeometry(sourcePath, options);
        if (imported.empty()) throw std::runtime_error("The CAD kernel returned no renderable surface geometry.");

        auto retainedSourcePath = sourcePath;
        if (m_activeProject) {
            retainedSourcePath = cfdworkbench::core::copyWorkspaceAssetIntoProject(m_activeProject->directory, sourcePath, "geometry");
            m_activeProject->metadata.geometry_asset = cfdworkbench::core::makeWorkspaceAssetReference(m_activeProject->directory, retainedSourcePath);
            m_activeProject->metadata.geometry_kind = "cad";
            m_activeProject->metadata.mesh_asset.clear();
            m_activeProject->metadata.mesh_kind.clear();
            m_activeProject->metadata.mesh_workspace.clear();
            m_activeProject->metadata.physics_case.clear();
            m_activeProject->metadata.active_case.clear();
            m_activeProject->metadata.physics_summary.clear();
            m_activeProject->metadata.engineering_model.clear();
            m_physicsConfigurationCase.clear();
            m_physicsConfigurationSummary.clear();
        }
        m_importedGeometryFile = pathString(retainedSourcePath);
        m_geometryIsGmshScript = false;
        imported.source_path = retainedSourcePath;
        m_cadGeometry = std::make_shared<cfdworkbench::geometry::CadGeometryModel>(std::move(imported));
        // Importing a new CAD source invalidates any mesh from a previous
        // source. CAD topology remains retained independently of later meshes.
        m_currentMesh.reset();
        m_viewport->setMesh({});
        m_viewport->setCadGeometry(m_cadGeometry);
        if (m_simulationTree != nullptr) {
            m_simulationTree->clearCadGeometryItems();
            m_simulationTree->setCadGeometryItems(*m_cadGeometry);
            m_simulationTree->setBoundaryPatches({});
            const auto items = m_simulationTree->findItems(QStringLiteral("Imported Geometry"),
                Qt::MatchExactly | Qt::MatchRecursive, 0);
            if (!items.isEmpty()) m_simulationTree->setCurrentItem(items.front());
        }
        if (m_activeProject) markProjectWorkspaceDirty();
        refreshTreePresentation();
        appendConsoleMessage(QStringLiteral("CAD geometry imported by OpenCASCADE: %1").arg(m_importedGeometryFile));
        appendConsoleMessage(QStringLiteral("CAD topology: %1 bodies, %2 solids, %3 shells, %4 faces, %5 edges.")
            .arg(static_cast<qulonglong>(m_cadGeometry->body_count))
            .arg(static_cast<qulonglong>(m_cadGeometry->solid_count))
            .arg(static_cast<qulonglong>(m_cadGeometry->shell_count))
            .arg(static_cast<qulonglong>(m_cadGeometry->faces.size()))
            .arg(static_cast<qulonglong>(m_cadGeometry->edge_info.size())));
        appendConsoleMessage(QStringLiteral("CAD display tessellation: %1 vertices, %2 triangles. No mesher was launched.")
            .arg(static_cast<qulonglong>(m_cadGeometry->vertices.size()))
            .arg(static_cast<qulonglong>(m_cadGeometry->triangles.size())));
        statusBar()->showMessage(QStringLiteral("CAD geometry loaded. Generate a mesh when ready."), 7000);
    } catch (const std::exception& error) {
        const QString message = QString::fromUtf8(error.what());
        appendConsoleMessage(QStringLiteral("CAD import failed: %1").arg(message));
        QMessageBox::warning(this, QStringLiteral("CAD Import Failed"), message);
    }
    QApplication::restoreOverrideCursor();
}

void MainWindow::editMeshSettings()
{
    GmshMeshingDialog dialog(m_gmshMeshingOptions, this);
    if (dialog.exec() != QDialog::Accepted) return;
    m_gmshMeshingOptions = dialog.options();
    QSettings settings;
    settings.setValue(QStringLiteral("meshing/gmsh/minimumElementSize"), m_gmshMeshingOptions.minimum_element_size);
    settings.setValue(QStringLiteral("meshing/gmsh/maximumElementSize"), m_gmshMeshingOptions.maximum_element_size);
    settings.setValue(QStringLiteral("meshing/gmsh/globalSizeFactor"), m_gmshMeshingOptions.global_size_factor);
    settings.setValue(QStringLiteral("meshing/gmsh/elementsPer2PiCurvature"), m_gmshMeshingOptions.elements_per_2pi_curvature);
    settings.setValue(QStringLiteral("meshing/gmsh/algorithm3D"), static_cast<int>(m_gmshMeshingOptions.algorithm_3d));
    settings.setValue(QStringLiteral("meshing/gmsh/elementOrder"), m_gmshMeshingOptions.element_order);
    settings.setValue(QStringLiteral("meshing/gmsh/optimize"), m_gmshMeshingOptions.optimize);
    settings.setValue(QStringLiteral("meshing/gmsh/inletOutletAxis"), static_cast<int>(m_gmshMeshingOptions.inlet_outlet_axis));
    appendConsoleMessage(QStringLiteral("Gmsh mesh settings updated. Minimum size: %1, maximum size: %2, global factor: %3.")
        .arg(m_gmshMeshingOptions.minimum_element_size, 0, 'g', 6)
        .arg(m_gmshMeshingOptions.maximum_element_size, 0, 'g', 6)
        .arg(m_gmshMeshingOptions.global_size_factor, 0, 'g', 6));
}

void MainWindow::generateGmshMesh()
{
    if (m_gmshProcess != nullptr && m_gmshProcess->state() != QProcess::NotRunning) {
        QMessageBox::information(this, QStringLiteral("Gmsh"),
            QStringLiteral("A Gmsh process is already running. Close it before starting another interactive session."));
        return;
    }
    if (m_importedGeometryFile.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Geometry Required"),
            QStringLiteral("Import a STEP/IGES/BREP geometry first. The interactive Gmsh workflow opens the existing CAD geometry automatically."));
        return;
    }
    if (m_openFoamPanel == nullptr || !m_openFoamPanel->isEnvironmentReady()) {
        QMessageBox::warning(this, QStringLiteral("WSL OpenFOAM Environment Required"),
            QStringLiteral("Detect the existing Ubuntu-24.04 / OpenFOAM Foundation 14 environment in the OpenFOAM Integration panel first.\n\n"
                           "Gmsh will be launched from that same WSL distribution using /usr/bin/gmsh, as when you run 'gmsh' in the OpenFOAM Ubuntu terminal."));
        raiseDock(QStringLiteral("dockOpenFoamIntegration"));
        return;
    }

    const QString distribution = m_openFoamPanel->selectedDistribution().trimmed();
    if (distribution.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("WSL Distribution Missing"),
            QStringLiteral("The selected WSL distribution is empty. Detect the environment again."));
        return;
    }

    QString workflowRoot;
    if (m_activeProject) {
        workflowRoot = pathString(m_activeProject->directory / "mesh" / "GmshInteractive");
    } else {
        workflowRoot = QDir::home().filePath(QStringLiteral("CFDWorkbench_GmshInteractive"));
    }
    const QString runDirectory = QDir(workflowRoot).filePath(
        QStringLiteral("session_%1").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz"))));
    if (!QDir().mkpath(runDirectory)) {
        QMessageBox::critical(this, QStringLiteral("Gmsh Workflow"),
            QStringLiteral("Cannot create the interactive Gmsh working directory:\n%1").arg(runDirectory));
        return;
    }

    const QFileInfo geometryInfo(m_importedGeometryFile);
    const QString geometrySuffix = geometryInfo.suffix().toLower();
    const QString geoFile = QDir(runDirectory).filePath(QStringLiteral("cfdworkbench_interactive.geo"));
    const QString outputFile = QDir(runDirectory).filePath(QStringLiteral("cfdworkbench_interactive.msh"));

    std::string wslRunDirectory;
    std::string wslGeometryPath;
    try {
        wslRunDirectory = cfdworkbench::openfoam::windowsPathToWsl(
            runDirectory.toUtf8().toStdString(), distribution.toUtf8().toStdString());
        const QString geometryForGmsh = QFileInfo(m_importedGeometryFile).absoluteFilePath();
        wslGeometryPath = cfdworkbench::openfoam::windowsPathToWsl(
            geometryForGmsh.toUtf8().toStdString(), distribution.toUtf8().toStdString());
    } catch (const std::exception& error) {
        QMessageBox::critical(this, QStringLiteral("WSL Path Conversion Failed"), QString::fromUtf8(error.what()));
        return;
    }

    auto gmshQuoted = [](const std::string& value) {
        std::string escaped;
        escaped.reserve(value.size() + 8);
        for (const char ch : value) {
            if (ch == '\\' || ch == '"') escaped.push_back('\\');
            if (ch == '\n' || ch == '\r') throw std::runtime_error("A file path contains a line break and cannot be placed in a Gmsh script.");
            escaped.push_back(ch);
        }
        return escaped;
    };

    std::ostringstream geo;
    geo << "// CFD Workbench interactive Gmsh session. Physical groups are intentionally NOT created here.\n"
        << "// Create Physical Curve/Surface/Volume groups in Gmsh, then save as cfdworkbench_interactive.msh.\n"
        << "Mesh.MshFileVersion = 4.1;\n"
        << "Mesh.Binary = 0;\n"
        << "General.Terminal = 1;\n"
        << "Geometry.OCCImportLabels = 1;\n";
    if (m_geometryIsGmshScript || geometrySuffix == QStringLiteral("geo")) {
        geo << "Include \"" << gmshQuoted(wslGeometryPath) << "\";\n";
    } else if (geometrySuffix == QStringLiteral("stl")) {
        geo << "Merge \"" << gmshQuoted(wslGeometryPath) << "\";\n"
            << "ClassifySurfaces{40*Pi/180, 1, 1, 180*Pi/180};\n"
            << "CreateGeometry;\n";
    } else if (geometrySuffix == QStringLiteral("step") || geometrySuffix == QStringLiteral("stp")
               || geometrySuffix == QStringLiteral("iges") || geometrySuffix == QStringLiteral("igs")
               || geometrySuffix == QStringLiteral("brep") || geometrySuffix == QStringLiteral("brp")) {
        geo << "SetFactory(\"OpenCASCADE\");\n"
            << "imported() = ShapeFromFile(\"" << gmshQuoted(wslGeometryPath) << "\");\n";
    } else {
        QMessageBox::warning(this, QStringLiteral("Unsupported Geometry Type"),
            QStringLiteral("Interactive Gmsh currently supports imported STEP, IGES, BREP, STL and .geo geometry."));
        return;
    }
    geo << "Mesh.MshFileVersion = 4.1;\nMesh.Binary = 0;\n";

    QSaveFile scriptFile(geoFile);
    if (!scriptFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::critical(this, QStringLiteral("Gmsh Startup Script"), scriptFile.errorString());
        return;
    }
    const std::string geoText = geo.str();
    const QByteArray scriptBytes(geoText.data(), static_cast<qsizetype>(geoText.size()));
    if (scriptFile.write(scriptBytes) != scriptBytes.size() || !scriptFile.commit()) {
        QMessageBox::critical(this, QStringLiteral("Gmsh Startup Script"), scriptFile.errorString());
        return;
    }

    const QString wslExecutable = QStandardPaths::findExecutable(QStringLiteral("wsl.exe"));
    const QString finalWslExecutable = wslExecutable.isEmpty()
        ? QStringLiteral("C:/Windows/System32/wsl.exe") : wslExecutable;
    cfdworkbench::openfoam::WslLaunchParameters launch;
    launch.distribution = distribution.toUtf8().toStdString();
    launch.bashrc_path = "/opt/openfoam14/etc/bashrc";
    launch.working_directory = wslRunDirectory;
    launch.program = "/usr/bin/gmsh";
    launch.arguments = {wslRunDirectory + "/cfdworkbench_interactive.geo"};
    std::vector<std::string> wslArguments;
    try {
        wslArguments = cfdworkbench::openfoam::buildWslLaunchArguments(launch);
    } catch (const std::exception& error) {
        QMessageBox::critical(this, QStringLiteral("Gmsh Launch Configuration"), QString::fromUtf8(error.what()));
        return;
    }
    QStringList arguments;
    for (const auto& argument : wslArguments)
        arguments.push_back(QString::fromUtf8(argument.data(), static_cast<qsizetype>(argument.size())));

    m_gmshExpectedOutputFile = outputFile;
    ++m_gmshValidationGeneration;
    m_gmshValidationActive = false;
    m_gmshObservedSize = -1;
    m_gmshImportedSize = -1;
    m_gmshRejectedSize = -1;
    m_gmshObservedModified = QDateTime{};
    m_gmshImportedModified = QDateTime{};
    m_gmshRejectedModified = QDateTime{};
    m_gmshStablePolls = 0;

    if (m_gmshSavePollTimer == nullptr) {
        m_gmshSavePollTimer = new QTimer(this);
        m_gmshSavePollTimer->setObjectName(QStringLiteral("interactiveGmshSavePollTimer"));
        m_gmshSavePollTimer->setInterval(750);
        connect(m_gmshSavePollTimer, &QTimer::timeout, this, [this]() { pollInteractiveGmshSave(); });
    }
    m_gmshSavePollTimer->start();

    auto* process = new QProcess(this);
    m_gmshProcess = process;
    connect(process, &QProcess::readyReadStandardOutput, this, [this, process]() {
        const auto bytes = process->readAllStandardOutput();
        if (!bytes.isEmpty()) appendConsoleMessage(QString::fromLocal8Bit(bytes).trimmed());
    });
    connect(process, &QProcess::readyReadStandardError, this, [this, process]() {
        const auto bytes = process->readAllStandardError();
        if (!bytes.isEmpty()) appendConsoleMessage(QStringLiteral("Gmsh (WSL): %1").arg(QString::fromLocal8Bit(bytes).trimmed()));
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
        [this, process, outputFile](int exitCode, QProcess::ExitStatus exitStatus) {
            // Do not stop the watcher immediately. Gmsh can exit just after the
            // Save dialog closes, before the final stable-file polling interval.
            // Keep polling for a short drain period so a last-moment save is not lost.
            pollInteractiveGmshSave();
            m_gmshProcess = nullptr;
            process->deleteLater();
            appendConsoleMessage(QStringLiteral("Interactive WSL Gmsh closed (exit code %1). Waiting briefly for any final mesh write to settle.")
                .arg(exitCode));
            QTimer::singleShot(6000, this, [this, outputFile, exitStatus]() {
                const QFileInfo saved(outputFile);
                const bool imported = saved.exists() && saved.size() == m_gmshImportedSize
                    && saved.lastModified() == m_gmshImportedModified && m_gmshImportedSize > 0;
                if (m_gmshSavePollTimer != nullptr) m_gmshSavePollTimer->stop();
                if (!imported && exitStatus == QProcess::NormalExit) {
                    appendConsoleMessage(QStringLiteral("Gmsh closed without a valid saved mesh being imported."));
                    QMessageBox::information(this, QStringLiteral("Gmsh Closed Without a Valid Mesh"),
                        QStringLiteral("Gmsh was closed before CFD Workbench detected a valid saved mesh.\n\n"
                                       "Save the mesh in Gmsh to:\n%1\n\nThen run Generate Gmsh Mesh again if the session has already closed.")
                            .arg(outputFile));
                }
            });
        });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            const QString errorText = process->errorString();
            if (m_gmshSavePollTimer != nullptr) m_gmshSavePollTimer->stop();
            appendConsoleMessage(QStringLiteral("Could not launch Gmsh through WSL: %1").arg(errorText));
            m_gmshProcess = nullptr;
            process->deleteLater();
            QMessageBox::critical(this, QStringLiteral("WSL Gmsh Launch Failed"),
                QStringLiteral("Could not start wsl.exe. Verify WSL2 and the selected Ubuntu distribution.\n\n%1").arg(errorText));
        } else {
            Q_UNUSED(error);
        }
    });

    appendConsoleMessage(QStringLiteral("Launching the installed Ubuntu Gmsh GUI from %1 using /usr/bin/gmsh.").arg(distribution));
    appendConsoleMessage(QStringLiteral("Imported geometry is preloaded. Create Physical Curves (2D boundaries), Physical Surfaces (3D boundaries or 2D fluid region), and Physical Volumes (3D fluid region) in Gmsh."));
    appendConsoleMessage(QStringLiteral("Save Mesh to the watched output file: %1").arg(outputFile));
    const QString instructions = QStringLiteral(
        "The actual Gmsh graphical application will open in the selected WSL Ubuntu environment with your imported geometry loaded.\n\n"
        "In Gmsh, create the Physical Groups and then use File → Save Mesh. Save to this exact path:\n%1\n\n"
        "CFD Workbench will watch the file, wait for it to finish writing, validate the MSH and physical groups, then import it automatically.\n\n"
        "Physical groups are deliberately not auto-created: you assign names and entities in Gmsh.") .arg(outputFile);
    QMessageBox::information(this, QStringLiteral("Interactive Gmsh Workflow"), instructions);
    process->start(finalWslExecutable, arguments);
}

void MainWindow::pollInteractiveGmshSave()
{
    if (m_gmshExpectedOutputFile.isEmpty() || m_gmshValidationActive || m_meshImportActive) return;
    const QFileInfo file(m_gmshExpectedOutputFile);
    if (!file.exists() || !file.isFile() || file.size() <= 0) return;
    const qint64 size = file.size();
    const QDateTime modified = file.lastModified();
    if (size == m_gmshObservedSize && modified == m_gmshObservedModified) {
        ++m_gmshStablePolls;
    } else {
        m_gmshObservedSize = size;
        m_gmshObservedModified = modified;
        m_gmshStablePolls = 0;
        return;
    }
    if (m_gmshStablePolls < 3) return;
    if (size == m_gmshImportedSize && modified == m_gmshImportedModified) return;
    if (size == m_gmshRejectedSize && modified == m_gmshRejectedModified) return;

    m_gmshValidationActive = true;
    const quint64 validationGeneration = ++m_gmshValidationGeneration;
    m_meshImportActive = true;
    const quint64 meshGeneration = ++m_meshImportGeneration;
    const std::filesystem::path meshPath = fileSystemPath(m_gmshExpectedOutputFile);
    const std::filesystem::path projectRoot = m_activeProject ? m_activeProject->directory : std::filesystem::path{};
    const QString displayPath = m_gmshExpectedOutputFile;
    const QPointer<MainWindow> guard(this);
    statusBar()->showMessage(QStringLiteral("Validating interactive Gmsh mesh in background…"));
    auto* task = QRunnable::create([guard, validationGeneration, meshGeneration, meshPath, projectRoot,
                                   displayPath, size, modified]() mutable {
        auto loaded = std::make_shared<cfdworkbench::mesh::MeshLoadResult>();
        QString errorMessage;
        QString groupSummary;
        std::filesystem::path copiedAssetPath;
        bool copiedAsset = false;
        try {
            *loaded = cfdworkbench::mesh::readGmsh(meshPath);
            const int dimension = loaded->mesh.topological_dimension;
            if (dimension != 2 && dimension != 3)
                throw std::runtime_error("Gmsh mesh must contain a 2D or 3D topological domain.");
            bool hasDomainGroup = false;
            bool hasBoundaryGroup = false;
            std::size_t unassignedDomainElements = 0;
            std::size_t unassignedBoundaryElements = 0;
            QStringList names;
            for (const auto& group : loaded->mesh.physical_groups) {
                if (group.dimension == dimension) hasDomainGroup = true;
                if (group.dimension == dimension - 1) hasBoundaryGroup = true;
                names.push_back(QStringLiteral("%1 (dim %2, tag %3)")
                    .arg(QString::fromStdString(group.name)).arg(group.dimension).arg(group.physical_tag));
            }
            for (const auto& element : loaded->mesh.elements) {
                if (element.dimension == dimension && element.physical_tags.empty() && element.physical_tag <= 0)
                    ++unassignedDomainElements;
                if (element.dimension == dimension - 1 && element.physical_tags.empty() && element.physical_tag <= 0)
                    ++unassignedBoundaryElements;
            }
            if (!hasDomainGroup)
                throw std::runtime_error("No physical group was found on the top-dimensional fluid domain. Create a Physical Surface (2D) or Physical Volume (3D) named e.g. fluid.");
            if (!hasBoundaryGroup)
                throw std::runtime_error("No physical boundary groups were found. Create Physical Curves (2D) or Physical Surfaces (3D) and assign the boundary entities.");
            if (unassignedDomainElements != 0 || unassignedBoundaryElements != 0)
                throw std::runtime_error("The saved mesh contains " + std::to_string(unassignedDomainElements)
                    + " unassigned domain elements and " + std::to_string(unassignedBoundaryElements)
                    + " unassigned boundary elements. Put every fluid cell and boundary entity in a physical group before saving.");
            if (names.isEmpty()) throw std::runtime_error("The saved Gmsh mesh does not contain named physical groups.");
            groupSummary = names.join(QStringLiteral(", "));
            if (!projectRoot.empty() && !loaded->mesh.source_path.empty()) {
                const auto originalPath = loaded->mesh.source_path;
                copiedAssetPath = cfdworkbench::core::copyWorkspaceAssetIntoProject(
                    projectRoot, originalPath, "mesh", false);
                std::error_code equivalentError;
                copiedAsset = !std::filesystem::equivalent(originalPath, copiedAssetPath, equivalentError)
                              || equivalentError;
                loaded->mesh.source_path = copiedAssetPath;
            }
        } catch (const std::exception& error) {
            errorMessage = QString::fromUtf8(error.what());
        } catch (...) {
            errorMessage = QStringLiteral("Unknown error while validating the interactive Gmsh mesh.");
        }
        if (!guard) {
            if (copiedAsset) {
                std::error_code cleanupError;
                std::filesystem::remove_all(copiedAssetPath, cleanupError);
            }
            return;
        }
        QMetaObject::invokeMethod(guard.data(), [guard, validationGeneration, meshGeneration, loaded,
                                                 errorMessage, groupSummary, displayPath, size, modified,
                                                 copiedAssetPath, copiedAsset]() mutable {
            if (!guard || validationGeneration != guard->m_gmshValidationGeneration
                || meshGeneration != guard->m_meshImportGeneration) {
                if (copiedAsset) {
                    std::error_code cleanupError;
                    std::filesystem::remove_all(copiedAssetPath, cleanupError);
                }
                return;
            }
            guard->m_gmshValidationActive = false;
            guard->m_meshImportActive = false;
            const QFileInfo currentFile(displayPath);
            if (!currentFile.exists() || currentFile.size() != size || currentFile.lastModified() != modified) {
                if (copiedAsset) {
                    std::error_code cleanupError;
                    std::filesystem::remove_all(copiedAssetPath, cleanupError);
                }
                guard->m_gmshStablePolls = 0;
                guard->appendConsoleMessage(QStringLiteral("Gmsh output changed during background validation; waiting for a stable save before importing."));
                return;
            }
            if (!errorMessage.isEmpty()) {
                if (copiedAsset) {
                    std::error_code cleanupError;
                    std::filesystem::remove_all(copiedAssetPath, cleanupError);
                }
                guard->m_gmshRejectedSize = size;
                guard->m_gmshRejectedModified = modified;
                guard->appendConsoleMessage(QStringLiteral("Interactive Gmsh mesh was not imported: %1. The currently displayed mesh remains untouched.").arg(errorMessage));
                guard->statusBar()->showMessage(QStringLiteral("Interactive Gmsh mesh validation failed"), 6000);
                QMessageBox::warning(guard, QStringLiteral("Gmsh Mesh Not Imported"),
                    QStringLiteral("CFD Workbench detected the saved file but rejected it. Your existing mesh was not replaced.")
                    + QStringLiteral("\n\n%1\n\nCorrect the physical groups or mesh file and save again to the same path.").arg(errorMessage));
                return;
            }
            guard->m_gmshImportedSize = size;
            guard->m_gmshImportedModified = modified;
            guard->appendConsoleMessage(QStringLiteral("Stable MSH save parsed and validated in the background. Dimension: %1D; physical groups: %2.")
                .arg(loaded->mesh.topological_dimension).arg(groupSummary));
            try {
                const int dimension = loaded->mesh.topological_dimension;
                guard->loadMeshResult(std::move(*loaded), QStringLiteral("Interactive Gmsh mesh (automatic import)"));
                guard->statusBar()->showMessage(QStringLiteral("Gmsh mesh saved, validated and imported automatically"), 10000);
                QMessageBox::information(guard, QStringLiteral("Gmsh Mesh Imported"),
                    QStringLiteral("The saved %1D mesh was validated and imported automatically.")
                    + QStringLiteral("\n\nPhysical groups retained:\n%2")
                        .arg(dimension).arg(groupSummary.replace(QStringLiteral(", "), QStringLiteral("\n"))));
            } catch (const std::exception& error) {
                guard->appendConsoleMessage(QStringLiteral("Interactive mesh was parsed but could not be added to the project: %1").arg(QString::fromUtf8(error.what())));
                QMessageBox::warning(guard, QStringLiteral("Gmsh Mesh Import Failed"), QString::fromUtf8(error.what()));
            }
            if (guard->m_gmshProcess == nullptr && guard->m_gmshSavePollTimer != nullptr)
                guard->m_gmshSavePollTimer->stop();
        }, Qt::QueuedConnection);
    });
    QThreadPool::globalInstance()->start(task, QThread::LowPriority);
}

void MainWindow::generateGmshMeshBatch()
{
    if (m_gmshProcess != nullptr && m_gmshProcess->state() != QProcess::NotRunning) {
        QMessageBox::information(this, QStringLiteral("Gmsh"), QStringLiteral("A Gmsh process is already running."));
        return;
    }
    if (m_importedGeometryFile.isEmpty()) {
        const QString script = QFileDialog::getOpenFileName(
            this, QStringLiteral("Select Gmsh Geometry Script"), QDir::homePath(),
            QStringLiteral("Gmsh Geometry Script (*.geo);;All Files (*.*)"));
        if (script.isEmpty()) return;
        auto scriptPath = fileSystemPath(QFileInfo(script).absoluteFilePath());
        if (m_activeProject) {
            try {
                scriptPath = cfdworkbench::core::copyWorkspaceAssetIntoProject(m_activeProject->directory, scriptPath, "geometry");
                m_activeProject->metadata.geometry_asset = cfdworkbench::core::makeWorkspaceAssetReference(m_activeProject->directory, scriptPath);
                m_activeProject->metadata.geometry_kind = "gmsh-script";
                markProjectWorkspaceDirty();
            } catch (const std::exception& error) {
                QMessageBox::critical(this, QStringLiteral("Project Asset Error"), QString::fromUtf8(error.what()));
                return;
            }
        }
        m_importedGeometryFile = pathString(scriptPath);
        m_geometryIsGmshScript = true;
        refreshTreePresentation();
        appendConsoleMessage(QStringLiteral("Selected Gmsh .geo meshing script: %1.").arg(m_importedGeometryFile));
    }

    QString executable = QStandardPaths::findExecutable(QStringLiteral("gmsh.exe"));
    if (executable.isEmpty()) executable = QStandardPaths::findExecutable(QStringLiteral("gmsh"));
    if (executable.isEmpty()) {
        executable = QFileDialog::getOpenFileName(this, QStringLiteral("Locate Existing Gmsh Executable"),
                                                   QDir::homePath(), QStringLiteral("Gmsh Executable (gmsh.exe);;All Files (*.*)"));
        if (executable.isEmpty()) return;
    }

    GmshMeshingDialog settingsDialog(m_gmshMeshingOptions, this);
    if (settingsDialog.exec() != QDialog::Accepted) return;
    const auto options = settingsDialog.options();
    m_gmshMeshingOptions = options;
    QSettings settings;
    settings.setValue(QStringLiteral("meshing/gmsh/minimumElementSize"), options.minimum_element_size);
    settings.setValue(QStringLiteral("meshing/gmsh/maximumElementSize"), options.maximum_element_size);
    settings.setValue(QStringLiteral("meshing/gmsh/globalSizeFactor"), options.global_size_factor);
    settings.setValue(QStringLiteral("meshing/gmsh/elementsPer2PiCurvature"), options.elements_per_2pi_curvature);
    settings.setValue(QStringLiteral("meshing/gmsh/algorithm3D"), static_cast<int>(options.algorithm_3d));
    settings.setValue(QStringLiteral("meshing/gmsh/elementOrder"), options.element_order);
    settings.setValue(QStringLiteral("meshing/gmsh/optimize"), options.optimize);
    settings.setValue(QStringLiteral("meshing/gmsh/inletOutletAxis"), static_cast<int>(options.inlet_outlet_axis));

    const QFileInfo geometryInfo(m_importedGeometryFile);
    const QString defaultDirectory = m_activeProject
        ? pathString(m_activeProject->directory / "mesh") : geometryInfo.absolutePath();
    QDir().mkpath(defaultDirectory);
    const QString suggested = QDir(defaultDirectory).filePath(geometryInfo.completeBaseName() + QStringLiteral(".msh"));
    QString output = QFileDialog::getSaveFileName(this, QStringLiteral("Save Gmsh Mesh"), suggested,
        QStringLiteral("Gmsh Mesh (*.msh)"));
    if (output.isEmpty()) return;
    if (QFileInfo(output).suffix().compare(QStringLiteral("msh"), Qt::CaseInsensitive) != 0) output += QStringLiteral(".msh");

    const auto outputPath = fileSystemPath(QFileInfo(output).absoluteFilePath());
    const auto temporaryPath = fileSystemPath(output + QStringLiteral(".cfdw-tmp.msh"));
    std::error_code removeError;
    std::filesystem::remove(temporaryPath, removeError);

    QString inputPath = m_importedGeometryFile;
    const QString suffix = geometryInfo.suffix().toLower();
    if (!m_geometryIsGmshScript && suffix != QStringLiteral("geo")) {
        std::string scriptText;
        try {
            if (suffix == QStringLiteral("stl")) {
                scriptText = cfdworkbench::mesh::buildStlMeshingScript(fileSystemPath(m_importedGeometryFile), options);
            } else {
                if (!m_cadGeometry || m_cadGeometry->solid_count == 0) {
                    QMessageBox::warning(this, QStringLiteral("Solid Geometry Required"),
                        QStringLiteral("3D volume meshing requires a closed CAD solid. The imported geometry does not expose a solid body. Repair/sew the CAD model or use a prepared Gmsh .geo script."));
                    return;
                }
                scriptText = cfdworkbench::mesh::buildCadMeshingScript(fileSystemPath(m_importedGeometryFile), options);
            }
        } catch (const std::exception& error) {
            QMessageBox::critical(this, QStringLiteral("Meshing Script Error"), QString::fromUtf8(error.what()));
            return;
        }
        const QString generatedScript = QFileInfo(output).absolutePath() + QDir::separator()
            + QFileInfo(output).completeBaseName() + QStringLiteral("_cfdw_meshing.geo");
        QSaveFile scriptFile(generatedScript);
        if (!scriptFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::critical(this, QStringLiteral("Meshing Script Error"), scriptFile.errorString());
            return;
        }
        const QByteArray scriptBytes(scriptText.data(), static_cast<qsizetype>(scriptText.size()));
        if (scriptFile.write(scriptBytes) != scriptBytes.size() || !scriptFile.commit()) {
            QMessageBox::critical(this, QStringLiteral("Meshing Script Error"), scriptFile.errorString());
            return;
        }
        inputPath = generatedScript;
        appendConsoleMessage(QStringLiteral("Generated reproducible Gmsh script: %1").arg(generatedScript));
    }

    std::vector<std::string> argumentValues;
    try {
        argumentValues = cfdworkbench::mesh::buildGmshArguments(
            fileSystemPath(inputPath), temporaryPath, options);
    } catch (const std::exception& error) {
        QMessageBox::critical(this, QStringLiteral("Gmsh Settings Error"), QString::fromUtf8(error.what()));
        return;
    }
    QStringList arguments;
    for (const auto& argument : argumentValues) arguments.push_back(QString::fromUtf8(argument.data(), static_cast<qsizetype>(argument.size())));

    auto* process = new QProcess(this);
    m_gmshProcess = process;
    process->setWorkingDirectory(QFileInfo(inputPath).absolutePath());
    connect(process, &QProcess::readyReadStandardOutput, this, [this, process]() {
        const auto outputBytes = process->readAllStandardOutput();
        if (!outputBytes.isEmpty()) appendConsoleMessage(QString::fromLocal8Bit(outputBytes).trimmed());
    });
    connect(process, &QProcess::readyReadStandardError, this, [this, process]() {
        const auto errorBytes = process->readAllStandardError();
        if (!errorBytes.isEmpty()) appendConsoleMessage(QStringLiteral("Gmsh: %1").arg(QString::fromLocal8Bit(errorBytes).trimmed()));
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
        [this, process, outputPath, temporaryPath, options](int exitCode, QProcess::ExitStatus status) {
            const QByteArray tail = process->readAllStandardError();
            if (!tail.isEmpty()) appendConsoleMessage(QString::fromLocal8Bit(tail).trimmed());
            m_gmshProcess = nullptr;
            process->deleteLater();
            if (exitCode != 0 || status != QProcess::NormalExit) {
                std::error_code cleanupError;
                std::filesystem::remove(temporaryPath, cleanupError);
                appendConsoleMessage(QStringLiteral("Gmsh mesh generation failed (exit code %1). Existing mesh output was preserved.").arg(exitCode));
                QMessageBox::critical(this, QStringLiteral("Gmsh Failed"), QStringLiteral("Gmsh did not finish successfully. The existing output file was not replaced."));
                return;
            }
            if (m_meshImportActive) {
                std::error_code cleanupError;
                std::filesystem::remove(temporaryPath, cleanupError);
                appendConsoleMessage(QStringLiteral("Generated mesh is ready, but another mesh import is active. The temporary output was discarded; finish the current import and generate again."));
                return;
            }
            const quint64 generation = ++m_meshImportGeneration;
            m_meshImportActive = true;
            const std::filesystem::path projectRoot = m_activeProject ? m_activeProject->directory : std::filesystem::path{};
            const QPointer<MainWindow> guard(this);
            statusBar()->showMessage(QStringLiteral("Validating generated mesh in background…"));
            auto* task = QRunnable::create([guard, generation, temporaryPath, outputPath, options, projectRoot]() mutable {
                auto loaded = std::make_shared<cfdworkbench::mesh::MeshLoadResult>();
                QString errorMessage;
                try {
                    *loaded = cfdworkbench::mesh::readGmsh(temporaryPath);
                    cfdworkbench::mesh::validateGeneratedMesh(*loaded, options);
                    cfdworkbench::mesh::commitGeneratedMeshFile(temporaryPath, outputPath);
                    loaded->mesh.source_path = outputPath;
                    if (!projectRoot.empty()) {
                        loaded->mesh.source_path = cfdworkbench::core::copyWorkspaceAssetIntoProject(
                            projectRoot, outputPath, "mesh", false);
                    }
                } catch (const std::exception& error) {
                    errorMessage = QString::fromUtf8(error.what());
                    std::error_code cleanupError;
                    std::filesystem::remove(temporaryPath, cleanupError);
                } catch (...) {
                    errorMessage = QStringLiteral("Unknown error while validating the generated Gmsh mesh.");
                    std::error_code cleanupError;
                    std::filesystem::remove(temporaryPath, cleanupError);
                }
                if (!guard) return;
                QMetaObject::invokeMethod(guard.data(), [guard, generation, loaded, errorMessage]() mutable {
                    if (!guard || generation != guard->m_meshImportGeneration) return;
                    guard->m_meshImportActive = false;
                    if (!errorMessage.isEmpty()) {
                        guard->appendConsoleMessage(QStringLiteral("Generated mesh validation/import failed: %1").arg(errorMessage));
                        guard->statusBar()->showMessage(QStringLiteral("Generated mesh validation failed"), 6000);
                        QMessageBox::critical(guard, QStringLiteral("Mesh Validation Failed"), errorMessage);
                        return;
                    }
                    guard->appendConsoleMessage(QStringLiteral("Gmsh generated and validated a %1D mesh: %2 cells, %3 boundary patches.")
                        .arg(loaded->mesh.topological_dimension)
                        .arg(static_cast<qulonglong>(loaded->statistics.cells))
                        .arg(static_cast<qulonglong>(loaded->statistics.boundary_patches)));
                    try {
                        guard->loadMeshResult(std::move(*loaded), QStringLiteral("Gmsh generated mesh"));
                    } catch (const std::exception& error) {
                        guard->appendConsoleMessage(QStringLiteral("Generated mesh was committed but could not be registered in the project: %1").arg(QString::fromUtf8(error.what())));
                        QMessageBox::critical(guard, QStringLiteral("Mesh Import Failed"), QString::fromUtf8(error.what()));
                    }
                }, Qt::QueuedConnection);
            });
            QThreadPool::globalInstance()->start(task, QThread::LowPriority);
        });
    connect(process, &QProcess::errorOccurred, this, [this, process, temporaryPath](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            std::error_code cleanupError;
            std::filesystem::remove(temporaryPath, cleanupError);
            appendConsoleMessage(QStringLiteral("Could not start Gmsh: %1").arg(process->errorString()));
            m_gmshProcess = nullptr;
            process->deleteLater();
        }
    });
    appendConsoleMessage(QStringLiteral("Starting Gmsh: %1").arg(executable));
    appendConsoleMessage(QStringLiteral("Gmsh options: 3D MSH 4.1, algorithm %1, order %2, global size factor %3.")
        .arg(static_cast<int>(options.algorithm_3d)).arg(options.element_order).arg(options.global_size_factor, 0, 'g', 6));
    appendConsoleMessage(QStringLiteral("Temporary output: %1. The requested output is replaced only after mesh validation.").arg(pathString(temporaryPath)));
    process->start(executable, arguments);
}


void MainWindow::importGmshMesh()
{
    const QString start = m_activeProject ? pathString(m_activeProject->directory / "mesh") : QDir::homePath();
    const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("Import Gmsh Mesh"), start,
                                                       QStringLiteral("Gmsh Mesh (*.msh);;All Files (*.*)"));
    if (file.isEmpty()) return;
    importMeshFileAsync(file, false);
}

void MainWindow::importOpenFoamMesh()
{
    const QString start = m_activeProject ? pathString(m_activeProject->directory / "case") : QDir::homePath();
    const QString directory = QFileDialog::getExistingDirectory(this, QStringLiteral("Select OpenFOAM constant/polyMesh"), start);
    if (directory.isEmpty()) return;
    importMeshFileAsync(directory, true);
}

void MainWindow::importMeshFileAsync(const QString& path, bool openFoamPolyMesh)
{
    if (m_meshImportActive) {
        QMessageBox::information(this, QStringLiteral("Mesh Import In Progress"),
            QStringLiteral("A mesh import is already running. You can continue using the Workbench; the mesh will appear when parsing and validation finish."));
        return;
    }

    m_meshImportActive = true;
    const quint64 generation = ++m_meshImportGeneration;
    const std::filesystem::path sourcePath = fileSystemPath(path);
    const std::filesystem::path projectRoot = m_activeProject ? m_activeProject->directory : std::filesystem::path{};
    const QString label = openFoamPolyMesh ? QStringLiteral("Imported OpenFOAM polyMesh")
                                           : QStringLiteral("Imported Gmsh mesh");
    statusBar()->showMessage(QStringLiteral("Importing mesh in background: %1").arg(QFileInfo(path).fileName()));
    appendConsoleMessage(QStringLiteral("Mesh import started in background: %1. The UI remains available while the file is parsed and validated.").arg(path));

    const QPointer<MainWindow> guard(this);
    auto* task = QRunnable::create([guard, generation, sourcePath, projectRoot, openFoamPolyMesh, label]() mutable {
        auto loaded = std::make_shared<cfdworkbench::mesh::MeshLoadResult>();
        QString errorMessage;
        std::filesystem::path copiedAssetPath;
        bool copiedAsset = false;
        try {
            *loaded = openFoamPolyMesh
                ? cfdworkbench::mesh::readOpenFoamPolyMesh(sourcePath)
                : cfdworkbench::mesh::readGmsh(sourcePath);
            if (!projectRoot.empty() && !loaded->mesh.source_path.empty()) {
                const auto originalPath = loaded->mesh.source_path;
                copiedAssetPath = cfdworkbench::core::copyWorkspaceAssetIntoProject(
                    projectRoot, originalPath, "mesh", openFoamPolyMesh);
                std::error_code equivalentError;
                copiedAsset = !std::filesystem::equivalent(originalPath, copiedAssetPath, equivalentError)
                              || equivalentError;
                loaded->mesh.source_path = copiedAssetPath;
            }
        } catch (const std::exception& exception) {
            errorMessage = QString::fromUtf8(exception.what());
        } catch (...) {
            errorMessage = QStringLiteral("Unknown error while reading the mesh file.");
        }

        if (!guard) {
            if (copiedAsset) {
                std::error_code cleanupError;
                std::filesystem::remove_all(copiedAssetPath, cleanupError);
            }
            return;
        }
        QMetaObject::invokeMethod(guard.data(), [guard, generation, loaded, errorMessage,
                                                 copiedAssetPath, copiedAsset, label]() mutable {
            if (!guard) return;
            if (generation != guard->m_meshImportGeneration) {
                if (copiedAsset) {
                    std::error_code cleanupError;
                    std::filesystem::remove_all(copiedAssetPath, cleanupError);
                }
                return;
            }
            guard->m_meshImportActive = false;
            if (!errorMessage.isEmpty()) {
                guard->appendConsoleMessage(QStringLiteral("Mesh import failed: %1").arg(errorMessage));
                guard->statusBar()->showMessage(QStringLiteral("Mesh import failed"), 6000);
                QMessageBox::critical(guard, QStringLiteral("Mesh Import Failed"), errorMessage);
                return;
            }
            try {
                guard->loadMeshResult(std::move(*loaded), label);
            } catch (const std::exception& exception) {
                guard->appendConsoleMessage(QStringLiteral("Mesh parsed but could not be added to the project: %1")
                    .arg(QString::fromUtf8(exception.what())));
                QMessageBox::critical(guard, QStringLiteral("Mesh Import Failed"), QString::fromUtf8(exception.what()));
            }
        }, Qt::QueuedConnection);
    });
    QThreadPool::globalInstance()->start(task, QThread::LowPriority);
}

void MainWindow::convertGmshToOpenFoam()
{
    // Prefer the generated case's staged M5 converter. This is the normal
    // Mesh-workflow action after case generation: it creates constant/polyMesh
    // from the saved Gmsh source and runs checkMesh in the same case.
    if (m_activeProject && m_openFoamPanel != nullptr) {
        QString generatedCase = m_physicsConfigurationCase;
        const auto isM5GeneratedCase = [](const QString& directory) {
            const QDir root(directory);
            return (QFileInfo(root.filePath(QStringLiteral(".cfdworkbench-generated"))).isFile()
                    || QFileInfo(root.filePath(QStringLiteral(".cfdworkbench-vof-generated"))).isFile()
                    || QFileInfo(root.filePath(QStringLiteral(".cfdworkbench-eulerian-generated"))).isFile())
                && QFileInfo(root.filePath(QStringLiteral("constant/geometry/source.msh"))).isFile()
                && QFileInfo(root.filePath(QStringLiteral("system/cfdw-convert-gmsh-to-foam.sh"))).isFile()
                && QFileInfo(root.filePath(QStringLiteral("system/cfdw-model.properties"))).isFile();
        };
        const auto promoteManualScaffold = [this](const QString& directory) -> bool {
            const QDir root(directory);
            if (!QFileInfo(root.filePath(QStringLiteral(".cfdworkbench-scaffold"))).isFile()) return false;
            if (!m_activeProject || !m_currentMesh || m_openFoamPanel == nullptr) return false;
            if (m_currentMesh->topological_dimension != 3
                || (m_currentMesh->format != cfdworkbench::mesh::MeshFormat::Gmsh22
                    && m_currentMesh->format != cfdworkbench::mesh::MeshFormat::Gmsh41)) {
                QMessageBox::warning(this, QStringLiteral("3D Gmsh Mesh Required"),
                    QStringLiteral("A manual blank scaffold can be promoted through this route only after a 3D Gmsh volume mesh is loaded. 2D extrusion and multiphase cases retain their dedicated generation workflows."));
                return true;
            }
            const std::string physicsModel = m_activeProject->metadata.physics_model.empty()
                ? std::string("singlePhase") : m_activeProject->metadata.physics_model;
            if (physicsModel == "vof" || physicsModel == "eulerian") {
                QMessageBox::warning(this, QStringLiteral("Dedicated Multiphase Case Generation Required"),
                    QStringLiteral("This legacy blank-scaffold conversion path is single-phase only. For VOF or Eulerian projects, configure the phase model and use the unified Generate OpenFOAM Case action so the selected phase models and their dedicated fields are generated together."));
                return true;
            }
            try {
                const auto scaffoldIssues = cfdworkbench::openfoam::OpenFoamCaseScaffoldGenerator::validateGeneratedScaffold(
                    fileSystemPath(directory));
                if (!scaffoldIssues.empty()) {
                    QString details;
                    for (const auto& issue : scaffoldIssues) {
                        if (!details.isEmpty()) details += QLatin1Char('\n');
                        details += QString::fromUtf8(issue.c_str());
                    }
                    throw std::runtime_error("The selected blank case scaffold is incomplete or unsafe and cannot be promoted:\n" + details.toStdString());
                }

                auto model = cfdworkbench::physics::makeDefaultEngineeringModelConfiguration(*m_currentMesh);
                const auto modelIssues = cfdworkbench::physics::validateEngineeringModelConfiguration(*m_currentMesh, model);
                if (!modelIssues.empty()) {
                    QString details;
                    for (const auto& issue : modelIssues) {
                        if (!details.isEmpty()) details += QLatin1Char('\n');
                        details += QString::fromUtf8(issue.c_str());
                    }
                    throw std::runtime_error("The imported Gmsh physical groups cannot yet form a valid default case model:\n" + details.toStdString());
                }

                cfdworkbench::core::ProjectSimulationSetup setup;
                if (!m_activeProject->metadata.simulation_setup.empty()) {
                    setup = cfdworkbench::core::deserializeProjectSimulationSetup(
                        m_activeProject->metadata.simulation_setup);
                }
                const auto setupIssues = cfdworkbench::core::validateProjectSimulationSetup(setup);
                if (!setupIssues.empty())
                    throw std::runtime_error("The saved project Solution settings are invalid: " + setupIssues.front());

                cfdworkbench::openfoam::ThreeDCaseConfiguration configuration;
                configuration.caseName = QFileInfo(directory).fileName().toStdString();
                configuration.targetDirectory = fileSystemPath(directory);
                configuration.sourceMeshPath = m_currentMesh->source_path;
                configuration.engineeringModel = model;
                configuration.timeMode = setup.time_mode == "transient"
                    ? cfdworkbench::openfoam::CaseTimeMode::Transient
                    : cfdworkbench::openfoam::CaseTimeMode::Steady;
                if (configuration.timeMode == cfdworkbench::openfoam::CaseTimeMode::Steady) {
                    configuration.pressureVelocityCoupling = cfdworkbench::openfoam::PressureVelocityCoupling::SIMPLE;
                } else {
                    configuration.pressureVelocityCoupling = setup.pressure_velocity_coupling == "PISO"
                        ? cfdworkbench::openfoam::PressureVelocityCoupling::PISO
                        : cfdworkbench::openfoam::PressureVelocityCoupling::PIMPLE;
                }
                configuration.startFrom = setup.start_from;
                configuration.startTime = setup.start_time;
                configuration.stopAt = setup.stop_at;
                configuration.endTime = setup.end_time;
                configuration.deltaT = setup.delta_t;
                configuration.writeControl = setup.write_control;
                configuration.writeInterval = setup.write_interval;
                configuration.writeIntervalValue = setup.write_interval_value;
                configuration.purgeWrite = setup.purge_write;
                configuration.writeFormat = setup.write_format;
                configuration.writePrecision = setup.write_precision;
                configuration.writeCompression = setup.write_compression;
                configuration.timeFormat = setup.time_format;
                configuration.timePrecision = setup.time_precision;
                configuration.runTimeModifiable = setup.run_time_modifiable;
                configuration.adjustTimeStep = setup.adjust_time_step;
                configuration.maxCo = setup.max_co;
                configuration.pSolver = setup.p_solver;
                configuration.pSmoother = setup.p_smoother;
                configuration.pTolerance = setup.p_tolerance;
                configuration.pRelTol = setup.p_rel_tol;
                configuration.pMaxIter = setup.p_max_iter;
                configuration.pFinalTolerance = setup.p_final_tolerance;
                configuration.pFinalRelTol = setup.p_final_rel_tol;
                configuration.uSolver = setup.u_solver;
                configuration.uSmoother = setup.u_smoother;
                configuration.uTolerance = setup.u_tolerance;
                configuration.uRelTol = setup.u_rel_tol;
                configuration.uMaxIter = setup.u_max_iter;
                configuration.uFinalTolerance = setup.u_final_tolerance;
                configuration.uFinalRelTol = setup.u_final_rel_tol;
                configuration.pResidualControl = setup.p_residual_control;
                configuration.uResidualControl = setup.u_residual_control;
                configuration.pRelaxation = setup.p_relaxation;
                configuration.uRelaxation = setup.u_relaxation;
                configuration.nCorrectors = setup.n_correctors;
                configuration.nOuterCorrectors = setup.n_outer_correctors;
                configuration.nNonOrthogonalCorrectors = setup.n_non_orthogonal_correctors;
                configuration.parallelProcessingEnabled = setup.parallel_processing_enabled;
                configuration.decomposeParDictionary = setup.decompose_par_dictionary;
                configuration.ddtScheme = setup.ddt_scheme;
                configuration.d2dt2Scheme = setup.d2dt2_scheme;
                configuration.gradientScheme = setup.gradient_scheme;
                configuration.convectionScheme = setup.convection_scheme;
                configuration.turbulenceConvectionScheme = setup.turbulence_convection_scheme;
                configuration.laplacianScheme = setup.laplacian_scheme;
                configuration.interpolationScheme = setup.interpolation_scheme;
                configuration.surfaceNormalGradientScheme = setup.surface_normal_gradient_scheme;
                configuration.wallDistanceMethod = setup.wall_distance_method;

                const auto caseIssues = cfdworkbench::openfoam::ThreeDCaseGenerator::validateConfiguration(
                    *m_currentMesh, configuration);
                if (!caseIssues.empty()) {
                    QString details;
                    for (const auto& issue : caseIssues) {
                        if (!details.isEmpty()) details += QLatin1Char('\n');
                        details += QString::fromUtf8(issue.c_str());
                    }
                    throw std::runtime_error("The imported mesh cannot yet produce a valid Foundation 14 case:\n" + details.toStdString());
                }

                const auto generated = cfdworkbench::openfoam::ThreeDCaseGenerator{}.generate(
                    *m_currentMesh, configuration);
                (void)cfdworkbench::openfoam::OpenFoamCaseScaffoldGenerator::ensureStandardCaseWorkspace(
                    generated.caseDirectory);
                m_physicsConfigurationCase = pathString(generated.caseDirectory);
                m_activeProject->metadata.engineering_model =
                    cfdworkbench::physics::serializeEngineeringModelConfiguration(model);
                const auto caseReference = cfdworkbench::core::makeWorkspaceAssetReference(
                    m_activeProject->directory, generated.caseDirectory);
                m_activeProject->metadata.active_case = caseReference;
                m_activeProject->metadata.physics_case = caseReference;
                markProjectWorkspaceDirty();
                appendConsoleMessage(QStringLiteral("Promoted the blank case scaffold to a Foundation 14 M5 imported-mesh case. Generated %1 case files; ν = %2 m²/s.")
                    .arg(static_cast<qulonglong>(generated.filesWritten.size()))
                    .arg(generated.kinematicViscosity, 0, 'g', 10));
                appendConsoleMessage(QStringLiteral("Default patch/material values were seeded from Gmsh physical groups. Refine boundary conditions, turbulence, schemes and solver controls in the case Physics/Solution editors; changes are written back to this case."));
                auto* dock = findChild<QDockWidget*>(QStringLiteral("dockOpenFoamIntegration"));
                if (dock != nullptr) { dock->show(); dock->raise(); }
                m_openFoamPanel->convertGmshMesh(QString(), m_physicsConfigurationCase, true);
                statusBar()->showMessage(QStringLiteral("Blank case promoted; converting imported Gmsh mesh to OpenFOAM polyMesh…"), 8000);
                return true;
            } catch (const std::exception& error) {
                const QString message = QString::fromUtf8(error.what());
                appendConsoleMessage(QStringLiteral("Blank case promotion failed: %1").arg(message));
                QMessageBox::critical(this, QStringLiteral("Cannot Promote Blank OpenFOAM Case"), message);
                return true;
            }
        };
        if (promoteManualScaffold(m_physicsConfigurationCase)) return;
        if (!isM5GeneratedCase(generatedCase)) {
            const QString projectDir = pathString(m_activeProject->directory);
            for (const QString& candidate : {
                    QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D_VOF")),
                    QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D_Eulerian")),
                    QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_VOF")),
                    QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_Eulerian")),
                    QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D")),
                    QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_3D")),
                    QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14"))}) {
                if (isM5GeneratedCase(candidate)) { generatedCase = candidate; break; }
            }
        }
        if (isM5GeneratedCase(generatedCase)) {
            const QString boundary = QDir(generatedCase).filePath(QStringLiteral("constant/polyMesh/boundary"));
            const QString helper = QDir(generatedCase).filePath(QStringLiteral("system/cfdw-convert-gmsh-to-foam.sh"));
            if (!QFileInfo(boundary).isFile() || QFileInfo(boundary).size() == 0) {
                m_physicsConfigurationCase = generatedCase;
                auto* dock = findChild<QDockWidget*>(QStringLiteral("dockOpenFoamIntegration"));
                if (dock != nullptr) { dock->show(); dock->raise(); }
                appendConsoleMessage(QStringLiteral("Starting Mesh-stage Gmsh → OpenFOAM conversion for the active generated case: %1").arg(generatedCase));
                m_openFoamPanel->convertGmshMesh(QString(), generatedCase, true);
                statusBar()->showMessage(QStringLiteral("Converting the saved Gmsh mesh to OpenFOAM polyMesh and running checkMesh…"), 8000);
                return;
            }
            QMessageBox::information(this, QStringLiteral("OpenFOAM Mesh Already Converted"),
                QStringLiteral("The active generated case already contains constant/polyMesh/boundary. Use Check Mesh to revalidate it."));
            return;
        }
    }
    QString gmshFile;
    if (m_currentMesh && (m_currentMesh->format == cfdworkbench::mesh::MeshFormat::Gmsh22
                          || m_currentMesh->format == cfdworkbench::mesh::MeshFormat::Gmsh41)) {
        gmshFile = pathString(m_currentMesh->source_path);
    } else {
        gmshFile = QFileDialog::getOpenFileName(this, QStringLiteral("Select Gmsh Mesh to Convert"), QDir::homePath(),
                                                QStringLiteral("Gmsh Mesh (*.msh)"));
    }
    if (gmshFile.isEmpty()) return;
    QString suggested = m_activeProject ? pathString(m_activeProject->directory / "case" / "OpenFOAM14") : QDir::homePath();
    if (!m_physicsConfigurationCase.isEmpty()) suggested = m_physicsConfigurationCase;
    else if (m_currentMesh && m_currentMesh->topological_dimension == 3 && m_activeProject)
        suggested = pathString(m_activeProject->directory / "case" / "OpenFOAM14_3D");
    const QString caseDirectory = QFileDialog::getExistingDirectory(this, QStringLiteral("Select OpenFOAM Case Directory"), suggested);
    if (caseDirectory.isEmpty()) return;
    if (!QFileInfo(QDir(caseDirectory).filePath(QStringLiteral("system"))).isDir()) {
        QMessageBox::warning(this, QStringLiteral("OpenFOAM Case Required"),
            QStringLiteral("The selected directory must be an existing OpenFOAM case containing a system/ directory. Generate a case first."));
        return;
    }
    if (m_openFoamPanel == nullptr) return;
    const QDir selectedCaseRoot(caseDirectory);
    const bool useM5Conversion = QFileInfo(selectedCaseRoot.filePath(QStringLiteral(".cfdworkbench-generated"))).isFile()
        || QFileInfo(selectedCaseRoot.filePath(QStringLiteral(".cfdworkbench-vof-generated"))).isFile();
    if (m_currentMesh && m_currentMesh->topological_dimension == 3 && !useM5Conversion) {
        QMessageBox::warning(this, QStringLiteral("Generate the 3D Case First"),
            QStringLiteral("A 3D Gmsh mesh must be converted through its generated Milestone 5 case so the MSH 4.x source can be staged as ASCII MSH 2.2 and named physical patches/cell zones are preserved. Generate the 3D case first."));
        return;
    }
    auto* dock = findChild<QDockWidget*>(QStringLiteral("dockOpenFoamIntegration"));
    if (dock != nullptr) { dock->show(); dock->raise(); }
    appendConsoleMessage(useM5Conversion
        ? QStringLiteral("Starting the Milestone 5 staged MSH 2.2 conversion in case %1.").arg(caseDirectory)
        : QStringLiteral("Starting legacy Gmsh-to-OpenFOAM conversion for %1 in case %2.").arg(gmshFile, caseDirectory));
    m_openFoamPanel->convertGmshMesh(gmshFile, caseDirectory, useM5Conversion);
    statusBar()->showMessage(QStringLiteral("Gmsh-to-OpenFOAM conversion requested. Review the OpenFOAM Integration output."), 7000);
}


void MainWindow::checkOpenFoamMesh()
{
    QString suggested = !m_physicsConfigurationCase.isEmpty()
        ? m_physicsConfigurationCase
        : (m_activeProject ? pathString(m_activeProject->directory / "case" / "OpenFOAM14_3D") : QDir::homePath());
    if (m_currentMesh && m_currentMesh->format == cfdworkbench::mesh::MeshFormat::OpenFoamPolyMesh) {
        suggested = pathString(m_currentMesh->source_path.parent_path().parent_path());
    }
    const QString caseDirectory = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Select OpenFOAM Case Root for checkMesh"), suggested);
    if (caseDirectory.isEmpty() || m_openFoamPanel == nullptr) return;

    const QDir caseRoot(caseDirectory);
    const QString controlDict = caseRoot.filePath(QStringLiteral("system/controlDict"));
    if (!QFileInfo(controlDict).isFile() || QFileInfo(controlDict).size() <= 0) {
        QMessageBox::warning(this, QStringLiteral("Invalid OpenFOAM Case Directory"),
            QStringLiteral("Select the OpenFOAM case root: the selected folder must contain system/controlDict.\n\nDo not select the project's mesh/ folder or constant/polyMesh/ directly."));
        return;
    }

    // A generated M5 imported-mesh case contains its preserved source mesh and
    // the dedicated conversion helper. Detect it from those specific files,
    // not from the generic marker shared by legacy 2D cases.
    const QString generatedMarker = caseRoot.filePath(QStringLiteral(".cfdworkbench-generated"));
    const QString generatedVofMarker = caseRoot.filePath(QStringLiteral(".cfdworkbench-vof-generated"));
    const QString generatedEulerianMarker = caseRoot.filePath(QStringLiteral(".cfdworkbench-eulerian-generated"));
    const QString sourceMesh = caseRoot.filePath(QStringLiteral("constant/geometry/source.msh"));
    const QString conversionScript = caseRoot.filePath(QStringLiteral("system/cfdw-convert-gmsh-to-foam.sh"));
    const QString modelMetadata = caseRoot.filePath(QStringLiteral("system/cfdw-model.properties"));
    const bool hasM5Artifacts = QFileInfo(sourceMesh).exists()
        || QFileInfo(conversionScript).exists() || QFileInfo(modelMetadata).exists();
    const bool isVofCase = QFileInfo(generatedVofMarker).isFile();
    const bool isEulerianCase = QFileInfo(generatedEulerianMarker).isFile();
    const bool isM5Case = (QFileInfo(generatedMarker).isFile() || isVofCase || isEulerianCase)
        && QFileInfo(sourceMesh).isFile()
        && QFileInfo(conversionScript).isFile()
        && QFileInfo(modelMetadata).isFile();
    if (hasM5Artifacts && !isM5Case) {
        QMessageBox::warning(this, QStringLiteral("Incomplete M5 OpenFOAM Case"),
            QStringLiteral("The selected folder contains some M5 case files but is missing the complete source mesh, conversion helper or Workbench generation marker. Regenerate or repair the M5 case before running checkMesh."));
        return;
    }

    if (isM5Case) {
        std::vector<std::string> generationIssues;
        if (isVofCase) {
            generationIssues = cfdworkbench::openfoam::VofCaseGenerator::validateGeneratedCase(fileSystemPath(caseDirectory));
        } else if (isEulerianCase) {
            generationIssues = cfdworkbench::openfoam::EulerianCaseGenerator::validateGeneratedCase(fileSystemPath(caseDirectory));
        } else {
            generationIssues = cfdworkbench::openfoam::ThreeDCaseGenerator::validateGeneratedCase(fileSystemPath(caseDirectory));
        }
        if (!generationIssues.empty()) {
            QString details;
            for (const auto& issue : generationIssues) {
                if (!details.isEmpty()) details += QLatin1Char('\n');
                details += QString::fromUtf8(issue.c_str());
            }
            QMessageBox::warning(this, QStringLiteral("M5 Case Preflight Failed"),
                QStringLiteral("The generated case is incomplete or invalid. No WSL command was started.\n\n%1").arg(details));
            return;
        }
    }

    const QString polyMeshDirectory = caseRoot.filePath(QStringLiteral("constant/polyMesh"));
    const QStringList requiredPolyMeshFiles = {
        QStringLiteral("points"), QStringLiteral("faces"), QStringLiteral("owner"),
        QStringLiteral("neighbour"), QStringLiteral("boundary")
    };
    bool completePolyMesh = QFileInfo(polyMeshDirectory).isDir();
    for (const QString& fileName : requiredPolyMeshFiles) {
        const QFileInfo fileInfo(QDir(polyMeshDirectory).filePath(fileName));
        completePolyMesh = completePolyMesh && fileInfo.isFile() && fileInfo.size() > 0;
    }
    if (isM5Case) {
        const QFileInfo cellZones(QDir(polyMeshDirectory).filePath(QStringLiteral("cellZones")));
        completePolyMesh = completePolyMesh && cellZones.isFile() && cellZones.size() > 0;
    }

    auto* dock = findChild<QDockWidget*>(QStringLiteral("dockOpenFoamIntegration"));
    if (dock != nullptr) { dock->show(); dock->raise(); }

    if (!completePolyMesh) {
        if (!isM5Case) {
            QMessageBox::warning(this, QStringLiteral("OpenFOAM Mesh Not Converted"),
                QStringLiteral("The selected case does not contain a complete constant/polyMesh. Convert its Gmsh mesh first using Mesh → Convert Gmsh → OpenFOAM.\n\nThe application will not run checkMesh against an empty or incomplete mesh directory."));
            return;
        }
        appendConsoleMessage(QStringLiteral("No complete OpenFOAM polyMesh was found in %1. Starting the M5 Gmsh MSH 4.1 → ASCII MSH 2.2 → gmshToFoam conversion first; the conversion helper then runs checkMesh.")
            .arg(caseDirectory));
        m_openFoamPanel->convertGmshMesh(QString(), caseDirectory, true);
        statusBar()->showMessage(QStringLiteral("M5 mesh conversion and checkMesh started. Review the OpenFOAM Integration output."), 8000);
        return;
    }

    appendConsoleMessage(QStringLiteral("A complete constant/polyMesh was found in %1. Running checkMesh -allTopology -allGeometry; no solver will be launched.")
        .arg(caseDirectory));
    m_openFoamPanel->checkMesh(caseDirectory);
}


void MainWindow::loadMeshResult(cfdworkbench::mesh::MeshLoadResult result, const QString& label)
{
    const auto stats = result.statistics;
    if (m_activeProject && !result.mesh.source_path.empty()) {
        const bool isOpenFoam = result.mesh.format == cfdworkbench::mesh::MeshFormat::OpenFoamPolyMesh;
        const QString importedMeshRoot = isOpenFoam
            ? pathString(result.mesh.source_path.parent_path().parent_path()) : QString{};
        const bool importedFromMeshWorkspace = isOpenFoam && isMeshPreparationWorkspace(importedMeshRoot);
        const bool importedFromGeneratedCase = isOpenFoam && isGeneratedOpenFoamCaseRoot(importedMeshRoot);

        // Native polyMesh readers identify the mesh directory itself as
        // source_path (case/constant/polyMesh), so its parent-of-parent is the
        // containing OpenFOAM workspace/case. Keep that distinction explicit:
        // a ShipMesher workspace is not a simulation case.
        QString retainedGeneratedCase;
        if (isGeneratedOpenFoamCaseRoot(m_physicsConfigurationCase))
            retainedGeneratedCase = m_physicsConfigurationCase;
        if (retainedGeneratedCase.isEmpty()) {
            for (const auto* reference : {&m_activeProject->metadata.physics_case,
                                          &m_activeProject->metadata.active_case}) {
                if (reference->empty()) continue;
                try {
                    const QString candidate = pathString(cfdworkbench::core::resolveWorkspaceAssetReference(
                        m_activeProject->directory, *reference));
                    if (isGeneratedOpenFoamCaseRoot(candidate)) { retainedGeneratedCase = candidate; break; }
                } catch (...) { }
            }
        }

        // Store the mesh independently of its source workspace. This lets CAD,
        // Gmsh and native polyMesh feeds converge on the same project mesh slot.
        const auto retainedMeshPath = cfdworkbench::core::copyWorkspaceAssetIntoProject(
            m_activeProject->directory, result.mesh.source_path, "mesh", isOpenFoam);
        result.mesh.source_path = retainedMeshPath;
        m_activeProject->metadata.mesh_asset = cfdworkbench::core::makeWorkspaceAssetReference(
            m_activeProject->directory, retainedMeshPath);
        m_activeProject->metadata.mesh_kind = isOpenFoam ? "openfoam-polyMesh"
            : (result.mesh.format == cfdworkbench::mesh::MeshFormat::Gmsh22 ? "gmsh22" : "gmsh41");

        // Engineering boundary assignments are topology-bound. Preserve them
        // when a user merely reloads the exact same mesh (for example, after
        // checkMesh refreshes the viewport); invalidate them only when the
        // imported topology/patch contract no longer matches the saved setup.
        bool savedEngineeringModelStillMatches = false;
        if (!m_activeProject->metadata.engineering_model.empty()) {
            try {
                const auto savedEngineeringModel =
                    cfdworkbench::physics::deserializeEngineeringModelConfiguration(
                        m_activeProject->metadata.engineering_model);
                savedEngineeringModelStillMatches =
                    cfdworkbench::physics::validateEngineeringModelConfiguration(
                        result.mesh, savedEngineeringModel).empty();
            } catch (const std::exception&) {
                savedEngineeringModelStillMatches = false;
            }
        }
        if (!savedEngineeringModelStillMatches) {
            m_activeProject->metadata.engineering_model.clear();
            m_activeProject->metadata.physics_summary.clear();
            m_physicsConfigurationSummary.clear();
            appendConsoleMessage(QStringLiteral("The imported mesh changed its topology or patch signature; mesh-bound Physics assignments were cleared and must be reviewed before a new case is generated."));
        } else {
            appendConsoleMessage(QStringLiteral("The imported mesh matches the saved Physics topology and patch signature; existing mesh-bound assignments were retained."));
        }

        if (importedFromMeshWorkspace) {
            try {
                m_activeProject->metadata.mesh_workspace =
                    cfdworkbench::core::makeWorkspaceAssetReference(
                        m_activeProject->directory, fileSystemPath(importedMeshRoot));
            } catch (const std::exception&) {
                m_activeProject->metadata.mesh_workspace.clear();
            }
            // blockMesh/snappyHexMesh still need this workspace for their
            // native utilities, but it is never registered as active_case.
            m_physicsConfigurationCase = importedMeshRoot;
            m_activeProject->metadata.active_case.clear();
            m_activeProject->metadata.physics_case.clear();
        } else if (importedFromGeneratedCase) {
            // Importing a generated case's own polyMesh keeps its native files
            // authoritative and retains the same run/edit target.
            m_physicsConfigurationCase = importedMeshRoot;
            m_activeProject->metadata.mesh_workspace.clear();
            try {
                const auto reference = cfdworkbench::core::makeWorkspaceAssetReference(
                    m_activeProject->directory, fileSystemPath(importedMeshRoot));
                m_activeProject->metadata.active_case = reference;
                m_activeProject->metadata.physics_case = reference;
            } catch (const std::exception&) {
                m_activeProject->metadata.active_case.clear();
                m_activeProject->metadata.physics_case.clear();
            }
        } else if (isOpenFoam && !retainedGeneratedCase.isEmpty()
                   && QFileInfo(QDir(retainedGeneratedCase).filePath(QStringLiteral("constant/polyMesh/boundary"))).isFile()) {
            // Retain a previously selected completed case only if the imported
            // mesh comes from that same case. Do not attach an unrelated mesh
            // to an existing solver dictionary set.
            const QFileInfo activeInfo(retainedGeneratedCase);
            const QFileInfo importedInfo(importedMeshRoot);
            const QString activeCanonical = activeInfo.canonicalFilePath().isEmpty()
                ? activeInfo.absoluteFilePath() : activeInfo.canonicalFilePath();
            const QString importedCanonical = importedInfo.canonicalFilePath().isEmpty()
                ? importedInfo.absoluteFilePath() : importedInfo.canonicalFilePath();
            if (activeCanonical == importedCanonical) {
                m_physicsConfigurationCase = retainedGeneratedCase;
            } else {
                m_physicsConfigurationCase.clear();
                m_activeProject->metadata.active_case.clear();
                m_activeProject->metadata.physics_case.clear();
            }
            m_activeProject->metadata.mesh_workspace.clear();
        } else {
            // A fresh Gmsh mesh or a standalone native polyMesh is only a mesh
            // input. The next action is project Physics configuration and
            // Generate OpenFOAM Case, not editing or running an older case.
            m_physicsConfigurationCase.clear();
            m_activeProject->metadata.active_case.clear();
            m_activeProject->metadata.physics_case.clear();
            m_activeProject->metadata.mesh_workspace.clear();
            m_monitoringCaseDirectory.clear();
        }
        markProjectWorkspaceDirty();
    }
    m_currentMesh = std::make_shared<cfdworkbench::mesh::MeshData>(std::move(result.mesh));
    updateMeshTreeAndViewport();
    appendConsoleMessage(QStringLiteral("%1: %2 points, %3 cells, %4 faces, %5 patches, %6 unique edges.")
        .arg(label).arg(static_cast<qulonglong>(stats.points)).arg(static_cast<qulonglong>(stats.cells))
        .arg(static_cast<qulonglong>(stats.faces)).arg(static_cast<qulonglong>(stats.boundary_patches))
        .arg(static_cast<qulonglong>(stats.edges)));
    appendConsoleMessage(QStringLiteral("Bounds: X [%1, %2], Y [%3, %4], Z [%5, %6].")
        .arg(stats.bounds_min.x, 0, 'g', 6).arg(stats.bounds_max.x, 0, 'g', 6)
        .arg(stats.bounds_min.y, 0, 'g', 6).arg(stats.bounds_max.y, 0, 'g', 6)
        .arg(stats.bounds_min.z, 0, 'g', 6).arg(stats.bounds_max.z, 0, 'g', 6));
    appendConsoleMessage(QStringLiteral("Mesh assignment: %1 physical volume groups, %2 unassigned volume cells, %3 boundary patches, %4 unassigned exterior faces, %5 multi-patch exterior faces.")
        .arg(static_cast<qulonglong>(stats.physical_volume_groups))
        .arg(static_cast<qulonglong>(stats.unassigned_volume_cells))
        .arg(static_cast<qulonglong>(stats.boundary_patches))
        .arg(static_cast<qulonglong>(stats.unassigned_boundary_faces))
        .arg(static_cast<qulonglong>(stats.ambiguous_boundary_faces)));
    appendConsoleMessage(QStringLiteral("Local quality screening: %1 degenerate faces, %2 degenerate volume cells, %3 non-manifold faces, %4 invalid connectivity indices.")
        .arg(static_cast<qulonglong>(stats.degenerate_faces))
        .arg(static_cast<qulonglong>(stats.degenerate_cells))
        .arg(static_cast<qulonglong>(stats.non_manifold_faces))
        .arg(static_cast<qulonglong>(stats.invalid_connectivity)));
    appendConsoleMessage(QStringLiteral("Local quality checks are screening only. Run OpenFOAM checkMesh on the converted polyMesh before solver execution."));
    for (const auto& warning : result.warnings) appendConsoleMessage(QStringLiteral("Mesh warning: %1").arg(QString::fromStdString(warning)));
    statusBar()->showMessage(QStringLiteral("Mesh loaded: %1 points, %2 patches")
        .arg(static_cast<qulonglong>(stats.points)).arg(static_cast<qulonglong>(stats.boundary_patches)), 6000);
}

void MainWindow::markProjectWorkspaceDirty()
{
    if (!m_activeProject) return;
    m_activeProject->dirty = true;
    m_autosaveWritten = false;
    autosaveActiveProject();
    if (QApplication::activeModalWidget() == nullptr) {
        updateProjectUi();
    } else {
        // Keep the modified indicator responsive without rebuilding the tree
        // beneath a live modal dialog. Modal workflows refresh it on return.
        setWindowModified(true);
        if (auto* status = findChild<QLabel*>(QStringLiteral("statusMessage"))) {
            status->setText(QStringLiteral("Project: %1 (modified)")
                .arg(QString::fromUtf8(m_activeProject->metadata.name.c_str())));
        }
    }
}

void MainWindow::restoreProjectWorkspace()
{
    if (!m_activeProject) return;
    const auto root = m_activeProject->directory;
    const auto& workspace = m_activeProject->metadata;

    if (!workspace.geometry_asset.empty()) {
        try {
            const auto asset = cfdworkbench::core::resolveWorkspaceAssetReference(root, workspace.geometry_asset);
            m_importedGeometryFile = pathString(asset);
            if (workspace.geometry_kind == "gmsh-script") {
                m_geometryIsGmshScript = true;
                appendConsoleMessage(QStringLiteral("Restored project Gmsh geometry script: %1").arg(m_importedGeometryFile));
            } else if (workspace.geometry_kind == "cad") {
                if (!cfdworkbench::geometry::cadKernelAvailable()) {
                    appendConsoleMessage(QStringLiteral("CAD asset reference restored, but OpenCASCADE is unavailable; geometry was not imported: %1").arg(m_importedGeometryFile));
                } else {
                    cfdworkbench::geometry::CadImportOptions options;
                    options.linear_deflection = 0.001;
                    options.angular_deflection_radians = 0.35;
                    options.relative_linear_deflection = true;
                    auto model = cfdworkbench::geometry::importCadGeometry(asset, options);
                    if (model.empty()) throw std::runtime_error("CAD asset contains no renderable geometry.");
                    m_cadGeometry = std::make_shared<cfdworkbench::geometry::CadGeometryModel>(std::move(model));
                    m_viewport->setCadGeometry(m_cadGeometry);
                    m_simulationTree->setCadGeometryItems(*m_cadGeometry);
                    appendConsoleMessage(QStringLiteral("Restored CAD model: %1 bodies, %2 faces.")
                        .arg(static_cast<qulonglong>(m_cadGeometry->body_count))
                        .arg(static_cast<qulonglong>(m_cadGeometry->faces.size())));
                }
            }
        } catch (const std::exception& error) {
            appendConsoleMessage(QStringLiteral("Could not restore project geometry asset: %1").arg(QString::fromUtf8(error.what())));
        }
    }

    auto restoreCaseReference = [this, &root](const std::string& reference,
                                               const QString& description) -> QString {
        if (reference.empty()) return {};
        try {
            const auto casePath = cfdworkbench::core::resolveWorkspaceAssetReference(root, reference);
            if (!std::filesystem::is_directory(casePath)) {
                throw std::runtime_error("The saved case reference is not a directory.");
            }
            return pathString(casePath);
        } catch (const std::exception& error) {
            appendConsoleMessage(QStringLiteral("Could not restore %1 reference: %2")
                .arg(description, QString::fromUtf8(error.what())));
            return {};
        }
    };
    m_physicsConfigurationCase = restoreCaseReference(workspace.physics_case,
                                                        QStringLiteral("physics case"));
    m_physicsConfigurationSummary = QString::fromUtf8(workspace.physics_summary.c_str());
    if (m_physicsConfigurationCase.isEmpty()) {
        m_physicsConfigurationCase = restoreCaseReference(workspace.active_case,
                                                            QStringLiteral("active case"));
    }
    if (m_physicsConfigurationCase.isEmpty()) {
        m_physicsConfigurationCase = restoreCaseReference(workspace.mesh_workspace,
                                                            QStringLiteral("mesh-preparation workspace"));
    }

    const std::string savedEngineeringModel = workspace.engineering_model;
    auto validateRestoredEngineeringModel = [this, savedEngineeringModel]() {
        if (savedEngineeringModel.empty()) return;
        if (m_currentMesh) {
            try {
                const auto savedModel = cfdworkbench::physics::deserializeEngineeringModelConfiguration(savedEngineeringModel);
                const auto issues = cfdworkbench::physics::validateEngineeringModelConfiguration(*m_currentMesh, savedModel);
                if (issues.empty()) {
                    if (m_physicsConfigurationSummary.isEmpty()) {
                        m_physicsConfigurationSummary = QString::fromStdString(
                            cfdworkbench::physics::summarizeEngineeringModelConfiguration(savedModel));
                    }
                    appendConsoleMessage(QStringLiteral("Restored the saved 3D engineering model and verified its prepared-mesh binding."));
                } else {
                    appendConsoleMessage(QStringLiteral("Saved 3D engineering model is retained but not active because its mesh binding/assignments need review: %1")
                        .arg(QString::fromUtf8(issues.front().c_str())));
                }
            } catch (const std::exception& error) {
                appendConsoleMessage(QStringLiteral("Saved 3D engineering model is retained but could not be parsed: %1").arg(QString::fromUtf8(error.what())));
            }
        } else {
            appendConsoleMessage(QStringLiteral("Saved 3D engineering model metadata is present, but no mesh asset was restored to verify its binding."));
        }
    };
    auto finishWorkspaceRestore = [this, validateRestoredEngineeringModel]() {
        validateRestoredEngineeringModel();
        refreshTreePresentation();
        if (m_simulationTree != nullptr && m_simulationTree->currentItem() != nullptr) {
            updatePropertiesForItem(m_simulationTree->currentItem());
        }
    };

    if (!workspace.mesh_asset.empty()) {
        try {
            const auto asset = cfdworkbench::core::resolveWorkspaceAssetReference(root, workspace.mesh_asset);
            const std::string meshKind = workspace.mesh_kind;
            const quint64 generation = ++m_meshImportGeneration;
            m_meshImportActive = true;
            statusBar()->showMessage(QStringLiteral("Restoring project mesh in background…"));
            appendConsoleMessage(QStringLiteral("Project mesh restore is running in the background; the workspace remains interactive."));
            const QPointer<MainWindow> guard(this);
            auto* task = QRunnable::create([guard, generation, asset, meshKind,
                                             finishWorkspaceRestore]() mutable {
                auto loaded = std::make_shared<cfdworkbench::mesh::MeshLoadResult>();
                QString errorMessage;
                try {
                    if (meshKind == "gmsh22" || meshKind == "gmsh41") {
                        *loaded = cfdworkbench::mesh::readGmsh(asset);
                    } else if (meshKind == "openfoam-polyMesh") {
                        *loaded = cfdworkbench::mesh::readOpenFoamPolyMesh(asset);
                    } else {
                        throw std::runtime_error("The saved mesh asset has an unsupported format marker.");
                    }
                } catch (const std::exception& error) {
                    errorMessage = QString::fromUtf8(error.what());
                } catch (...) {
                    errorMessage = QStringLiteral("Unknown error while restoring the project mesh.");
                }
                if (!guard) return;
                QMetaObject::invokeMethod(guard.data(), [guard, generation, loaded, errorMessage,
                                                         finishWorkspaceRestore]() mutable {
                    if (!guard || generation != guard->m_meshImportGeneration) return;
                    guard->m_meshImportActive = false;
                    if (!errorMessage.isEmpty()) {
                        guard->appendConsoleMessage(QStringLiteral("Could not restore project mesh asset: %1").arg(errorMessage));
                    } else {
                        guard->m_currentMesh = std::make_shared<cfdworkbench::mesh::MeshData>(std::move(loaded->mesh));
                        guard->updateMeshTreeAndViewport();
                        guard->appendConsoleMessage(QStringLiteral("Restored project mesh: %1 points, %2 cells.")
                            .arg(static_cast<qulonglong>(loaded->statistics.points))
                            .arg(static_cast<qulonglong>(loaded->statistics.cells)));
                    }
                    finishWorkspaceRestore();
                }, Qt::QueuedConnection);
            });
            QThreadPool::globalInstance()->start(task, QThread::LowPriority);
            return;
        } catch (const std::exception& error) {
            appendConsoleMessage(QStringLiteral("Could not restore project mesh asset: %1").arg(QString::fromUtf8(error.what())));
        }
    }

    finishWorkspaceRestore();
}

void MainWindow::clearImportedModelState()
{
    ++m_meshImportGeneration;
    m_meshImportActive = false;
    ++m_gmshValidationGeneration;
    m_gmshValidationActive = false;
    if (m_monitoringTimer != nullptr) m_monitoringTimer->stop();
    ++m_monitoringGeneration;
    m_monitoringCaseDirectory.clear();
    m_solverLogMonitor.reset();
    m_postProcessingMonitoring = {};
    m_postProcessingDataset = {};
    // Do not clear m_postProcessingScanActive while a worker may still be
    // scanning an older case. Its generation check discards stale results;
    // keeping the single-flight flag prevents overlapping directory scans.
    m_finalPostProcessingScanPending = false;
    updateMonitoringWidgets();

    // Clear the previous project's in-memory scene before restoring any
    // project-relative geometry and mesh references for the next project.
    m_importedGeometryFile.clear();
    m_geometryIsGmshScript = false;
    m_cadGeometry.reset();
    m_currentMesh.reset();
    if (m_viewport != nullptr) m_viewport->clearCadGeometry();
    if (m_resultsViewport != nullptr) m_resultsViewport->clearOpenFoamCase();
    if (m_simulationTree != nullptr) m_simulationTree->clearCadGeometryItems();
    m_physicsConfigurationSummary.clear();
    m_physicsConfigurationCase.clear();
    if (m_viewport != nullptr) m_viewport->setMesh({});
    if (m_simulationTree != nullptr) {
        m_simulationTree->setBoundaryPatches({});
        if (m_simulationTree->topLevelItemCount() > 0) {
            m_simulationTree->setCurrentItem(m_simulationTree->topLevelItem(0));
        }
    }
}

void MainWindow::updateMeshTreeAndViewport()
{
    if (!m_currentMesh) return;
    QStringList patchNames;
    for (const auto& patch : m_currentMesh->boundary_patches) patchNames.push_back(QString::fromStdString(patch.name));
    if (m_simulationTree != nullptr) {
        m_simulationTree->setBoundaryPatches(patchNames);
        const auto items = m_simulationTree->findItems(QStringLiteral("Mesh Statistics"), Qt::MatchExactly | Qt::MatchRecursive, 0);
        if (!items.isEmpty()) m_simulationTree->setCurrentItem(items.front());
    }
    if (m_viewport != nullptr) m_viewport->setMesh(m_currentMesh);
    refreshTreePresentation();
    if (m_simulationTree != nullptr) updatePropertiesForItem(m_simulationTree->currentItem());
}

void MainWindow::editProjectProperties()
{
    if (!m_activeProject) {
        return;
    }
    ProjectDialog dialog(QString::fromUtf8(m_activeProject->metadata.name.c_str()),
                         QString::fromUtf8(m_activeProject->metadata.description.c_str()), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const std::string newName = dialog.projectName().toUtf8().toStdString();
    const std::string newDescription = dialog.description().toUtf8().toStdString();
    std::string validationError;
    if (!cfdworkbench::core::ProjectStore::isValidProjectName(newName, &validationError)) {
        QMessageBox::warning(this, QStringLiteral("Invalid Project Name"),
                             QString::fromUtf8(validationError.c_str()));
        return;
    }
    if (newName == m_activeProject->metadata.name
        && newDescription == m_activeProject->metadata.description) {
        return;
    }

    m_activeProject->metadata.name = newName;
    m_activeProject->metadata.description = newDescription;
    m_activeProject->dirty = true;
    m_autosaveWritten = false;
    updateProjectUi();
    appendConsoleMessage(QStringLiteral("Project metadata changed. Writing a recovery snapshot; use Save Project to commit it."));
    autosaveActiveProject();
    statusBar()->showMessage(QStringLiteral("Project has unsaved changes"), 4000);
}

bool MainWindow::promptToSaveProjectChanges()
{
    if (!m_activeProject || !m_activeProject->dirty) {
        return true;
    }

    QMessageBox prompt(this);
    prompt.setIcon(QMessageBox::Warning);
    prompt.setWindowTitle(QStringLiteral("Unsaved Project Changes"));
    prompt.setText(QStringLiteral("The project '%1' has unsaved changes.")
                       .arg(QString::fromUtf8(m_activeProject->metadata.name.c_str())));
    prompt.setInformativeText(QStringLiteral("Save your changes before continuing? Choosing Discard leaves any autosave recovery snapshot available."));
    auto* saveButton = prompt.addButton(QMessageBox::Save);
    auto* discardButton = prompt.addButton(QMessageBox::Discard);
    prompt.addButton(QMessageBox::Cancel);
    prompt.setDefaultButton(QMessageBox::Save);
    prompt.exec();

    if (prompt.clickedButton() == saveButton) {
        try {
            m_projectStore.save(*m_activeProject);
            m_autosaveWritten = false;
            updateProjectUi();
            appendConsoleMessage(QStringLiteral("Saved project before switching.") );
            return true;
        } catch (const std::exception& error) {
            QMessageBox::critical(this, QStringLiteral("Save Project Failed"),
                                  QString::fromUtf8(error.what()));
            return false;
        }
    }
    if (prompt.clickedButton() == discardButton) {
        try {
            // Reload the last committed configuration so Discard actually drops
            // the in-memory edits. A previously written recovery snapshot is
            // intentionally left in place and can still be recovered later.
            auto savedProject = m_projectStore.open(m_activeProject->configuration_file);
            m_activeProject = std::move(savedProject.project);
            m_autosaveWritten = savedProject.recovery_available;
            clearImportedModelState();
            restoreProjectWorkspace();
            updateProjectUi();
            appendConsoleMessage(QStringLiteral("Discarded unsaved in-memory project changes and restored the last saved workspace references."));
            return true;
        } catch (const std::exception& error) {
            QMessageBox::critical(this, QStringLiteral("Cannot Discard Changes"),
                                  QStringLiteral("The last saved project could not be reloaded. The current project was left unchanged.\n\n%1")
                                      .arg(QString::fromUtf8(error.what())));
            return false;
        }
    }
    return false;
}

void MainWindow::loadOpenFoamResults()
{
    if (m_resultsViewport == nullptr) return;
    QString initialDirectory = m_monitoringCaseDirectory;
    if (initialDirectory.isEmpty()) initialDirectory = m_physicsConfigurationCase;
    if (initialDirectory.isEmpty() && m_activeProject.has_value()) {
        const QString projectDirectory = pathString(m_activeProject->directory);
        const QString preferred = QDir(projectDirectory).filePath(QStringLiteral("case/OpenFOAM14_3D"));
        const QString fallback = QDir(projectDirectory).filePath(QStringLiteral("case/OpenFOAM14"));
        initialDirectory = QFileInfo(preferred).isDir() ? preferred : fallback;
    }
    if (initialDirectory.isEmpty() || !QFileInfo(initialDirectory).isDir()) {
        initialDirectory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    }
    const QString selected = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Open OpenFOAM Result Case"), initialDirectory,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (selected.isEmpty()) return;

    QString error;
    if (!m_resultsViewport->loadOpenFoamCase(selected, &error)) {
        QMessageBox::warning(this, QStringLiteral("OpenFOAM Results"),
            error.isEmpty() ? QStringLiteral("The selected case could not be loaded by the embedded visualization reader.") : error);
        appendConsoleMessage(QStringLiteral("OpenFOAM results load failed: %1").arg(error));
        return;
    }
    showResultsView();
    appendConsoleMessage(QStringLiteral("Loading OpenFOAM results in the background from %1").arg(QDir::toNativeSeparators(selected)));
    refreshTreePresentation();
    if (m_simulationTree != nullptr) updatePropertiesForItem(m_simulationTree->currentItem());
}

void MainWindow::openInParaView()
{
    if (m_openFoamPanel == nullptr) {
        QMessageBox::warning(this, QStringLiteral("ParaView Unavailable"),
            QStringLiteral("The OpenFOAM WSL integration is not initialized."));
        return;
    }
    if (m_openFoamPanel->solverRunning()) {
        QMessageBox::information(this, QStringLiteral("Solver Running"),
            QStringLiteral("Open ParaView after the current solver run has completed or has been stopped. Live snapshots remain available in the Workbench while the solver runs."));
        return;
    }
    QString suggested = m_monitoringCaseDirectory;
    if (suggested.isEmpty()) suggested = m_physicsConfigurationCase;
    if (suggested.isEmpty() && m_activeProject.has_value()) {
        const QString projectDir = pathString(m_activeProject->directory);
        for (const QString& relative : {QStringLiteral("case/OpenFOAM14_2D"),
                                        QStringLiteral("case/OpenFOAM14_3D"),
                                        QStringLiteral("case/OpenFOAM14"),
                                        QStringLiteral("case")}) {
            const QString candidate = QDir(projectDir).filePath(relative);
            if (QFileInfo(QDir(candidate).filePath(QStringLiteral("system/controlDict"))).isFile()) {
                suggested = candidate;
                break;
            }
        }
    }
    // Prefer the active simulation/configuration case so final post-processing
    // is a one-click action. Ask for a directory only when no valid active case
    // is known, or when the remembered path is no longer a valid OpenFOAM case.
    QString caseDirectory = suggested;
    if (caseDirectory.isEmpty()
        || !QFileInfo(QDir(caseDirectory).filePath(QStringLiteral("system/controlDict"))).isFile()) {
        caseDirectory = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Select OpenFOAM Case for ParaView"), suggested,
            QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
        if (caseDirectory.isEmpty()) return;
    }
    if (!QFileInfo(QDir(caseDirectory).filePath(QStringLiteral("system/controlDict"))).isFile()) {
        QMessageBox::warning(this, QStringLiteral("Invalid OpenFOAM Case"),
            QStringLiteral("The selected folder does not contain system/controlDict."));
        return;
    }
    if (!m_openFoamPanel->isEnvironmentReady()) {
        QMessageBox::information(this, QStringLiteral("OpenFOAM Environment Required"),
            QStringLiteral("Detect the WSL2 OpenFOAM Foundation 14 environment first. ParaView will be launched using the Foundation 14 paraFoam utility in the selected WSL distribution."));
        raiseDock(QStringLiteral("dockOpenFoamIntegration"));
        return;
    }
    appendConsoleMessage(QStringLiteral("Launching Foundation 14 paraFoam for case: %1").arg(caseDirectory));
    if (m_openFoamPanel->runCaseUtility(caseDirectory, QStringLiteral("paraFoam"), {})) {
        statusBar()->showMessage(QStringLiteral("ParaView launched through OpenFOAM Foundation 14 paraFoam. Close ParaView to return control to the Workbench."), 10000);
    }
}

void MainWindow::showResultsView()
{
    if (m_mainViewportTabs == nullptr || m_resultsViewport == nullptr) return;
    setWorkspaceTab(QStringLiteral("pressure"));
    if (!m_resultsViewport->hasOpenFoamCase()) {
        statusBar()->showMessage(QStringLiteral("Load an OpenFOAM case to view the actual pressure and velocity fields."), 7000);
    }
}

void MainWindow::clearResultsView()
{
    if (m_resultsViewport != nullptr) m_resultsViewport->clearOpenFoamCase();
    refreshTreePresentation();
}

void MainWindow::configureProjectSimulationSetup(int initialTab, bool forceProjectSettings)
{
    if (!m_activeProject) {
        QMessageBox::information(this, QStringLiteral("OpenFOAM Dictionary Setup"),
            QStringLiteral("Create or open a CFD Workbench project before configuring project-level OpenFOAM dictionaries."));
        return;
    }

    QString activeNativeCase = m_physicsConfigurationCase;
    if (!isGeneratedOpenFoamCaseRoot(activeNativeCase)) {
        for (const auto* reference : {&m_activeProject->metadata.physics_case,
                                      &m_activeProject->metadata.active_case,
                                      &m_activeProject->metadata.mesh_workspace}) {
            if (reference->empty()) continue;
            try {
                const QString candidate = pathString(cfdworkbench::core::resolveWorkspaceAssetReference(
                    m_activeProject->directory, *reference));
                if (isGeneratedOpenFoamCaseRoot(candidate)) { activeNativeCase = candidate; break; }
            } catch (...) { }
        }
    }
    if (!forceProjectSettings && isGeneratedOpenFoamCaseRoot(activeNativeCase)) {
        m_physicsConfigurationCase = activeNativeCase;
        openNativeOpenFoamCaseBrowser(QStringLiteral("system"));
        return;
    }

    using cfdworkbench::core::ProjectSimulationSetup;
    ProjectSimulationSetup setup;
    if (!m_activeProject->metadata.simulation_setup.empty()) {
        try {
            setup = cfdworkbench::core::deserializeProjectSimulationSetup(
                m_activeProject->metadata.simulation_setup);
        } catch (const std::exception& error) {
            QMessageBox::warning(this, QStringLiteral("Saved OpenFOAM Setup"),
                QStringLiteral("The saved project configuration could not be loaded. Defaults are shown; saving will replace the invalid configuration.\n\n%1")
                    .arg(QString::fromUtf8(error.what())));
        }
    }
    // The selected project model determines which model-specific settings are
    // relevant. Never infer the active model from the legacy compatibility
    // mirror: it may contain the most recently edited model, not the selected one.
    const bool eulerianProject = m_activeProject->metadata.physics_model == "eulerian";
    const bool vofProject = m_activeProject->metadata.physics_model == "vof";
    QStringList eulerianPhaseNames;
    if (eulerianProject) {
        const auto serialized = serializedMultiphaseSetupForModel(
            m_activeProject->metadata, cfdworkbench::physics::PhysicsModelKind::Eulerian);
        if (!serialized.empty()) {
            try {
                const auto multiphase = cfdworkbench::physics::deserializeMultiphaseModelConfiguration(serialized);
                if (multiphase.model == cfdworkbench::physics::PhysicsModelKind::Eulerian) {
                    for (const auto& phase : multiphase.phases)
                        eulerianPhaseNames.push_back(QString::fromStdString(phase.name));
                }
            } catch (...) {
                // Detailed model configuration reports malformed settings when
                // the Physics workflow is opened; retain a usable shared editor.
            }
        }
    }

    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("projectSimulationSetupDialog"));
    dialog.setWindowTitle(QStringLiteral("OpenFOAM Dictionary Setup — Foundation 14"));
    dialog.setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    dialog.setSizeGripEnabled(true);
    QScreen* setupScreen = screen();
    if (setupScreen == nullptr) setupScreen = QApplication::primaryScreen();
    const QRect available = setupScreen != nullptr
        ? setupScreen->availableGeometry() : QRect(0, 0, 1280, 800);
    const int setupWidth = std::max(520, std::min(980, available.width() - 32));
    const int setupHeight = std::max(360, std::min(780, available.height() - 48));
    dialog.setMinimumSize(std::min(720, setupWidth), std::min(560, setupHeight));
    dialog.setMaximumSize(setupWidth, setupHeight);
    dialog.resize(setupWidth, setupHeight);
    dialog.move(available.x() + (available.width() - setupWidth) / 2,
                available.y() + (available.height() - setupHeight) / 2);
    auto* root = new QVBoxLayout(&dialog);
    auto* intro = new QLabel(QStringLiteral(
        "Configure project-level OpenFOAM settings before case generation. They are saved with the project and written into the generated case once. After generation, native case files become authoritative: use Native OpenFOAM Case Files to inspect and edit dictionaries. These project settings will not overwrite later native edits."), &dialog);
    intro->setWordWrap(true);
    root->addWidget(intro);

    auto* tabs = new QTabWidget(&dialog);
    tabs->setObjectName(QStringLiteral("projectSimulationSetupTabs"));
    auto* controlPage = new QWidget;
    auto* schemesPage = new QWidget;
    auto* solutionPage = new QWidget;
    auto* monitorPage = new QWidget;
    auto* parallelPage = new QWidget;
    auto* controlScroll = new QScrollArea(tabs);
    auto* schemesScroll = new QScrollArea(tabs);
    auto* solutionScroll = new QScrollArea(tabs);
    auto* monitorScroll = new QScrollArea(tabs);
    auto* parallelScroll = new QScrollArea(tabs);
    for (QScrollArea* scroll : {controlScroll, schemesScroll, solutionScroll, monitorScroll, parallelScroll}) {
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
    }
    controlScroll->setWidget(controlPage);
    schemesScroll->setWidget(schemesPage);
    solutionScroll->setWidget(solutionPage);
    monitorScroll->setWidget(monitorPage);
    parallelScroll->setWidget(parallelPage);
    auto* controlForm = new QFormLayout(controlPage);
    auto* schemesForm = new QFormLayout(schemesPage);
    auto* solutionForm = new QFormLayout(solutionPage);
    auto* monitorForm = new QFormLayout(monitorPage);
    auto* parallelForm = new QFormLayout(parallelPage);
    tabs->addTab(controlScroll, QStringLiteral("controlDict"));
    tabs->addTab(schemesScroll, QStringLiteral("fvSchemes"));
    tabs->addTab(solutionScroll, QStringLiteral("fvSolution"));
    tabs->addTab(monitorScroll, QStringLiteral("Monitors"));
    tabs->addTab(parallelScroll, QStringLiteral("decomposeParDict"));

    if (initialTab >= 0 && initialTab < tabs->count()) {
        for (int index = tabs->count() - 1; index >= 0; --index) {
            if (index != initialTab) tabs->removeTab(index);
        }
        const QString titles[] = {
            QStringLiteral("Project controlDict — Foundation 14"),
            QStringLiteral("Project fvSchemes — Foundation 14"),
            QStringLiteral("Project fvSolution — Foundation 14"),
            QStringLiteral("Project Monitors — Foundation 14"),
            QStringLiteral("Project decomposeParDict — Foundation 14")
        };
        dialog.setWindowTitle(titles[initialTab]);
    } else {
        tabs->setCurrentIndex(0);
    }

    const auto makeDouble = [](QWidget* parent, double value, double minimum, double maximum, int decimals) {
        auto* widget = new QDoubleSpinBox(parent);
        widget->setRange(minimum, maximum);
        widget->setDecimals(decimals);
        widget->setValue(value);
        widget->setKeyboardTracking(false);
        return widget;
    };
    const auto makeInteger = [](QWidget* parent, unsigned value, int minimum, int maximum) {
        auto* widget = new QSpinBox(parent);
        widget->setRange(minimum, maximum);
        widget->setValue(static_cast<int>(value));
        widget->setKeyboardTracking(false);
        return widget;
    };
    const auto makeNativeCombo = [](QWidget* parent, const QString& objectName,
                                    const QStringList& options, const std::string& selected,
                                    bool editable = false) {
        auto* widget = new QComboBox(parent);
        widget->setObjectName(objectName);
        widget->setEditable(editable);
        for (const auto& option : options) widget->addItem(option, option);
        const int index = widget->findData(QString::fromStdString(selected));
        if (index >= 0) widget->setCurrentIndex(index);
        else widget->setCurrentText(QString::fromStdString(selected));
        return widget;
    };

    // ---------------------------------------------------------------------
    // system/controlDict — time, execution and file-write controls only.
    // ---------------------------------------------------------------------
    auto* startFrom = makeNativeCombo(controlPage, QStringLiteral("controlDictStartFrom"),
        {QStringLiteral("firstTime"), QStringLiteral("startTime"), QStringLiteral("latestTime")}, setup.start_from);
    auto* startTime = makeDouble(controlPage, setup.start_time, 0.0, 1.0e12, 10);
    auto* stopAt = makeNativeCombo(controlPage, QStringLiteral("controlDictStopAt"),
        {QStringLiteral("endTime"), QStringLiteral("noWriteNow"), QStringLiteral("writeNow"), QStringLiteral("nextWrite")}, setup.stop_at);
    auto* endTime = makeDouble(controlPage, setup.end_time, 1.0e-9, 1.0e12, 10);
    auto* deltaT = makeDouble(controlPage, setup.delta_t, 1.0e-12, 1.0e6, 12);
    auto* writeControl = makeNativeCombo(controlPage, QStringLiteral("controlDictWriteControl"),
        {QStringLiteral("timeStep"), QStringLiteral("runTime"), QStringLiteral("adjustableRunTime"),
         QStringLiteral("cpuTime"), QStringLiteral("clockTime")}, setup.write_control);
    auto* writeInterval = makeDouble(controlPage, setup.write_interval_value, 1.0e-12, 1.0e12, 10);
    auto* purgeWrite = makeInteger(controlPage, setup.purge_write, 0, 1000000);
    auto* writeFormat = makeNativeCombo(controlPage, QStringLiteral("controlDictWriteFormat"),
        {QStringLiteral("ascii"), QStringLiteral("binary")}, setup.write_format);
    auto* writePrecision = makeInteger(controlPage, setup.write_precision, 1, 16);
    auto* writeCompression = new QCheckBox(QStringLiteral("writeCompression"), controlPage);
    writeCompression->setChecked(setup.write_compression);
    auto* timeFormat = makeNativeCombo(controlPage, QStringLiteral("controlDictTimeFormat"),
        {QStringLiteral("fixed"), QStringLiteral("scientific"), QStringLiteral("general")}, setup.time_format);
    auto* timePrecision = makeInteger(controlPage, setup.time_precision, 1, 16);
    auto* runTimeModifiable = new QCheckBox(QStringLiteral("runTimeModifiable"), controlPage);
    runTimeModifiable->setChecked(setup.run_time_modifiable);
    auto* adjustTimeStep = new QCheckBox(QStringLiteral("adjustTimeStep"), controlPage);
    adjustTimeStep->setChecked(setup.adjust_time_step);
    auto* maxCo = makeDouble(controlPage, setup.max_co, 1.0e-8, 1.0e6, 8);
    controlForm->addRow(QStringLiteral("startFrom"), startFrom);
    controlForm->addRow(QStringLiteral("startTime"), startTime);
    controlForm->addRow(QStringLiteral("stopAt"), stopAt);
    controlForm->addRow(QStringLiteral("endTime"), endTime);
    controlForm->addRow(QStringLiteral("deltaT"), deltaT);
    controlForm->addRow(QStringLiteral("writeControl"), writeControl);
    controlForm->addRow(QStringLiteral("writeInterval"), writeInterval);
    controlForm->addRow(QStringLiteral("purgeWrite"), purgeWrite);
    controlForm->addRow(QStringLiteral("writeFormat"), writeFormat);
    controlForm->addRow(QStringLiteral("writePrecision"), writePrecision);
    controlForm->addRow(writeCompression);
    controlForm->addRow(QStringLiteral("timeFormat"), timeFormat);
    controlForm->addRow(QStringLiteral("timePrecision"), timePrecision);
    controlForm->addRow(runTimeModifiable);
    controlForm->addRow(adjustTimeStep);
    controlForm->addRow(QStringLiteral("maxCo"), maxCo);
    auto* controlNote = new QLabel(QStringLiteral(
        "Native scope: system/controlDict. Simulation start/stop, deltaT, writeControl, writeInterval and runtime dictionary rereading are not fvSolution or fvSchemes settings."), controlPage);
    controlNote->setWordWrap(true);
    controlForm->addRow(controlNote);
    QObject::connect(adjustTimeStep, &QCheckBox::toggled, maxCo, &QWidget::setEnabled);
    maxCo->setEnabled(setup.adjust_time_step);

    // ---------------------------------------------------------------------
    // system/fvSchemes — discretisation only.
    // ---------------------------------------------------------------------
    auto* ddt = makeNativeCombo(schemesPage, QStringLiteral("projectDdtScheme"),
        {QStringLiteral("steadyState"), QStringLiteral("Euler"), QStringLiteral("backward"),
         QStringLiteral("CrankNicolson 0.9"), QStringLiteral("CrankNicolson 1"), QStringLiteral("localEuler")},
        setup.ddt_scheme, true);
    auto* d2dt2 = makeNativeCombo(schemesPage, QStringLiteral("projectD2dt2Scheme"),
        {QStringLiteral("Euler")}, setup.d2dt2_scheme, false);
    d2dt2->setToolTip(QStringLiteral("Foundation 14 currently supports Euler for d2dt2Schemes/default."));
    const auto makeProjectScheme = [schemesPage](const QString& objectName, const QString& current,
                                                  const QStringList& options) {
        auto* combo = new QComboBox(schemesPage);
        combo->setObjectName(objectName);
        combo->setEditable(true);
        combo->addItem(QStringLiteral("Use Foundation 14 generator default"), QString());
        for (const auto& option : options) combo->addItem(option, option);
        if (current.isEmpty()) combo->setCurrentIndex(0);
        else combo->setCurrentText(current);
        combo->setToolTip(QStringLiteral("Native fvSchemes entry. Advanced Foundation 14 scheme expressions can be typed directly."));
        return combo;
    };
    auto* gradientScheme = makeProjectScheme(QStringLiteral("projectGradientScheme"), QString::fromStdString(setup.gradient_scheme),
        {QStringLiteral("Gauss linear"), QStringLiteral("leastSquares"), QStringLiteral("cellLimited Gauss linear 1"), QStringLiteral("Gauss cubic")});
    auto* convectionScheme = makeProjectScheme(QStringLiteral("projectConvectionScheme"), QString::fromStdString(setup.convection_scheme),
        {QStringLiteral("bounded Gauss linearUpwind grad(U)"), QStringLiteral("Gauss linearUpwind grad(U)"), QStringLiteral("bounded Gauss upwind"), QStringLiteral("Gauss upwind"), QStringLiteral("Gauss LUST grad(U)"), QStringLiteral("bounded Gauss limitedLinearV 1")});
    auto* turbulenceConvectionScheme = makeProjectScheme(QStringLiteral("projectTurbulenceConvectionScheme"), QString::fromStdString(setup.turbulence_convection_scheme),
        {QStringLiteral("bounded Gauss limitedLinear 1"), QStringLiteral("Gauss limitedLinear 1"), QStringLiteral("bounded Gauss upwind"), QStringLiteral("Gauss upwind"), QStringLiteral("Gauss vanLeer")});
    auto* laplacianScheme = makeProjectScheme(QStringLiteral("projectLaplacianScheme"), QString::fromStdString(setup.laplacian_scheme),
        {QStringLiteral("Gauss linear corrected"), QStringLiteral("Gauss linear limited corrected 0.33"), QStringLiteral("Gauss linear limited corrected 0.5"), QStringLiteral("Gauss linear uncorrected"), QStringLiteral("Gauss linear orthogonal")});
    auto* interpolationScheme = makeProjectScheme(QStringLiteral("projectInterpolationScheme"), QString::fromStdString(setup.interpolation_scheme),
        {QStringLiteral("linear"), QStringLiteral("cubic"), QStringLiteral("harmonic"), QStringLiteral("midPoint"), QStringLiteral("skewCorrected")});
    auto* snGradScheme = makeProjectScheme(QStringLiteral("projectSnGradScheme"), QString::fromStdString(setup.surface_normal_gradient_scheme),
        {QStringLiteral("corrected"), QStringLiteral("limited corrected 0.33"), QStringLiteral("limited corrected 0.5"), QStringLiteral("orthogonal"), QStringLiteral("uncorrected")});
    auto* wallDistance = makeProjectScheme(QStringLiteral("projectWallDistanceMethod"), QString::fromStdString(setup.wall_distance_method),
        {QStringLiteral("meshWave"), QStringLiteral("Poisson"), QStringLiteral("advectionDiffusion")});
    schemesForm->addRow(QStringLiteral("ddtSchemes/default"), ddt);
    schemesForm->addRow(QStringLiteral("d2dt2Schemes/default"), d2dt2);
    schemesForm->addRow(QStringLiteral("gradSchemes/default"), gradientScheme);
    schemesForm->addRow(QStringLiteral("divSchemes/div(phi,U)"), convectionScheme);
    schemesForm->addRow(QStringLiteral("divSchemes/div(phi,k/epsilon/omega)"), turbulenceConvectionScheme);
    schemesForm->addRow(QStringLiteral("laplacianSchemes/default"), laplacianScheme);
    schemesForm->addRow(QStringLiteral("interpolationSchemes/default"), interpolationScheme);
    schemesForm->addRow(QStringLiteral("snGradSchemes/default"), snGradScheme);
    schemesForm->addRow(QStringLiteral("wallDist/method"), wallDistance);
    auto* schemeNote = new QLabel(QStringLiteral(
        "Native scope: system/fvSchemes. ddtSchemes controls the first time derivative; d2dt2Schemes currently supports only Euler in OpenFOAM Foundation 14. The remaining entries configure spatial finite-volume discretisation. Use Native OpenFOAM Case Files for advanced per-field entries or raw dictionary editing."), schemesPage);
    schemeNote->setWordWrap(true);
    schemesForm->addRow(schemeNote);
    // ---------------------------------------------------------------------
    // system/fvSolution — linear solvers, correctors and algorithm controls.
    // ---------------------------------------------------------------------
    auto* coupling = new QComboBox(solutionPage);
    coupling->setObjectName(QStringLiteral("projectPressureVelocityCoupling"));
    coupling->addItem(QStringLiteral("SIMPLE"), QStringLiteral("SIMPLE"));
    coupling->addItem(QStringLiteral("PISO-style (PIMPLE with one outer corrector)"), QStringLiteral("PISO"));
    coupling->addItem(QStringLiteral("PIMPLE"), QStringLiteral("PIMPLE"));
    const int savedCouplingIndex = coupling->findData(QString::fromStdString(setup.pressure_velocity_coupling));
    coupling->setCurrentIndex(savedCouplingIndex >= 0 ? savedCouplingIndex : 0);
    auto* nCorrectors = makeInteger(solutionPage, setup.n_correctors, 1, 100);
    auto* nOuterCorrectors = makeInteger(solutionPage, setup.n_outer_correctors, 1, 100);
    auto* nNonOrthogonal = makeInteger(solutionPage, setup.n_non_orthogonal_correctors, 0, 20);
    auto* pSolver = makeNativeCombo(solutionPage, QStringLiteral("fvSolutionPSolver"),
        {QStringLiteral("GAMG"), QStringLiteral("PCG"), QStringLiteral("PBiCGStab"), QStringLiteral("smoothSolver"), QStringLiteral("PBiCG")}, setup.p_solver, true);
    auto* pSmoother = makeNativeCombo(solutionPage, QStringLiteral("fvSolutionPSmoother"),
        {QStringLiteral("GaussSeidel"), QStringLiteral("symGaussSeidel"), QStringLiteral("DIC"), QStringLiteral("DILU"), QStringLiteral("FDIC")}, setup.p_smoother, true);
    auto* pTolerance = makeDouble(solutionPage, setup.p_tolerance, 1.0e-16, 1.0, 12);
    auto* pRelTol = makeDouble(solutionPage, setup.p_rel_tol, 0.0, 1.0, 8);
    auto* pMaxIter = makeInteger(solutionPage, setup.p_max_iter, 1, 10000000);
    auto* pFinalTolerance = makeDouble(solutionPage, setup.p_final_tolerance, 1.0e-16, 1.0, 12);
    auto* pFinalRelTol = makeDouble(solutionPage, setup.p_final_rel_tol, 0.0, 1.0, 8);
    auto* uSolver = makeNativeCombo(solutionPage, QStringLiteral("fvSolutionUSolver"),
        {QStringLiteral("smoothSolver"), QStringLiteral("PBiCGStab"), QStringLiteral("PBiCG"), QStringLiteral("PCG")}, setup.u_solver, true);
    auto* uSmoother = makeNativeCombo(solutionPage, QStringLiteral("fvSolutionUSmoother"),
        {QStringLiteral("symGaussSeidel"), QStringLiteral("GaussSeidel"), QStringLiteral("DIC"), QStringLiteral("DILU"), QStringLiteral("Jacobi")}, setup.u_smoother, true);
    auto* uTolerance = makeDouble(solutionPage, setup.u_tolerance, 1.0e-16, 1.0, 12);
    auto* uRelTol = makeDouble(solutionPage, setup.u_rel_tol, 0.0, 1.0, 8);
    auto* uMaxIter = makeInteger(solutionPage, setup.u_max_iter, 1, 10000000);
    auto* uFinalTolerance = makeDouble(solutionPage, setup.u_final_tolerance, 1.0e-16, 1.0, 12);
    auto* uFinalRelTol = makeDouble(solutionPage, setup.u_final_rel_tol, 0.0, 1.0, 8);
    auto* pResidual = makeDouble(solutionPage, setup.p_residual_control, 1.0e-12, 1.0, 10);
    auto* uResidual = makeDouble(solutionPage, setup.u_residual_control, 1.0e-12, 1.0, 10);
    auto* pRelaxation = makeDouble(solutionPage, setup.p_relaxation, 0.001, 1.0, 6);
    auto* uRelaxation = makeDouble(solutionPage, setup.u_relaxation, 0.001, 1.0, 6);
    solutionForm->addRow(QStringLiteral("SIMPLE / PIMPLE algorithm"), coupling);
    solutionForm->addRow(QStringLiteral("nCorrectors"), nCorrectors);
    solutionForm->addRow(QStringLiteral("nOuterCorrectors"), nOuterCorrectors);
    solutionForm->addRow(QStringLiteral("nNonOrthogonalCorrectors"), nNonOrthogonal);
    solutionForm->addRow(QStringLiteral("solvers/p/solver"), pSolver);
    solutionForm->addRow(QStringLiteral("solvers/p/smoother"), pSmoother);
    solutionForm->addRow(QStringLiteral("solvers/p/tolerance"), pTolerance);
    solutionForm->addRow(QStringLiteral("solvers/p/relTol"), pRelTol);
    solutionForm->addRow(QStringLiteral("solvers/p/maxIter"), pMaxIter);
    solutionForm->addRow(QStringLiteral("solvers/pFinal/tolerance"), pFinalTolerance);
    solutionForm->addRow(QStringLiteral("solvers/pFinal/relTol"), pFinalRelTol);
    solutionForm->addRow(QStringLiteral("solvers/U/solver"), uSolver);
    solutionForm->addRow(QStringLiteral("solvers/U/smoother"), uSmoother);
    solutionForm->addRow(QStringLiteral("solvers/U/tolerance"), uTolerance);
    solutionForm->addRow(QStringLiteral("solvers/U/relTol"), uRelTol);
    solutionForm->addRow(QStringLiteral("solvers/U/maxIter"), uMaxIter);
    solutionForm->addRow(QStringLiteral("solvers/UFinal/tolerance"), uFinalTolerance);
    solutionForm->addRow(QStringLiteral("solvers/UFinal/relTol"), uFinalRelTol);
    solutionForm->addRow(QStringLiteral("SIMPLE/residualControl/p"), pResidual);
    solutionForm->addRow(QStringLiteral("SIMPLE/residualControl/U"), uResidual);
    solutionForm->addRow(QStringLiteral("relaxationFactors/fields/p"), pRelaxation);
    solutionForm->addRow(QStringLiteral("relaxationFactors/equations/U"), uRelaxation);
    auto* solutionNote = new QLabel(QStringLiteral(
        "Native scope: system/fvSolution. This page owns linear solver settings, tolerance/relTol/maxIter, pFinal/UFinal, pressure-velocity algorithm controls, residualControl and relaxationFactors. Time controls and write scheduling exist only in system/controlDict."), solutionPage);
    solutionNote->setWordWrap(true);
    solutionForm->addRow(solutionNote);
    QObject::connect(coupling, qOverload<int>(&QComboBox::currentIndexChanged), &dialog,
        [coupling, nCorrectors, nOuterCorrectors]() {
            const bool transient = coupling->currentData().toString() != QStringLiteral("SIMPLE");
            nCorrectors->setEnabled(transient);
            nOuterCorrectors->setEnabled(transient && coupling->currentData().toString() == QStringLiteral("PIMPLE"));
            if (transient && coupling->currentData().toString() == QStringLiteral("PISO")) nOuterCorrectors->setValue(1);
        });
    QObject::connect(pSolver, &QComboBox::currentTextChanged, &dialog,
        [pSolver, pSmoother]() { pSmoother->setEnabled(pSolver->currentText().trimmed() == QStringLiteral("GAMG")); });
    QObject::connect(uSolver, &QComboBox::currentTextChanged, &dialog,
        [uSolver, uSmoother]() { uSmoother->setEnabled(uSolver->currentText().trimmed() == QStringLiteral("smoothSolver")); });
    pSmoother->setEnabled(setup.p_solver == "GAMG");
    uSmoother->setEnabled(setup.u_solver == "smoothSolver");
    const bool initialTransient = setup.time_mode == "transient";
    nCorrectors->setEnabled(initialTransient);
    nOuterCorrectors->setEnabled(initialTransient && setup.pressure_velocity_coupling == "PIMPLE");

    // ---------------------------------------------------------------------
    // Monitors — Workbench monitor configuration and controlDict/functions.
    // ---------------------------------------------------------------------
    auto* residuals = new QCheckBox(QStringLiteral("Residual and continuity histories from solver output"), monitorPage);
    residuals->setChecked(setup.residual_monitor);
    auto* forceCoeffs = new QCheckBox(QStringLiteral("Patch-integrated forces and Cd / Cl / Cm histories"), monitorPage);
    forceCoeffs->setChecked(setup.force_coefficients);
    auto* massBalance = new QCheckBox(QStringLiteral("Inlet/outlet mass-balance history"), monitorPage);
    massBalance->setChecked(setup.mass_balance);
    auto* flowRates = new QCheckBox(QStringLiteral("Boundary flow-rate histories"), monitorPage);
    flowRates->setChecked(setup.flow_rates);
    auto* pressureDrop = new QCheckBox(QStringLiteral("Inlet-to-outlet pressure-drop history"), monitorPage);
    pressureDrop->setChecked(setup.pressure_drop);
    auto* forcePatches = new QLineEdit(QString::fromStdString(setup.force_patches), monitorPage);
    forcePatches->setPlaceholderText(QStringLiteral("e.g. CYLLINDER"));
    auto* inletPatch = new QLineEdit(QString::fromStdString(setup.inlet_patch), monitorPage);
    auto* outletPatch = new QLineEdit(QString::fromStdString(setup.outlet_patch), monitorPage);
    QStringList flowFieldOptions = {QStringLiteral("phi"), QStringLiteral("U"), QStringLiteral("rhoPhi")};
    for (const QString& phaseName : eulerianPhaseNames)
        flowFieldOptions.push_back(QStringLiteral("alphaRhoPhi.%1").arg(phaseName));
    std::string flowFieldDefault = setup.flow_field;
    if (eulerianProject && !eulerianPhaseNames.isEmpty()
        && !flowFieldOptions.contains(QString::fromStdString(flowFieldDefault)))
        flowFieldDefault = QStringLiteral("alphaRhoPhi.%1").arg(eulerianPhaseNames.front()).toStdString();
    auto* flowField = makeNativeCombo(monitorPage, QStringLiteral("monitorFlowField"),
        flowFieldOptions, flowFieldDefault);
    const bool multiphaseProject = eulerianProject || vofProject;
    const std::string pressureFieldDefault = multiphaseProject ? "p_rgh" : setup.pressure_field;
    auto* pressureField = makeNativeCombo(monitorPage, QStringLiteral("monitorPressureField"),
        {QStringLiteral("p"), QStringLiteral("p_rgh")}, pressureFieldDefault);
    if (multiphaseProject) {
        pressureField->setCurrentText(QStringLiteral("p_rgh"));
        pressureField->setEnabled(false);
        pressureField->setToolTip(QStringLiteral("Foundation 14 incompressibleVoF and multiphaseEuler use p_rgh. The field dimensions are solver-specific."));
        forceCoeffs->setToolTip(QStringLiteral("Enables Foundation 14 forces and forceCoeffs function objects. VOF is phase-filtered through alpha.<phase>; Eulerian uses phase-specific U.<phase>/rho.<phase> fields and the selected alpha.<phase>. Select the hull wall patches."));
        forcePatches->setEnabled(true);
        forcePatches->setToolTip(QStringLiteral("Space-separated hull patch names used by forces and forceCoeffs. Use the hull/wetted-surface patch, not inlet/outlet or the full fluid domain."));
    }
    auto* rho = makeDouble(monitorPage, setup.reference_density, 1.0e-12, 1.0e12, 8);
    auto* uInf = makeDouble(monitorPage, setup.reference_velocity, 1.0e-12, 1.0e12, 8);
    auto* lRef = makeDouble(monitorPage, setup.reference_length, 1.0e-12, 1.0e12, 8);
    auto* aRef = makeDouble(monitorPage, setup.reference_area, 1.0e-12, 1.0e12, 8);
    auto* dragDir = new QLineEdit(QString::fromStdString(setup.drag_direction), monitorPage);
    auto* liftDir = new QLineEdit(QString::fromStdString(setup.lift_direction), monitorPage);
    auto* pitchAxis = new QLineEdit(QString::fromStdString(setup.pitch_axis), monitorPage);
    auto* centre = new QLineEdit(QString::fromStdString(setup.centre_of_rotation), monitorPage);
    monitorForm->addRow(residuals);
    monitorForm->addRow(forceCoeffs);
    monitorForm->addRow(QStringLiteral("forces/patches"), forcePatches);
    monitorForm->addRow(QStringLiteral("forceCoeffs/rhoInf"), rho);
    monitorForm->addRow(QStringLiteral("forceCoeffs/magUInf"), uInf);
    monitorForm->addRow(QStringLiteral("forceCoeffs/lRef"), lRef);
    monitorForm->addRow(QStringLiteral("forceCoeffs/Aref"), aRef);
    monitorForm->addRow(QStringLiteral("forceCoeffs/dragDir"), dragDir);
    monitorForm->addRow(QStringLiteral("forceCoeffs/liftDir"), liftDir);
    monitorForm->addRow(QStringLiteral("forceCoeffs/pitchAxis"), pitchAxis);
    monitorForm->addRow(QStringLiteral("forceCoeffs/CofR"), centre);
    monitorForm->addRow(massBalance);
    monitorForm->addRow(QStringLiteral("inlet patch"), inletPatch);
    monitorForm->addRow(QStringLiteral("outlet patch"), outletPatch);
    monitorForm->addRow(QStringLiteral("phase flux / flux field"), flowField);
    monitorForm->addRow(flowRates);
    monitorForm->addRow(QStringLiteral("pressure field"), pressureField);
    monitorForm->addRow(pressureDrop);
    auto* customFunctionObjects = new QPlainTextEdit(monitorPage);
    customFunctionObjects->setObjectName(QStringLiteral("projectUserFunctionObjects"));
    customFunctionObjects->setPlaceholderText(QStringLiteral(
        "customMonitor\n{\n    type surfaceFieldValue;\n    libs (\"libfieldFunctionObjects.so\");\n    writeControl writeTime;\n    patch CYLLINDER;\n    operation areaAverage;\n    fields (p);\n}"));
    customFunctionObjects->setPlainText(QString::fromStdString(setup.custom_function_objects));
    customFunctionObjects->setMinimumHeight(180);
    monitorForm->addRow(QStringLiteral("controlDict/functions — native entries (without functions { })"), customFunctionObjects);
    auto* monitorNote = new QLabel(QStringLiteral(
        "Function objects are native entries in system/controlDict under functions { }. This Monitoring page manages Workbench monitors and custom function entries. Optional include fragments may also be created under system/functions/ and included from controlDict; that directory is user-managed, not a required OpenFOAM case directory."), monitorPage);
    monitorNote->setWordWrap(true);
    monitorForm->addRow(monitorNote);

    // ---------------------------------------------------------------------
    // system/decomposeParDict — parallel domain decomposition only.
    // ---------------------------------------------------------------------
    auto* parallelEnabled = new QCheckBox(QStringLiteral("Enable parallel processing / generate system/decomposeParDict"), parallelPage);
    parallelEnabled->setObjectName(QStringLiteral("parallelProcessingEnabled"));
    parallelEnabled->setChecked(setup.parallel_processing_enabled);
    auto* decomposeDictionary = new QPlainTextEdit(parallelPage);
    decomposeDictionary->setObjectName(QStringLiteral("projectDecomposeParDict"));
    decomposeDictionary->setPlainText(QString::fromStdString(setup.decompose_par_dictionary));
    decomposeDictionary->setMinimumHeight(220);
    decomposeDictionary->setPlaceholderText(QStringLiteral(
        "numberOfSubdomains 4;\nmethod scotch;\n\n// Add native Foundation 14 decomposition entries here"));
    auto* parallelNote = new QLabel(QStringLiteral(
        "Native scope: system/decomposeParDict. This dictionary controls only domain decomposition. It is independent of fvSolution correctors and controlDict time/write controls. When enabled, the exact balanced dictionary text is written into the generated case. The Run Calculation parallel workflow will use this file to prepare processor directories."), parallelPage);
    parallelNote->setWordWrap(true);
    parallelForm->addRow(parallelEnabled);
    parallelForm->addRow(QStringLiteral("system/decomposeParDict — native dictionary"), decomposeDictionary);
    parallelForm->addRow(parallelNote);
    QObject::connect(parallelEnabled, &QCheckBox::toggled, decomposeDictionary, &QWidget::setEnabled);
    decomposeDictionary->setEnabled(setup.parallel_processing_enabled);

    root->addWidget(tabs, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    auto* applyButton = buttons->addButton(QStringLiteral("Apply"), QDialogButtonBox::ApplyRole);
    root->addWidget(buttons);

    // Project dictionary settings are persisted independently of the generated case.
    const auto commitSetup = [this, &setup, initialTab, startFrom, startTime, stopAt, endTime, deltaT,
        writeControl, writeInterval, purgeWrite, writeFormat, writePrecision, writeCompression, timeFormat,
        timePrecision, runTimeModifiable, adjustTimeStep, maxCo, ddt, d2dt2, gradientScheme,
        convectionScheme, turbulenceConvectionScheme, laplacianScheme, interpolationScheme, snGradScheme,
        wallDistance, coupling, nCorrectors, nOuterCorrectors, nNonOrthogonal, pSolver, pSmoother,
        pTolerance, pRelTol, pMaxIter, pFinalTolerance, pFinalRelTol, uSolver, uSmoother, uTolerance,
        uRelTol, uMaxIter, uFinalTolerance, uFinalRelTol, pResidual, uResidual, pRelaxation, uRelaxation,
        residuals, forceCoeffs, massBalance, flowRates, pressureDrop, forcePatches, inletPatch, outletPatch,
        flowField, pressureField, rho, uInf, lRef, aRef, dragDir, liftDir, pitchAxis, centre, customFunctionObjects,
        parallelEnabled, decomposeDictionary]() -> bool {
        const bool allPages = initialTab < 0;
        const bool saveControl = allPages || initialTab == 0;
        const bool saveSchemes = allPages || initialTab == 1;
        const bool saveSolution = allPages || initialTab == 2;
        const bool saveMonitors = allPages || initialTab == 3;
        const bool saveParallel = allPages || initialTab == 4;
        if (saveControl) {
            setup.start_from = startFrom->currentText().trimmed().toStdString();
            setup.start_time = startTime->value();
            setup.stop_at = stopAt->currentText().trimmed().toStdString();
            setup.end_time = endTime->value();
            setup.delta_t = deltaT->value();
            setup.write_control = writeControl->currentText().trimmed().toStdString();
            setup.write_interval_value = writeInterval->value();
            setup.write_interval = static_cast<unsigned>(std::max(1.0, std::round(writeInterval->value())));
            setup.purge_write = static_cast<unsigned>(purgeWrite->value());
            setup.write_format = writeFormat->currentText().trimmed().toStdString();
            setup.write_precision = static_cast<unsigned>(writePrecision->value());
            setup.write_compression = writeCompression->isChecked();
            setup.time_format = timeFormat->currentText().trimmed().toStdString();
            setup.time_precision = static_cast<unsigned>(timePrecision->value());
            setup.run_time_modifiable = runTimeModifiable->isChecked();
            setup.adjust_time_step = adjustTimeStep->isChecked();
            setup.max_co = maxCo->value();
        }
        if (saveSchemes) {
            setup.ddt_scheme = ddt->currentText().trimmed().toStdString();
            setup.d2dt2_scheme = d2dt2->currentText().trimmed().toStdString();
            // The native ddtSchemes/default entry determines whether the saved
            // project describes a steady-state or transient time formulation.
            setup.time_mode = (setup.ddt_scheme == "steadyState" || setup.ddt_scheme == "localEuler")
                ? "steady" : "transient";
            const auto selectedScheme = [](QComboBox* combo) {
                return combo->currentIndex() == 0 && combo->currentData().toString().isEmpty()
                    ? std::string{} : combo->currentText().trimmed().toStdString();
            };
            setup.gradient_scheme = selectedScheme(gradientScheme);
            setup.convection_scheme = selectedScheme(convectionScheme);
            setup.turbulence_convection_scheme = selectedScheme(turbulenceConvectionScheme);
            setup.laplacian_scheme = selectedScheme(laplacianScheme);
            setup.interpolation_scheme = selectedScheme(interpolationScheme);
            setup.surface_normal_gradient_scheme = selectedScheme(snGradScheme);
            setup.wall_distance_method = selectedScheme(wallDistance);
        }
        if (saveSolution) {
            setup.pressure_velocity_coupling = coupling->currentData().toString().toStdString();
            setup.n_correctors = static_cast<unsigned>(nCorrectors->value());
            setup.n_outer_correctors = static_cast<unsigned>(nOuterCorrectors->value());
            setup.n_non_orthogonal_correctors = static_cast<unsigned>(nNonOrthogonal->value());
            setup.p_solver = pSolver->currentText().trimmed().toStdString();
            setup.p_smoother = pSmoother->currentText().trimmed().toStdString();
            setup.p_tolerance = pTolerance->value();
            setup.p_rel_tol = pRelTol->value();
            setup.p_max_iter = static_cast<unsigned>(pMaxIter->value());
            setup.p_final_tolerance = pFinalTolerance->value();
            setup.p_final_rel_tol = pFinalRelTol->value();
            setup.u_solver = uSolver->currentText().trimmed().toStdString();
            setup.u_smoother = uSmoother->currentText().trimmed().toStdString();
            setup.u_tolerance = uTolerance->value();
            setup.u_rel_tol = uRelTol->value();
            setup.u_max_iter = static_cast<unsigned>(uMaxIter->value());
            setup.u_final_tolerance = uFinalTolerance->value();
            setup.u_final_rel_tol = uFinalRelTol->value();
            setup.p_residual_control = pResidual->value();
            setup.u_residual_control = uResidual->value();
            setup.p_relaxation = pRelaxation->value();
            setup.u_relaxation = uRelaxation->value();
        }
        if (saveMonitors) {
            setup.residual_monitor = residuals->isChecked();
            setup.force_coefficients = forceCoeffs->isChecked();
            setup.mass_balance = massBalance->isChecked();
            setup.flow_rates = flowRates->isChecked();
            setup.pressure_drop = pressureDrop->isChecked();
            setup.force_patches = forcePatches->text().simplified().toStdString();
            setup.inlet_patch = inletPatch->text().trimmed().toStdString();
            setup.outlet_patch = outletPatch->text().trimmed().toStdString();
            setup.flow_field = flowField->currentText().trimmed().toStdString();
            setup.pressure_field = pressureField->currentText().trimmed().toStdString();
            setup.reference_density = rho->value();
            setup.reference_velocity = uInf->value();
            setup.reference_length = lRef->value();
            setup.reference_area = aRef->value();
            setup.drag_direction = dragDir->text().simplified().toStdString();
            setup.lift_direction = liftDir->text().simplified().toStdString();
            setup.pitch_axis = pitchAxis->text().simplified().toStdString();
            setup.centre_of_rotation = centre->text().simplified().toStdString();
            setup.custom_function_objects = customFunctionObjects->toPlainText().toStdString();
        }
        if (saveParallel) {
            setup.parallel_processing_enabled = parallelEnabled->isChecked();
            setup.decompose_par_dictionary = decomposeDictionary->toPlainText().toStdString();
        }

        const auto issues = cfdworkbench::core::validateProjectSimulationSetup(setup);
        if (!issues.empty()) {
            QString details;
            for (const auto& issue : issues) details += QString::fromUtf8(issue.c_str()) + QLatin1Char('\n');
            QMessageBox::warning(this, QStringLiteral("Invalid OpenFOAM Dictionary Setup"), details.trimmed());
            return false;
        }
        try {
            m_activeProject->metadata.simulation_setup = cfdworkbench::core::serializeProjectSimulationSetup(setup);
            m_activeProject->dirty = true;
            saveProject();
            appendConsoleMessage(QStringLiteral("Saved pre-generation project OpenFOAM settings: %1%2%3%4%5. These values are applied when a new case is generated; existing native case files are not modified.")
                .arg(saveControl ? QStringLiteral("controlDict ") : QString())
                .arg(saveSchemes ? QStringLiteral("fvSchemes ") : QString())
                .arg(saveSolution ? QStringLiteral("fvSolution ") : QString())
                .arg(saveMonitors ? QStringLiteral("Monitors/controlDict-functions ") : QString())
                .arg(saveParallel ? QStringLiteral("decomposeParDict") : QString()));
            updateMonitoringWidgets();
            return true;
        } catch (const std::exception& error) {
            QMessageBox::critical(this, QStringLiteral("OpenFOAM Dictionary Setup"), QString::fromUtf8(error.what()));
            return false;
        }
    };
    QObject::connect(applyButton, &QPushButton::clicked, &dialog, [commitSetup]() { (void)commitSetup(); });
    QObject::connect(buttons->button(QDialogButtonBox::Save), &QPushButton::clicked, &dialog,
        [&dialog, commitSetup]() { if (commitSetup()) dialog.accept(); });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    (void)dialog.exec();
}


void MainWindow::configureSolutionControls()
{
    if (m_openFoamPanel != nullptr && m_openFoamPanel->solverRunning()) {
        QMessageBox::warning(this, QStringLiteral("OpenFOAM Case Is Running"),
            QStringLiteral("Stop the active solver before editing fvSolution."));
        return;
    }
    if (!m_activeProject) {
        QMessageBox::information(this, QStringLiteral("fvSolution"),
            QStringLiteral("Create or open a CFD Workbench project first."));
        return;
    }
    QString selected;
    const auto hasSolutionFiles = [](const QString& directory) {
        return QFileInfo::exists(QDir(directory).filePath(QStringLiteral("system/fvSolution")))
            && QFileInfo::exists(QDir(directory).filePath(QStringLiteral("system/fvSchemes")));
    };
    if (isGeneratedOpenFoamCaseRoot(m_physicsConfigurationCase) && hasSolutionFiles(m_physicsConfigurationCase)) {
        selected = m_physicsConfigurationCase;
    } else {
        const QString projectDir = pathString(m_activeProject->directory);
        const QStringList candidates = {
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D_VOF")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D_Eulerian")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_VOF")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_Eulerian")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_3D")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14")),
            QDir(projectDir).filePath(QStringLiteral("case"))
        };
        for (const QString& candidate : candidates) {
            if (isGeneratedOpenFoamCaseRoot(candidate) && hasSolutionFiles(candidate)) { selected = candidate; break; }
        }
    }
    if (selected.isEmpty()) {
        configureProjectSimulationSetup(2);
        return;
    }
    if (selected.isEmpty()) return;
    if (!hasSolutionFiles(selected)) {
        QMessageBox::warning(this, QStringLiteral("fvSolution"),
            QStringLiteral("The selected directory must contain system/fvSolution and system/fvSchemes."));
        return;
    }
    SolutionControlsDialog dialog(fileSystemPath(selected), this);
    if (dialog.exec() == QDialog::Accepted) {
        m_physicsConfigurationCase = selected;
        appendConsoleMessage(QStringLiteral("Updated the active SIMPLE/PIMPLE solution controls in %1. A backup was saved under .cfdworkbench/backups.").arg(selected));
        statusBar()->showMessage(QStringLiteral("Solution controls saved"), 5000);
        refreshTreePresentation();
    }
}

void MainWindow::configureRunTimeControls()
{
    if (m_openFoamPanel != nullptr && m_openFoamPanel->solverRunning()) {
        QMessageBox::warning(this, QStringLiteral("OpenFOAM Case Is Running"),
            QStringLiteral("Stop the active solver before editing controlDict."));
        return;
    }
    if (!m_activeProject) {
        QMessageBox::information(this, QStringLiteral("controlDict"),
            QStringLiteral("Create or open a CFD Workbench project first."));
        return;
    }
    QString selected;
    const auto hasControlDict = [](const QString& directory) {
        return QFileInfo::exists(QDir(directory).filePath(QStringLiteral("system/controlDict")));
    };
    if (isGeneratedOpenFoamCaseRoot(m_physicsConfigurationCase) && hasControlDict(m_physicsConfigurationCase)) {
        selected = m_physicsConfigurationCase;
    } else {
        const QString projectDir = pathString(m_activeProject->directory);
        const QStringList candidates = {
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D_VOF")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D_Eulerian")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_VOF")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_Eulerian")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_3D")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14")),
            QDir(projectDir).filePath(QStringLiteral("case"))
        };
        for (const QString& candidate : candidates) {
            if (isGeneratedOpenFoamCaseRoot(candidate) && hasControlDict(candidate)) { selected = candidate; break; }
        }
    }
    if (selected.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("controlDict"),
            QStringLiteral("No OpenFOAM case has been generated yet. Configure the project-level time controls now; Generate OpenFOAM Case will write system/controlDict later."));
        configureProjectSimulationSetup(0);
        return;
    }
    if (!hasControlDict(selected)) {
        QMessageBox::warning(this, QStringLiteral("controlDict"),
            QStringLiteral("The selected directory does not contain system/controlDict."));
        return;
    }
    ControlDictDialog dialog(fileSystemPath(selected), this);
    if (dialog.exec() == QDialog::Accepted) {
        m_physicsConfigurationCase = selected;
        appendConsoleMessage(QStringLiteral("Updated system/controlDict in %1. A timestamped backup was saved under .cfdworkbench/backups.").arg(selected));
        statusBar()->showMessage(QStringLiteral("controlDict saved"), 5000);
        refreshTreePresentation();
    }
}

void MainWindow::openNativeOpenFoamCaseBrowser(const QString& initialRelativeDirectory)
{
    if (!m_activeProject) {
        QMessageBox::information(this, QStringLiteral("Native OpenFOAM Case Files"),
            QStringLiteral("Create or open a CFD Workbench project first."));
        return;
    }
    QString selected = m_physicsConfigurationCase;
    const auto isCase = [](const QString& directory) {
        return QFileInfo::exists(QDir(directory).filePath(QStringLiteral("system/controlDict")))
            || QFileInfo::exists(QDir(directory).filePath(QStringLiteral("constant/polyMesh/boundary")))
            || QFileInfo::exists(QDir(directory).filePath(QStringLiteral(".cfdworkbench-scaffold")));
    };
    if (selected.isEmpty() || !isCase(selected)) {
        const QString projectDir = pathString(m_activeProject->directory);
        const QStringList candidates = {
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D_VOF")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D_Eulerian")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_VOF")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_Eulerian")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_3D")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14")),
            QDir(projectDir).filePath(QStringLiteral("case"))
        };
        for (const QString& candidate : candidates) {
            if (isCase(candidate)) { selected = candidate; break; }
        }
    }
    if (selected.isEmpty() || !isCase(selected)) {
        QMessageBox::information(this, QStringLiteral("Native OpenFOAM Case Files"),
            QStringLiteral("Generate an OpenFOAM case first. The native file browser edits the complete existing case tree; project-level graphical Solution editors remain available before case generation."));
        return;
    }
    // `system/functions/` is the optional native include-file directory used
    // by experienced users who prefer `#include` fragments. OpenFOAM function
    // objects themselves remain under `functions {}` in controlDict. Create the
    // optional directory on demand for cases generated by older Workbench builds.
    if (initialRelativeDirectory == QStringLiteral("system/functions")) {
        std::error_code directoryError;
        std::filesystem::create_directories(fileSystemPath(selected) / "system" / "functions", directoryError);
        if (directoryError) {
            QMessageBox::warning(this, QStringLiteral("Function Include Directory"),
                QStringLiteral("Could not create system/functions in the selected case: %1")
                    .arg(QString::fromStdString(directoryError.message())));
            return;
        }
    }
    OpenFoamCaseBrowserDialog browser(fileSystemPath(selected), this, initialRelativeDirectory);
    if (browser.exec() == QDialog::Accepted) {
        m_physicsConfigurationCase = selected;
        appendConsoleMessage(QStringLiteral("Closed native OpenFOAM case-file browser for %1.").arg(selected));
        refreshTreePresentation();
    }
}

void MainWindow::openNativeOpenFoamDictionary(const QString& relativeDictionaryPath)
{
    if (!m_activeProject) {
        QMessageBox::information(this, QStringLiteral("OpenFOAM Dictionary"),
            QStringLiteral("Create or open a CFD Workbench project first."));
        return;
    }
    const QString projectDir = pathString(m_activeProject->directory);
    QString selected = m_physicsConfigurationCase;
    const auto isCase = [](const QString& directory) {
        return QFileInfo::exists(QDir(directory).filePath(QStringLiteral("system/controlDict")))
            || QFileInfo::exists(QDir(directory).filePath(QStringLiteral("constant/polyMesh/boundary")))
            || QFileInfo::exists(QDir(directory).filePath(QStringLiteral(".cfdworkbench-scaffold")));
    };
    if (selected.isEmpty() || !isCase(selected)) {
        const QStringList candidates = {
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D_VOF")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D_Eulerian")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_VOF")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_Eulerian")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_2D")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14_3D")),
            QDir(projectDir).filePath(QStringLiteral("case/OpenFOAM14")),
            QDir(projectDir).filePath(QStringLiteral("case"))
        };
        for (const QString& candidate : candidates) {
            if (isCase(candidate)) { selected = candidate; break; }
        }
    }
    if (selected.isEmpty() || !isCase(selected)) {
        QMessageBox::information(this, QStringLiteral("Native OpenFOAM Dictionary"),
            QStringLiteral("A native OpenFOAM dictionary can be edited after a case exists. No case is required to configure the project: use the project-level Physics and Solution editors, then Generate OpenFOAM Case."));
        return;
    }
    const std::filesystem::path relativePath = fileSystemPath(relativeDictionaryPath);
    OpenFoamDictionaryDialog dialog(fileSystemPath(selected), relativePath, this);
    if (dialog.exec() == QDialog::Accepted) {
        m_physicsConfigurationCase = selected;
        appendConsoleMessage(QStringLiteral("Updated native OpenFOAM dictionary %1 in %2.")
            .arg(relativeDictionaryPath, selected));
        statusBar()->showMessage(QStringLiteral("Saved %1").arg(relativeDictionaryPath), 5000);
        refreshTreePresentation();
    }
}

void MainWindow::showPostProcessing()
{
    if (m_postProcessingWidget != nullptr) {
        QString caseDirectory = m_monitoringCaseDirectory;
        if (caseDirectory.isEmpty()) caseDirectory = m_physicsConfigurationCase;
        if (caseDirectory.isEmpty() && m_activeProject.has_value()) {
            const QString projectDirectory = pathString(m_activeProject->directory);
            const QStringList preferredCases = {
                QDir(projectDirectory).filePath(QStringLiteral("case/OpenFOAM14_2D_VOF")),
                QDir(projectDirectory).filePath(QStringLiteral("case/OpenFOAM14_2D_Eulerian")),
                QDir(projectDirectory).filePath(QStringLiteral("case/OpenFOAM14_VOF")),
                QDir(projectDirectory).filePath(QStringLiteral("case/OpenFOAM14_Eulerian")),
                QDir(projectDirectory).filePath(QStringLiteral("case/OpenFOAM14_2D")),
                QDir(projectDirectory).filePath(QStringLiteral("case/OpenFOAM14_3D")),
                QDir(projectDirectory).filePath(QStringLiteral("case/OpenFOAM14"))};
            for (const QString& candidate : preferredCases) {
                if (QFileInfo(QDir(candidate).filePath(QStringLiteral("system/controlDict"))).isFile()) {
                    caseDirectory = candidate;
                    break;
                }
            }
        }
        m_postProcessingWidget->setInitialCaseDirectory(caseDirectory);
    }
    setWorkspaceTab(QStringLiteral("dataReports"));
}

void MainWindow::runSimulation()
{
    if (!m_activeProject || m_openFoamPanel == nullptr) {
        QMessageBox::information(this, QStringLiteral("Run Simulation"),
            QStringLiteral("Create or open a project and detect the OpenFOAM Foundation 14 backend first."));
        return;
    }

    QString activeCase = m_physicsConfigurationCase;
    if (activeCase.isEmpty() && m_activeProject) {
        for (const auto* reference : {&m_activeProject->metadata.physics_case,
                                      &m_activeProject->metadata.active_case,
                                      &m_activeProject->metadata.mesh_workspace}) {
            if (reference->empty()) continue;
            try { activeCase = pathString(cfdworkbench::core::resolveWorkspaceAssetReference(m_activeProject->directory, *reference)); }
            catch (...) { }
            if (!activeCase.isEmpty()) break;
        }
    }
    const bool hasActiveCase = !activeCase.isEmpty()
        && QFileInfo(QDir(activeCase).filePath(QStringLiteral("system/controlDict"))).isFile();
    const QString caseDirectory = hasActiveCase ? activeCase : QFileDialog::getExistingDirectory(
        this, QStringLiteral("Select OpenFOAM Case to Run"),
        !activeCase.isEmpty() ? activeCase : pathString(m_activeProject->directory / "case" / "OpenFOAM14"));
    if (caseDirectory.isEmpty()) return;
    m_physicsConfigurationCase = caseDirectory;
    appendConsoleMessage(QStringLiteral("Run Simulation will use active case: %1").arg(caseDirectory));

    QMessageBox modeDialog(QMessageBox::Question, QStringLiteral("Solver Start Mode"),
        QStringLiteral("Choose how foamRun should select the starting time. The case files will not be rewritten."),
        QMessageBox::Cancel, this);
    auto* configuredButton = modeDialog.addButton(QStringLiteral("Use controlDict"), QMessageBox::AcceptRole);
    auto* latestButton = modeDialog.addButton(QStringLiteral("Resume from latest time"), QMessageBox::ActionRole);
    modeDialog.exec();
    cfdworkbench::openfoam::SolverStartMode mode;
    if (modeDialog.clickedButton() == configuredButton)
        mode = cfdworkbench::openfoam::SolverStartMode::RespectControlDict;
    else if (modeDialog.clickedButton() == latestButton)
        mode = cfdworkbench::openfoam::SolverStartMode::LatestTime;
    else return;

    const QDir caseRoot(caseDirectory);
    const QString polyMeshDirectory = caseRoot.filePath(QStringLiteral("constant/polyMesh"));
    const QStringList requiredPolyMeshFiles = {QStringLiteral("points"), QStringLiteral("faces"),
        QStringLiteral("owner"), QStringLiteral("neighbour"), QStringLiteral("boundary")};
    bool completePolyMesh = QFileInfo(polyMeshDirectory).isDir();
    for (const QString& fileName : requiredPolyMeshFiles) {
        const QFileInfo info(QDir(polyMeshDirectory).filePath(fileName));
        completePolyMesh = completePolyMesh && info.isFile() && info.size() > 0;
    }
    const bool isManualScaffold = QFileInfo(caseRoot.filePath(QStringLiteral(".cfdworkbench-scaffold"))).isFile();
    if (isManualScaffold && completePolyMesh) {
        QFile controlFile(caseRoot.filePath(QStringLiteral("system/controlDict")));
        if (controlFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString controlText = QString::fromUtf8(controlFile.readAll());
            if (controlText.contains(QRegularExpression(QStringLiteral("\\bapplication\\s+blockMesh\\s*;")))) {
                QMessageBox::warning(this, QStringLiteral("Manual Case Still in Mesh-Preparation Mode"),
                    QStringLiteral("The scaffold controlDict is still configured for blockMesh. Before running a CFD solver, edit system/controlDict to use application foamRun and set the Foundation 14 solver module, then complete the solver-specific 0/, constant/ and system/ dictionaries. No solver was launched."));
                return;
            }
        }
    }
    if (isManualScaffold && !completePolyMesh) {
        QMessageBox::warning(this, QStringLiteral("Manual Case Is Not Ready to Run"),
            QStringLiteral("This case is a blank manual scaffold. Complete system/blockMeshDict and run Mesh → Run blockMesh first, then run Check Mesh. Next create the solver-specific 0/ fields, constant/ physical-model dictionaries, system/fvSchemes and system/fvSolution, and change system/controlDict from the mesh-preparation setting to foamRun with your selected Foundation 14 solver. No solver was launched."));
        return;
    }
    const bool generatedM5Case = (QFileInfo(caseRoot.filePath(QStringLiteral(".cfdworkbench-generated"))).isFile()
        || QFileInfo(caseRoot.filePath(QStringLiteral(".cfdworkbench-vof-generated"))).isFile()
        || QFileInfo(caseRoot.filePath(QStringLiteral(".cfdworkbench-eulerian-generated"))).isFile())
        && QFileInfo(caseRoot.filePath(QStringLiteral("constant/geometry/source.msh"))).isFile()
        && QFileInfo(caseRoot.filePath(QStringLiteral("system/cfdw-convert-gmsh-to-foam.sh"))).isFile()
        && QFileInfo(caseRoot.filePath(QStringLiteral("system/cfdw-model.properties"))).isFile();

    if (!completePolyMesh) {
        if (!generatedM5Case) {
            QMessageBox::warning(this, QStringLiteral("OpenFOAM Mesh Not Converted"),
                QStringLiteral("The selected case has no complete constant/polyMesh. Use Mesh → Convert Gmsh → OpenFOAM polyMesh, then run Check Mesh. A solver cannot run against the source MSH file alone."));
            return;
        }
        if (m_openFoamPanel->solverRunning()) {
            QMessageBox::warning(this, QStringLiteral("OpenFOAM Busy"),
                QStringLiteral("Another OpenFOAM operation is running. Wait for it to finish before converting the mesh."));
            return;
        }
        m_pendingSolverRunCase = caseDirectory;
        m_pendingSolverRunMode = mode;
        m_physicsConfigurationCase = caseDirectory;
        auto* dock = findChild<QDockWidget*>(QStringLiteral("dockOpenFoamIntegration"));
        if (dock != nullptr) { dock->show(); dock->raise(); }
        appendConsoleMessage(QStringLiteral("Run Simulation requested a generated M5 case whose constant/polyMesh is not yet present. Automatically starting the case's staged Gmsh-to-OpenFOAM conversion and checkMesh before solver launch."));
        m_openFoamPanel->convertGmshMesh(QString(), caseDirectory, true);
        statusBar()->showMessage(QStringLiteral("Preparing OpenFOAM polyMesh and validating it before solver start…"), 9000);
        return;
    }

    startSimulationForCase(caseDirectory, mode);
}

void MainWindow::startSimulationForCase(const QString& caseDirectory,
                                        cfdworkbench::openfoam::SolverStartMode mode)
{
    if (!m_activeProject || m_openFoamPanel == nullptr) return;
    if (m_solverOutput != nullptr) {
        m_solverOutput->clear();
        m_solverOutput->appendPlainText(QStringLiteral("CFD Workbench — starting OpenFOAM Foundation 14 foamRun"));
    }
    m_solverLogMonitor.reset();
    m_postProcessingMonitoring = {};
    m_postProcessingDataset = {};
    m_monitoringCaseDirectory.clear();
    ++m_liveResultsDiscoveryGeneration;
    m_liveResultsDiscoveryPending = false;
    m_finalLiveResultsDiscovery = false;
    ++m_monitoringGeneration;
    m_finalPostProcessingScanPending = false;
    if (m_monitoringTimer != nullptr) m_monitoringTimer->stop();
    if (m_liveResultsDiscoveryTimer != nullptr) m_liveResultsDiscoveryTimer->stop();
    updateMonitoringWidgets();
    if (m_openFoamPanel->runCase(caseDirectory, mode)) {
        m_physicsConfigurationCase = caseDirectory;
        m_pendingSolverRunCase.clear();
        try {
            const auto activeReference = cfdworkbench::core::makeWorkspaceAssetReference(
                m_activeProject->directory, fileSystemPath(caseDirectory));
            m_activeProject->metadata.active_case = activeReference;
            m_activeProject->metadata.physics_case = activeReference;
            markProjectWorkspaceDirty();
        } catch (const std::exception&) {
            m_activeProject->metadata.active_case.clear();
            markProjectWorkspaceDirty();
            appendConsoleMessage(QStringLiteral("Selected run case is outside the project directory; only its current session path is retained."));
        }
        m_monitoringCaseDirectory = caseDirectory;
        if (m_resultsViewport != nullptr) {
            m_resultsViewport->clearOpenFoamCase();
            if (ResultsViewport::vtkVisualizationAvailable()) {
                // Do not scan the case or load a first frame on the GUI thread.
                // The discovery timer inspects the first complete result in a
                // worker, then ResultsViewport starts its own latest-time reader.
                if (m_liveResultsDiscoveryTimer != nullptr) m_liveResultsDiscoveryTimer->start();
            }
        }
        if (m_simulationProgressWidget != nullptr)
            m_simulationProgressWidget->setState(QStringLiteral("Starting solver"));
        if (m_monitoringTimer != nullptr) m_monitoringTimer->start();
        pollPostProcessingData(false);
        if (m_runSimulationAction != nullptr) m_runSimulationAction->setEnabled(false);
        if (m_stopSimulationAction != nullptr) m_stopSimulationAction->setEnabled(true);
        statusBar()->showMessage(ResultsViewport::vtkVisualizationAvailable()
            ? QStringLiteral("foamRun started — result discovery and visualization run in the background")
            : QStringLiteral("foamRun started — solver monitoring is active; embedded live visualization requires a Qt 6-enabled VTK build"), 7000);
    } else {
        m_monitoringCaseDirectory.clear();
        m_pendingSolverRunCase.clear();
    }
}


void MainWindow::showAnimationWorkspace()
{
    if (m_postProcessingWidget != nullptr) {
        QString caseDirectory = m_monitoringCaseDirectory;
        if (caseDirectory.isEmpty()) caseDirectory = m_physicsConfigurationCase;
        if (caseDirectory.isEmpty() && m_activeProject.has_value()) {
            const QString projectDirectory = pathString(m_activeProject->directory);
            const QString candidate2D = QDir(projectDirectory).filePath(QStringLiteral("case/OpenFOAM14_2D"));
            const QString candidate3D = QDir(projectDirectory).filePath(QStringLiteral("case/OpenFOAM14_3D"));
            const QString candidate = QFileInfo::exists(QDir(candidate2D).filePath(QStringLiteral("system/controlDict")))
                ? candidate2D : candidate3D;
            if (QFileInfo::exists(QDir(candidate).filePath(QStringLiteral("system/controlDict"))))
                caseDirectory = candidate;
        }
        if (!caseDirectory.isEmpty()) m_postProcessingWidget->setInitialCaseDirectory(caseDirectory);
    }
    setWorkspaceTab(QStringLiteral("animation"));
}

void MainWindow::stopSimulation()
{
    if (m_openFoamPanel == nullptr || !m_openFoamPanel->solverRunning()) return;
    m_openFoamPanel->stopSolver();
    statusBar()->showMessage(QStringLiteral("Solver stop requested. Waiting for foamRun to exit…"), 6000);
}

void MainWindow::updateProjectUi()
{
    const bool hasProject = m_activeProject.has_value();
    const QString projectName = hasProject
        ? QString::fromUtf8(m_activeProject->metadata.name.c_str())
        : QStringLiteral("No Project");
    setWindowTitle(QStringLiteral("%1 — CFD Workbench %2[*]")
                       .arg(projectName, appString(cfdworkbench::core::application_version())));
    setWindowModified(hasProject && m_activeProject->dirty);
    if (m_saveProjectAction != nullptr) {
        m_saveProjectAction->setEnabled(hasProject);
    }
    if (m_projectPropertiesAction != nullptr) {
        m_projectPropertiesAction->setEnabled(hasProject);
    }
    if (m_generateCaseAction != nullptr) {
        m_generateCaseAction->setEnabled(hasProject);
    }
    if (auto* action = findChild<QAction*>(QStringLiteral("actionConvertPlanarMeshTo3D"))) {
        action->setEnabled(hasProject && m_currentMesh != nullptr && m_currentMesh->topological_dimension == 2);
    }
    if (auto* action = findChild<QAction*>(QStringLiteral("actionGenerateLidDrivenCavityCase")))
        action->setEnabled(hasProject);
    if (auto* action = findChild<QAction*>(QStringLiteral("actionGenerateShipMesherCase")))
        action->setEnabled(hasProject && (m_shipMesherProcess == nullptr
            || m_shipMesherProcess->state() == QProcess::NotRunning));
    if (auto* action = findChild<QAction*>(QStringLiteral("actionBuildBlockMesh")))
        action->setEnabled(hasProject);
    if (auto* action = findChild<QAction*>(QStringLiteral("actionSampleCavityCenterlines")))
        action->setEnabled(hasProject);
    if (m_physicsSetupAction != nullptr) {
        m_physicsSetupAction->setEnabled(hasProject);
    }
    if (auto* action = findChild<QAction*>(QStringLiteral("actionRunTimeControls"))) {
        action->setEnabled(hasProject);
    }
    if (auto* action = findChild<QAction*>(QStringLiteral("actionOpenInParaView"))) {
        // ParaView can open a case selected from disk even when no Workbench
        // project is active; only the detected backend and solver state matter.
        action->setEnabled(m_openFoamPanel != nullptr
            && m_openFoamPanel->isEnvironmentReady() && !m_openFoamPanel->solverRunning());
    }
    if (auto* action = findChild<QAction*>(QStringLiteral("actionSolverSettings")))
        action->setEnabled(hasProject);
    if (auto* action = findChild<QAction*>(QStringLiteral("actionSolutionControls")))
        action->setEnabled(hasProject);
    if (auto* action = findChild<QAction*>(QStringLiteral("actionProjectSimulationSetup")))
        action->setEnabled(hasProject);
    if (auto* action = findChild<QAction*>(QStringLiteral("actionListVelocityBoundaryConditions")))
        action->setEnabled(hasProject);
    if (auto* action = findChild<QAction*>(QStringLiteral("actionListPressureBoundaryConditions")))
        action->setEnabled(hasProject);
    if (m_runSimulationAction != nullptr) {
        m_runSimulationAction->setEnabled(hasProject && m_openFoamPanel != nullptr
            && m_openFoamPanel->isEnvironmentReady() && !m_openFoamPanel->solverRunning());
    }
    if (m_stopSimulationAction != nullptr) {
        m_stopSimulationAction->setEnabled(m_openFoamPanel != nullptr && m_openFoamPanel->solverRunning());
    }
    if (auto* action = findChild<QAction*>(QStringLiteral("actionSetup"))) action->setEnabled(hasProject);
    if (auto* action = findChild<QAction*>(QStringLiteral("actionMaterials"))) action->setEnabled(hasProject);
    if (auto* action = findChild<QAction*>(QStringLiteral("actionBoundaryConditions"))) action->setEnabled(hasProject);
    if (m_simulationTree != nullptr) {
        m_simulationTree->setProjectName(projectName);
        refreshTreePresentation();
    }
    if (m_simulationTree != nullptr && m_simulationTree->currentItem() != nullptr
        && m_simulationTree->currentItem()->data(0, Qt::UserRole).toString() == QStringLiteral("project")) {
        updatePropertiesForItem(m_simulationTree->currentItem());
    }
    if (hasProject) {
        auto* status = findChild<QLabel*>(QStringLiteral("statusMessage"));
        if (status != nullptr) {
            status->setText(QStringLiteral("Project: %1%2")
                                .arg(projectName, m_activeProject->dirty
                                     ? QStringLiteral(" (modified)") : QString()));
        }
        m_simulationTree->setToolTip(pathString(m_activeProject->directory));
    } else {
        auto* status = findChild<QLabel*>(QStringLiteral("statusMessage"));
        if (status != nullptr) {
            status->setText(QStringLiteral("Ready — no project open"));
        }
        m_simulationTree->setToolTip(QString());
    }
    updateMonitoringWidgets();
}

void MainWindow::updateRecentProjectsMenu()
{
    if (m_recentProjectsMenu == nullptr) {
        return;
    }
    m_recentProjectsMenu->clear();
    if (m_recentProjectFiles.isEmpty()) {
        auto* empty = m_recentProjectsMenu->addAction(QStringLiteral("No recent projects"));
        empty->setEnabled(false);
    } else {
        for (const QString& path : std::as_const(m_recentProjectFiles)) {
            const QFileInfo info(path);
            const bool exists = info.exists() && info.isFile();
            const QString label = exists
                ? QStringLiteral("%1    [%2]").arg(info.dir().dirName(), info.absoluteFilePath())
                : QStringLiteral("[Missing] %1").arg(info.absoluteFilePath());
            auto* action = m_recentProjectsMenu->addAction(label);
            action->setObjectName(QStringLiteral("recentProjectAction"));
            action->setData(info.absoluteFilePath());
            action->setEnabled(exists);
            action->setToolTip(exists ? info.absoluteFilePath()
                                      : QStringLiteral("Project configuration file is missing."));
            connect(action, &QAction::triggered, this, [this, path]() { openProjectFile(path); });
        }
        m_recentProjectsMenu->addSeparator();
        auto* clearAction = m_recentProjectsMenu->addAction(QStringLiteral("Clear Recent Projects"));
        clearAction->setObjectName(QStringLiteral("actionClearRecentProjects"));
        connect(clearAction, &QAction::triggered, this, [this]() {
            m_recentProjectFiles.clear();
            QSettings settings;
            settings.remove(QStringLiteral("projects/recentFiles"));
            updateRecentProjectsMenu();
        });
    }
}

void MainWindow::addRecentProject(const QString& configurationFile)
{
    const QString absolutePath = QFileInfo(configurationFile).absoluteFilePath();
    m_recentProjectFiles.removeAll(absolutePath);
    m_recentProjectFiles.prepend(absolutePath);
    while (m_recentProjectFiles.size() > 10) {
        m_recentProjectFiles.removeLast();
    }
    if (m_monitoringTimer != nullptr) m_monitoringTimer->stop();
    ++m_monitoringGeneration;
    m_monitoringCaseDirectory.clear();

    QSettings settings;
    settings.setValue(QStringLiteral("projects/recentFiles"), m_recentProjectFiles);
    updateRecentProjectsMenu();
}

void MainWindow::autosaveActiveProject()
{
    if (!m_activeProject || !m_activeProject->dirty || m_autosaveWritten) {
        return;
    }
    try {
        m_projectStore.saveAutosave(*m_activeProject);
        m_autosaveWritten = true;
        // Autosave can run from a Physics/Project modal dialog. Updating the
        // Simulation Tree here risks invalidating active widget callbacks.
        setWindowModified(m_activeProject->dirty);
        appendConsoleMessage(QStringLiteral("Autosaved project settings and workspace references for '%1'.")
                                 .arg(QString::fromUtf8(m_activeProject->metadata.name.c_str())));
        statusBar()->showMessage(QStringLiteral("Project recovery snapshot saved"), 3000);
    } catch (const std::exception& error) {
        appendConsoleMessage(QStringLiteral("Autosave failed: %1").arg(QString::fromUtf8(error.what())));
        statusBar()->showMessage(QStringLiteral("Project autosave failed; see Console"), 5000);
    }
}

void MainWindow::handleAutosaveRecovery(cfdworkbench::core::ProjectOpenResult& opened)
{
    if (!opened.recovery_available) {
        return;
    }
    QMessageBox prompt(this);
    prompt.setIcon(QMessageBox::Question);
    prompt.setWindowTitle(QStringLiteral("Project Recovery"));
    prompt.setText(QStringLiteral("A recovery snapshot is available for '%1'.")
                       .arg(QString::fromUtf8(opened.project.metadata.name.c_str())));
    prompt.setInformativeText(QStringLiteral("Recover the latest autosaved project settings and workspace asset references?"));
    auto* recoverButton = prompt.addButton(QStringLiteral("Recover"), QMessageBox::AcceptRole);
    auto* discardButton = prompt.addButton(QStringLiteral("Discard Recovery"), QMessageBox::DestructiveRole);
    prompt.addButton(QStringLiteral("Later"), QMessageBox::RejectRole);
    prompt.exec();

    try {
        if (prompt.clickedButton() == recoverButton) {
            if (m_projectStore.recoverAutosave(opened.project)) {
                appendConsoleMessage(QStringLiteral("Recovered project settings and workspace asset references from autosave."));
            }
        } else if (prompt.clickedButton() == discardButton) {
            m_projectStore.discardAutosave(opened.project);
            appendConsoleMessage(QStringLiteral("Discarded project recovery snapshot."));
        }
    } catch (const std::exception& error) {
        QMessageBox::warning(this, QStringLiteral("Project Recovery Failed"),
                             QString::fromUtf8(error.what()));
    }
}

void MainWindow::pollPostProcessingData(bool finalPass)
{
    if (m_monitoringCaseDirectory.isEmpty()) return;
    if (m_postProcessingScanActive) {
        if (finalPass) m_finalPostProcessingScanPending = true;
        return;
    }

    m_postProcessingScanActive = true;
    const quint64 generation = m_monitoringGeneration;
    const std::filesystem::path caseDirectory = fileSystemPath(m_monitoringCaseDirectory);
    const QPointer<MainWindow> guard(this);
    auto* task = QRunnable::create([guard, generation, caseDirectory]() mutable {
        auto result = cfdworkbench::openfoam::readOpenFoamPostProcessing(caseDirectory);
        auto tables = cfdworkbench::openfoam::readOpenFoamPostProcessingTables(caseDirectory);
        if (!QCoreApplication::instance()) return;
        QMetaObject::invokeMethod(QCoreApplication::instance(),
            [guard, generation, result = std::move(result), tables = std::move(tables)]() mutable {
                if (!guard) return;
                MainWindow* window = guard.data();
                window->m_postProcessingScanActive = false;
                if (generation == window->m_monitoringGeneration) {
                    window->m_postProcessingMonitoring = std::move(result);
                    if (tables.valid) window->m_postProcessingDataset = std::move(tables.data);
                    else window->m_postProcessingDataset = {};
                    window->updateMonitoringWidgets();
                }
                if (window->m_finalPostProcessingScanPending) {
                    window->m_finalPostProcessingScanPending = false;
                    window->pollPostProcessingData(false);
                }
            }, Qt::QueuedConnection);
    });
    QThreadPool::globalInstance()->start(task);
}

void MainWindow::updateMonitoringWidgets()
{
    const auto& logData = m_solverLogMonitor.data();
    bool residualEnabled = true;
    bool forceCoefficientsEnabled = true;
    bool massBalanceEnabled = true;
    bool flowRatesEnabled = true;
    if (m_activeProject && !m_activeProject->metadata.simulation_setup.empty()) {
        try {
            const auto setup = cfdworkbench::core::deserializeProjectSimulationSetup(
                m_activeProject->metadata.simulation_setup);
            residualEnabled = setup.residual_monitor;
            forceCoefficientsEnabled = setup.force_coefficients;
            massBalanceEnabled = setup.mass_balance;
            flowRatesEnabled = setup.flow_rates;
        } catch (const std::exception&) {
            // A malformed legacy/user-edited optional setup must not make the
            // monitor workspace unusable; keep the existing default tabs visible.
        }
    }
    if (m_mainViewportTabs != nullptr) {
        for (int index = 0; index < m_mainViewportTabs->count(); ++index) {
            QWidget* page = m_mainViewportTabs->widget(index);
            if (page == nullptr) continue;
            const QString key = page->property("workspaceKey").toString();
            if (key == QStringLiteral("residuals")) m_mainViewportTabs->setTabEnabled(index, residualEnabled);
            else if (key == QStringLiteral("drag") || key == QStringLiteral("lift")
                     || key == QStringLiteral("moment") || key == QStringLiteral("forceComponents"))
                m_mainViewportTabs->setTabEnabled(index, forceCoefficientsEnabled);
            else if (key == QStringLiteral("massBalance"))
                m_mainViewportTabs->setTabEnabled(index, residualEnabled || massBalanceEnabled);
            else if (key == QStringLiteral("flowRates"))
                m_mainViewportTabs->setTabEnabled(index, flowRatesEnabled || massBalanceEnabled);
        }
    }
    if (m_residualMonitorWidget != nullptr) m_residualMonitorWidget->setData(logData);
    if (m_forceMonitorWidget != nullptr) m_forceMonitorWidget->setData(m_postProcessingMonitoring);
    if (m_liftMonitorWidget != nullptr) m_liftMonitorWidget->setData(m_postProcessingMonitoring);
    if (m_momentMonitorWidget != nullptr) m_momentMonitorWidget->setData(m_postProcessingMonitoring);
    if (m_massBalanceMonitorWidget != nullptr) {
        m_massBalanceMonitorWidget->setData(logData, m_postProcessingMonitoring);
    }
    if (m_courantMonitorWidget != nullptr) m_courantMonitorWidget->setData(logData);
    if (m_flowRateMonitorWidget != nullptr) m_flowRateMonitorWidget->setData(m_postProcessingMonitoring);
    if (m_forceComponentsMonitorWidget != nullptr) m_forceComponentsMonitorWidget->setData(m_postProcessingDataset);
    if (m_simulationProgressWidget != nullptr) {
        m_simulationProgressWidget->setStepInfo(
            logData.time_updates_observed, logData.latest_time_increment);
    }
}

QAction* MainWindow::makeUnavailableAction(const QString& text,
                                           const QString& objectName,
                                           const QString& reason,
                                           const QIcon& icon)
{
    auto* action = new QAction(icon, text, this);
    action->setObjectName(objectName);
    action->setEnabled(false);
    action->setToolTip(reason);
    action->setStatusTip(reason);
    return action;
}
QDockWidget* MainWindow::createDock(const QString& title,
                                    const QString& objectName,
                                    QWidget* content,
                                    Qt::DockWidgetArea area)
{
    auto* dock = new QDockWidget(title, this);
    dock->setObjectName(objectName);
    dock->setAllowedAreas(Qt::AllDockWidgetAreas);
    dock->setFeatures(QDockWidget::DockWidgetClosable
                      | QDockWidget::DockWidgetMovable
                      | QDockWidget::DockWidgetFloatable);
    dock->setWidget(content);
    addDockWidget(area, dock);
    m_docks.append(dock);
    return dock;
}

QStringList MainWindow::uiContractErrors() const
{
    QStringList errors;
    const QStringList requiredMenus = {
        QStringLiteral("menuFile"), QStringLiteral("menuEdit"), QStringLiteral("menuView"),
        QStringLiteral("menuGeometry"), QStringLiteral("menuMesh"), QStringLiteral("menuPhysics"),
        QStringLiteral("menuMaterials"), QStringLiteral("menuBoundaryConditions"),
        QStringLiteral("menuSolution"), QStringLiteral("menuResults"), QStringLiteral("menuTools"),
        QStringLiteral("menuHelp")
    };

    for (const auto& objectName : requiredMenus) {
        if (findChild<QMenu*>(objectName) == nullptr) {
            errors.append(QStringLiteral("Required menu missing: %1").arg(objectName));
        }
    }

    if (centralWidget() == nullptr || centralWidget()->objectName() != QStringLiteral("mainViewportTabs")
        || m_viewport == nullptr || m_resultsViewport == nullptr || m_mainViewportTabs == nullptr) {
        errors.append(QStringLiteral("The central tabbed engineering workspace is missing."));
    } else {
        const QStringList expectedTabs = {QStringLiteral("Geometry / Mesh"), QStringLiteral("Pressure"),
            QStringLiteral("Velocity"), QStringLiteral("Velocity Components"), QStringLiteral("Vectors"),
            QStringLiteral("Streamlines"), QStringLiteral("Residuals"), QStringLiteral("Drag"),
            QStringLiteral("Lift"), QStringLiteral("Force Components"), QStringLiteral("Continuity"), QStringLiteral("Flow Rates"),
            QStringLiteral("Courant Number"), QStringLiteral("Data Reports"), QStringLiteral("Animation")};
        for (const auto& tab : expectedTabs) {
            bool found = false;
            for (int index = 0; index < m_mainViewportTabs->count(); ++index) {
                if (m_mainViewportTabs->tabText(index) == tab) { found = true; break; }
            }
            if (!found) errors.append(QStringLiteral("Central workspace tab missing: %1").arg(tab));
        }
    }
    if (findChild<QAction*>(QStringLiteral("actionResults")) == nullptr
        || findChild<QAction*>(QStringLiteral("actionViewResults")) == nullptr
        || findChild<QAction*>(QStringLiteral("actionClearResults")) == nullptr) {
        errors.append(QStringLiteral("OpenFOAM results load/view actions are missing."));
    }
    if (m_postProcessingWidget == nullptr
        || m_mainViewportTabs == nullptr
        || findChild<QAction*>(QStringLiteral("actionPostProcessingWorkspace")) == nullptr
        || m_postProcessingWidget->animationControlsWidget() == nullptr) {
        errors.append(QStringLiteral("The central Data Reports/Animation workspace or Results menu action is missing."));
    }
    if (findChild<QToolBar*>(QStringLiteral("topToolBar")) == nullptr) {
        errors.append(QStringLiteral("Top toolbar is missing."));
    }
    if (findChild<QTreeWidget*>(QStringLiteral("simulationTree")) == nullptr) {
        errors.append(QStringLiteral("Simulation tree is missing."));
    }
    if (findChild<QWidget*>(QStringLiteral("propertiesPanel")) == nullptr) {
        errors.append(QStringLiteral("Properties panel is missing."));
    }
    if (findChild<QPushButton*>(QStringLiteral("propertiesPrimaryAction")) == nullptr) {
        errors.append(QStringLiteral("Properties panel primary workflow action is missing."));
    }
    if (m_simulationTree == nullptr
        || m_simulationTree->contextMenuPolicy() != Qt::CustomContextMenu) {
        errors.append(QStringLiteral("Simulation Tree context actions are not enabled."));
    }

    const QStringList requiredDocks = {
        QStringLiteral("dockSimulationTree"), QStringLiteral("dockProperties"),
        QStringLiteral("dockConsoleProgress"), QStringLiteral("dockOpenFoamIntegration")
    };
    for (const auto& objectName : requiredDocks) {
        auto* dock = findChild<QDockWidget*>(objectName);
        if (dock == nullptr) {
            errors.append(QStringLiteral("Required dock widget missing: %1").arg(objectName));
        } else if (!dock->features().testFlag(QDockWidget::DockWidgetMovable)
                   || !dock->features().testFlag(QDockWidget::DockWidgetFloatable)
                   || !dock->features().testFlag(QDockWidget::DockWidgetClosable)
                   || dock->allowedAreas() != Qt::AllDockWidgetAreas) {
            errors.append(QStringLiteral("Dock widget is not fully dockable/closable: %1").arg(objectName));
        }
    }

    if (findChild<QWidget*>(QStringLiteral("openFoamIntegrationPanel")) == nullptr) {
        errors.append(QStringLiteral("OpenFOAM integration panel is missing."));
    }
    for (const auto& widgetName : {QStringLiteral("residualMonitorPanel"),
                                   QStringLiteral("forceMonitoringPanel"),
                                   QStringLiteral("liftMonitoringPanel"),
                                   QStringLiteral("momentMonitoringPanel"),
                                   QStringLiteral("massBalancePanel"),
                                   QStringLiteral("courantMonitorPanel"),
                                   QStringLiteral("flowRateMonitorPanel"),
                                   QStringLiteral("simulationProgressPanel")}) {
        if (findChild<QWidget*>(widgetName) == nullptr) {
            errors.append(QStringLiteral("Monitoring widget is missing: %1").arg(widgetName));
        }
    }
    if (findChild<QTimer*>(QStringLiteral("solverPostProcessingMonitorTimer")) == nullptr) {
        errors.append(QStringLiteral("Solver post-processing monitor timer is missing."));
    }
    if (findChild<QAction*>(QStringLiteral("actionDetectOpenFoamBackend")) == nullptr) {
        errors.append(QStringLiteral("OpenFOAM backend detection action is missing."));
    }
    if (findChild<QAction*>(QStringLiteral("actionRunTimeControls")) == nullptr) {
        errors.append(QStringLiteral("Dedicated Run / Time Controls action is missing."));
    }
    if (findChild<QAction*>(QStringLiteral("actionConfigureFlowRates")) == nullptr) {
        errors.append(QStringLiteral("Dedicated Flow-Rate Report configuration action is missing."));
    }
    if (m_generateCaseAction == nullptr || m_generateCaseAction->isEnabled()) {
        errors.append(QStringLiteral("Generate OpenFOAM Case action must exist and be disabled without a project."));
    }
    if (m_physicsSetupAction == nullptr || m_physicsSetupAction->isEnabled()) {
        errors.append(QStringLiteral("Physics setup action must exist and be disabled without a project."));
    }
    if (m_docks.size() != requiredDocks.size()) {
        errors.append(QStringLiteral("Expected %1 dock widgets, found %2.")
                          .arg(requiredDocks.size()).arg(m_docks.size()));
    }
    if (findChild<QPlainTextEdit*>(QStringLiteral("consoleOutput")) == nullptr
        || m_bottomPanel == nullptr || m_simulationProgressWidget == nullptr
        || m_bottomPanel->findChild<QPlainTextEdit*>(QStringLiteral("consoleOutput")) == nullptr
        || m_bottomPanel->layout() == nullptr || m_bottomPanel->layout()->indexOf(m_simulationProgressWidget) < 0) {
        errors.append(QStringLiteral("Bottom workspace must show Console and Simulation Progress together."));
    }
    for (const auto& actionName : {QStringLiteral("actionNewProject"),
                                   QStringLiteral("actionOpenProject"),
                                   QStringLiteral("actionSaveProject"),
                                   QStringLiteral("actionProjectProperties")}) {
        if (findChild<QAction*>(actionName) == nullptr) {
            errors.append(QStringLiteral("Project management action missing: %1").arg(actionName));
        }
    }
    if (findChild<QMenu*>(QStringLiteral("menuRecentProjects")) == nullptr) {
        errors.append(QStringLiteral("Recent Projects menu is missing."));
    }
    if (findChild<QTimer*>(QStringLiteral("projectAutosaveTimer")) == nullptr) {
        errors.append(QStringLiteral("Project autosave timer is missing."));
    }
    return errors;
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (m_shipMesherProcess != nullptr && m_shipMesherProcess->state() != QProcess::NotRunning) {
        const auto answer = QMessageBox::question(this, QStringLiteral("ShipMesher Still Running"),
            QStringLiteral("ShipMesher is generating a case. Stop generation before closing CFDWorkbench?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) {
            event->ignore();
            return;
        }
        m_shipMesherProcess->kill();
        if (!m_shipMesherProcess->waitForFinished(5000)) {
            QMessageBox::warning(this, QStringLiteral("ShipMesher Still Running"),
                QStringLiteral("The ShipMesher Python process did not exit. Keep CFDWorkbench open and cancel/inspect the process before closing."));
            event->ignore();
            return;
        }
    }
    if (!promptToSaveProjectChanges()) {
        event->ignore();
        return;
    }
    if (m_openFoamPanel != nullptr && m_openFoamPanel->solverRunning()) {
        const auto answer = QMessageBox::question(this, QStringLiteral("Solver Still Running"),
            QStringLiteral("An OpenFOAM solver is still running. Stop it safely before closing the workbench?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (answer != QMessageBox::Yes) {
            event->ignore();
            return;
        }
        QEventLoop waitForSolver;
        const auto connection = connect(m_openFoamPanel, &OpenFoamPanel::solverExecutionFinished,
                                        &waitForSolver, &QEventLoop::quit);
        m_openFoamPanel->stopSolver();
        QTimer::singleShot(12000, &waitForSolver, &QEventLoop::quit);
        waitForSolver.exec();
        disconnect(connection);
        if (m_openFoamPanel->solverRunning()) {
            QMessageBox::warning(this, QStringLiteral("Solver Still Running"),
                QStringLiteral("The solver has not exited after the stop request. The workbench will remain open so you can inspect the process and log."));
            event->ignore();
            return;
        }
    }
    if (m_monitoringTimer != nullptr) m_monitoringTimer->stop();
    ++m_monitoringGeneration;
    m_monitoringCaseDirectory.clear();

    QSettings settings;
    settings.setValue(QStringLiteral("projects/recentFiles"), m_recentProjectFiles);
    settings.setValue(QStringLiteral("ui/restoreLayoutOnStartup"), m_restoreLayoutOnStartup);
    settings.setValue(QStringLiteral("ui/theme"), m_theme);
    settings.setValue(QStringLiteral("mainWindow/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("mainWindow/state"), saveState(3));
    QMainWindow::closeEvent(event);
}
