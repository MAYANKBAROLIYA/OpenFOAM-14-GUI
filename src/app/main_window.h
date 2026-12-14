#pragma once

#include "core/project_store.h"
#include "backends/openfoam/solver_monitoring.h"
#include "backends/openfoam/post_processing.h"
#include "backends/openfoam/solver_execution.h"

#include <QMainWindow>
#include <QDateTime>
#include <QIcon>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>
#include <memory>

#include "mesh/mesh_io.h"
#include "mesh/gmsh_meshing.h"
#include "geometry/cad_geometry.h"

class QAction;
class QCloseEvent;
class QDockWidget;
class QMenu;
class QLabel;
class QPlainTextEdit;
class QTimer;
class QToolBar;
class QTreeWidgetItem;
class QProcess;
class QProgressDialog;
class QPoint;
class ViewportPlaceholder;
class ResultsViewport;
class QTabWidget;
class QWidget;
class ResidualMonitorWidget;
class ForceMonitorWidget;
class MassBalanceMonitorWidget;
class CourantMonitorWidget;
class FlowRateMonitorWidget;
class ForceComponentsMonitorWidget;
class SimulationProgressWidget;
class PostProcessingWidget;

class OpenFoamPanel;
class PropertiesPanel;
class SimulationTreeWidget;

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(QWidget* parent = nullptr);

    QStringList uiContractErrors() const;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void createActions();
    void createMenus();
    void createToolBar();
    void createDockWidgets();
    void connectUi();
    void restoreWindowLayout();
    void applyDefaultLayout();
    void openPreferences();
    void resetWindowLayout();
    void applyTheme(const QString& theme);
    void appendConsoleMessage(const QString& message);
    void updatePropertiesForItem(QTreeWidgetItem* item);
    void performSelectedTreeAction();
    void showTreeContextMenu(const QPoint& position);
    void raiseDock(const QString& objectName);
    void setWorkspaceTab(const QString& key);
    void activateWorkspaceTab(int index);
    void attachResultsViewport(QWidget* page, const QString& mode);
    void refreshTreePresentation();
    void restoreProjectWorkspace();
    void markProjectWorkspaceDirty();

    void createProject();
    void openProject();
    void openProjectFile(const QString& configurationFile);
    void saveProject();
    void generateOpenFoamCase();
    void generateShipMesherCase();
    void generateLidDrivenCavityCase();
    void buildBlockMesh();
    void runMeshUtility(const QString& program, const QString& requiredDictionary, const QStringList& arguments);
    void sampleCavityCenterlines();
    void configurePhysics();
    void configurePhysics(const QString& initialPage);
    void configureNumericalSchemes();
    void configureSolutionControls();
    void configureProjectSimulationSetup(int initialTab = -1, bool forceProjectSettings = false);
    void configureRunTimeControls();
    void openNativeOpenFoamDictionary(const QString& relativeDictionaryPath);
    void inspectBoundaryConditionCatalogue(bool vectorField);
    void inspectNumericalSchemeCatalogue();
    void importGeometry();
    void generateGmshMesh();
    void generateGmshMeshBatch();
    void pollInteractiveGmshSave();
    void editMeshSettings();
    void importGmshMesh();
    void importOpenFoamMesh();
    void importMeshFileAsync(const QString& path, bool openFoamPolyMesh);
    void convertGmshToOpenFoam();
    void convertPlanarMeshTo3D();
    void startSimulationForCase(const QString& caseDirectory,
                                cfdworkbench::openfoam::SolverStartMode mode);
    void openNativeOpenFoamCaseBrowser(const QString& initialRelativeDirectory = QString());
    void checkOpenFoamMesh();
    void runSimulation();
    void loadOpenFoamResults();
    void openInParaView();
    void showResultsView();
    void clearResultsView();
    void showPostProcessing();
    void showAnimationWorkspace();
    void stopSimulation();
    void loadMeshResult(cfdworkbench::mesh::MeshLoadResult result, const QString& label);
    void clearImportedModelState();
    void updateMeshTreeAndViewport();
    void editProjectProperties();
    bool promptToSaveProjectChanges();
    void updateProjectUi();
    void updateRecentProjectsMenu();
    void addRecentProject(const QString& configurationFile);
    void autosaveActiveProject();
    void handleAutosaveRecovery(cfdworkbench::core::ProjectOpenResult& opened);
    void pollPostProcessingData(bool finalPass = false);
    void updateMonitoringWidgets();

    QAction* makeUnavailableAction(const QString& text,
                             const QString& objectName,
                             const QString& reason,
                             const QIcon& icon = QIcon());
    QDockWidget* createDock(const QString& title,
                            const QString& objectName,
                            QWidget* content,
                            Qt::DockWidgetArea area);

    SimulationTreeWidget* m_simulationTree = nullptr;
    PropertiesPanel* m_propertiesPanel = nullptr;
    ViewportPlaceholder* m_viewport = nullptr;
    ResultsViewport* m_resultsViewport = nullptr;
    QTabWidget* m_mainViewportTabs = nullptr;
    QWidget* m_bottomPanel = nullptr;
    OpenFoamPanel* m_openFoamPanel = nullptr;
    QLabel* m_backendStatusLabel = nullptr;
    QPlainTextEdit* m_console = nullptr;
    QPlainTextEdit* m_solverOutput = nullptr;
    ResidualMonitorWidget* m_residualMonitorWidget = nullptr;
    ForceMonitorWidget* m_forceMonitorWidget = nullptr;
    ForceMonitorWidget* m_liftMonitorWidget = nullptr;
    ForceMonitorWidget* m_momentMonitorWidget = nullptr;
    MassBalanceMonitorWidget* m_massBalanceMonitorWidget = nullptr;
    CourantMonitorWidget* m_courantMonitorWidget = nullptr;
    FlowRateMonitorWidget* m_flowRateMonitorWidget = nullptr;
    ForceComponentsMonitorWidget* m_forceComponentsMonitorWidget = nullptr;
    SimulationProgressWidget* m_simulationProgressWidget = nullptr;
    PostProcessingWidget* m_postProcessingWidget = nullptr;
    QTimer* m_monitoringTimer = nullptr;
    QTimer* m_liveResultsDiscoveryTimer = nullptr;
    bool m_liveResultsDiscoveryPending = false;
    bool m_finalLiveResultsDiscovery = false;
    quint64 m_liveResultsDiscoveryGeneration = 0;
    QToolBar* m_mainToolBar = nullptr;
    QMenu* m_viewMenu = nullptr;
    QMenu* m_recentProjectsMenu = nullptr;
    QList<QDockWidget*> m_docks;
    QTimer* m_autosaveTimer = nullptr;
    QAction* m_saveProjectAction = nullptr;
    QAction* m_generateCaseAction = nullptr;
    QAction* m_runSimulationAction = nullptr;
    QAction* m_stopSimulationAction = nullptr;
    QAction* m_physicsSetupAction = nullptr;
    QAction* m_projectPropertiesAction = nullptr;
    QProcess* m_gmshProcess = nullptr;
    QProcess* m_shipMesherProcess = nullptr;
    QProgressDialog* m_shipMesherProgressDialog = nullptr;
    QString m_shipMesherCaseDirectory;
    QString m_shipMesherStandardError;
    QString m_shipMesherStdoutBuffer;
    quint64 m_meshImportGeneration = 0;
    bool m_meshImportActive = false;
    quint64 m_gmshValidationGeneration = 0;
    bool m_gmshValidationActive = false;
    QTimer* m_gmshSavePollTimer = nullptr;
    QString m_gmshExpectedOutputFile;
    qint64 m_gmshObservedSize = -1;
    qint64 m_gmshImportedSize = -1;
    qint64 m_gmshRejectedSize = -1;
    QDateTime m_gmshObservedModified;
    QDateTime m_gmshImportedModified;
    QDateTime m_gmshRejectedModified;
    int m_gmshStablePolls = 0;
    QString m_importedGeometryFile;
    QString m_physicsConfigurationSummary;
    QString m_physicsConfigurationCase;
    QString m_monitoringCaseDirectory;
    QString m_pendingSolverRunCase;
    cfdworkbench::openfoam::SolverStartMode m_pendingSolverRunMode =
        cfdworkbench::openfoam::SolverStartMode::RespectControlDict;
    QString m_lastResultsViewMode = QStringLiteral("pressure");
    cfdworkbench::mesh::GmshMeshingOptions m_gmshMeshingOptions;
    cfdworkbench::openfoam::SolverLogMonitor m_solverLogMonitor;
    cfdworkbench::openfoam::PostProcessingMonitoringData m_postProcessingMonitoring;
    cfdworkbench::openfoam::PostProcessingDataset m_postProcessingDataset;
    quint64 m_monitoringGeneration = 0;
    bool m_postProcessingScanActive = false;
    bool m_finalPostProcessingScanPending = false;
    std::shared_ptr<cfdworkbench::mesh::MeshData> m_currentMesh;
    std::shared_ptr<cfdworkbench::geometry::CadGeometryModel> m_cadGeometry;
    bool m_geometryIsGmshScript = false;
    cfdworkbench::core::ProjectStore m_projectStore;
    std::optional<cfdworkbench::core::Project> m_activeProject;
    QStringList m_recentProjectFiles;
    bool m_autosaveWritten = false;
    bool m_restoreLayoutOnStartup = true;
    QString m_theme = QStringLiteral("system");
};
