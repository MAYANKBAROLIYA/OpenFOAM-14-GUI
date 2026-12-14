#pragma once

#include "backends/openfoam/post_processing.h"

#include <QWidget>
#include <QStringList>

class QComboBox;
class QLabel;
class QLineEdit;
class QSlider;
class QPushButton;
class QTableWidget;
class QTimer;
class ResultsViewport;
class OpenFoamPanel;

namespace cfdworkbench::ui_detail { class PostProcessingPlotWidget; }

class PostProcessingWidget final : public QWidget {
    Q_OBJECT
public:
    explicit PostProcessingWidget(ResultsViewport* resultsViewport, OpenFoamPanel* openFoamPanel,
                                  QWidget* parent = nullptr);
    void setInitialCaseDirectory(const QString& directory);
    void setDarkTheme(bool dark);
    void setSolverRunning(bool running);
    QWidget* animationControlsWidget() const;
    void openReferenceValuesEditor();
    void openReportDefinitionsEditor();
    void openFlowRatesEditor();
private:
    void chooseCaseDirectory();
    void configureAndGenerateSetup(int initialTab = 0);
    void runConfiguredPostProcessing();
    void loadCaseData();
    void updateTableSelection();
    void updatePlotAndStatistics();
    void updateDataGrid();
    void compareSelectedTimes();
    void exportSelectedCsv();
    void exportAllCsv();
    void exportPlotImage();
    void exportHtmlReport();
    void startTransientPlayback();
    void stopTransientPlayback();
    void stepTransientPlayback(int direction);
    void updateTransientControls();

    ResultsViewport* m_resultsViewport = nullptr;
    OpenFoamPanel* m_openFoamPanel = nullptr;
    QLineEdit* m_casePath = nullptr;
    QComboBox* m_kindFilter = nullptr;
    QComboBox* m_tableSelector = nullptr;
    QComboBox* m_xColumnSelector = nullptr;
    QComboBox* m_columnSelector = nullptr;
    QComboBox* m_playbackSpeed = nullptr;
    QComboBox* m_animationFieldSelector = nullptr;
    QComboBox* m_timeScope = nullptr;
    QSlider* m_timeSlider = nullptr;
    // Keep direct pointers because the transport controls are reparented from
    // Data Reports into the dedicated Animation workspace after construction.
    QPushButton* m_previousTimeButton = nullptr;
    QPushButton* m_playTimeButton = nullptr;
    QPushButton* m_pauseTimeButton = nullptr;
    QPushButton* m_nextTimeButton = nullptr;
    QLabel* m_status = nullptr;
    QLabel* m_statistics = nullptr;
    QLabel* m_transientStatus = nullptr;
    QWidget* m_transientControls = nullptr;
    QTableWidget* m_dataGrid = nullptr;
    cfdworkbench::ui_detail::PostProcessingPlotWidget* m_plot = nullptr;
    QTimer* m_playbackTimer = nullptr;
    QTimer* m_transientUiSyncTimer = nullptr;
    cfdworkbench::openfoam::PostProcessingDataset m_dataset;
    std::vector<std::size_t> m_visibleTableIndices;
    bool m_postProcessingPending = false;
    bool m_solverRunning = false;
};
