#include "ui/post_processing_widgets.h"
#include "ui/results_viewport.h"
#include "ui/openfoam_panel.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QInputDialog>
#include <QGroupBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPointF>
#include <QString>
#include <QVector>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSlider>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimer>
#include <QVariant>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <array>

namespace cfdworkbench::ui_detail {

class PostProcessingPlotWidget final : public QWidget {
public:
    explicit PostProcessingPlotWidget(QWidget* parent = nullptr) : QWidget(parent)
    {
        setMinimumHeight(220);
        setObjectName(QStringLiteral("postProcessingHistoryPlot"));
    }

    void setData(const QVector<QPointF>& points, const QString& xLabel,
                 const QString& yLabel, const QString& title)
    {
        m_points = points; m_xLabel = xLabel; m_yLabel = yLabel; m_title = title; update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.fillRect(rect(), palette().color(QPalette::Base));
        const QColor foreground = palette().color(QPalette::Text);
        const QColor grid = palette().color(QPalette::Midlight);
        painter.setPen(foreground);
        painter.drawText(QRect(12, 6, width() - 24, 22), Qt::AlignLeft | Qt::AlignVCenter, m_title);
        const QRectF area(66.0, 34.0, std::max(10, width() - 94), std::max(10, height() - 78));
        if (m_points.size() < 2) {
            painter.setPen(palette().color(QPalette::PlaceholderText));
            painter.drawText(area, Qt::AlignCenter, QStringLiteral("Select a table with at least two valid samples."));
            return;
        }
        double x0 = m_points.front().x(), x1 = x0, y0 = m_points.front().y(), y1 = y0;
        for (const auto& point : m_points) {
            x0 = std::min(x0, point.x()); x1 = std::max(x1, point.x());
            y0 = std::min(y0, point.y()); y1 = std::max(y1, point.y());
        }
        if (std::abs(x1 - x0) < 1e-14) x1 = x0 + 1.0;
        if (std::abs(y1 - y0) < 1e-14) { y0 -= 0.5; y1 += 0.5; }
        const double pad = 0.06 * (y1 - y0); y0 -= pad; y1 += pad;
        painter.setFont(QFont(painter.font().family(), 8));
        for (int tick = 0; tick <= 4; ++tick) {
            const double f = static_cast<double>(tick) / 4.0;
            const double y = area.bottom() - f * area.height();
            const double x = area.left() + f * area.width();
            painter.setPen(QPen(grid, 1.0, Qt::DotLine));
            painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
            painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
            painter.setPen(foreground);
            painter.drawText(QRectF(2.0, y - 9.0, 58.0, 18.0), Qt::AlignRight | Qt::AlignVCenter,
                             QString::number(y0 + f * (y1 - y0), 'g', 3));
            painter.drawText(QRectF(x - 30.0, area.bottom() + 3.0, 60.0, 17.0), Qt::AlignHCenter,
                             QString::number(x0 + f * (x1 - x0), 'g', 3));
        }
        painter.setPen(QPen(foreground, 1.0)); painter.drawRect(area);
        QPainterPath curve; bool first = true;
        for (const auto& point : m_points) {
            const double xf = (point.x() - x0) / (x1 - x0);
            const double yf = (point.y() - y0) / (y1 - y0);
            const QPointF mapped(area.left() + xf * area.width(), area.bottom() - yf * area.height());
            if (first) { curve.moveTo(mapped); first = false; } else curve.lineTo(mapped);
        }
        painter.setPen(QPen(palette().color(QPalette::Highlight), 2.0)); painter.drawPath(curve);
        painter.setPen(foreground);
        painter.drawText(QRectF(area.left(), height() - 18.0, area.width(), 15.0), Qt::AlignCenter, m_xLabel);
        painter.save(); painter.translate(14.0, area.center().y()); painter.rotate(-90.0);
        painter.drawText(QRectF(-area.height() / 2.0, -9.0, area.height(), 18.0), Qt::AlignCenter, m_yLabel);
        painter.restore();
    }

private:
    QVector<QPointF> m_points;
    QString m_xLabel;
    QString m_yLabel;
    QString m_title;
};

} // namespace cfdworkbench::ui_detail

namespace {
QString qstr(const std::string& value) { return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size())); }
std::filesystem::path fsPath(const QString& value)
{
    const QByteArray utf8 = value.toUtf8();
    return std::filesystem::u8path(utf8.constData(), utf8.constData() + utf8.size());
}
QString statisticsLabel(const cfdworkbench::openfoam::ColumnStatistics& s,
                        const QString& quantity, const QString& xLabel)
{
    QString text = QStringLiteral("%1  |  n=%2  |  min=%3  |  max=%4  |  mean=%5  |  RMS=%6")
        .arg(quantity).arg(static_cast<qulonglong>(s.count))
        .arg(s.minimum, 0, 'g', 6).arg(s.maximum, 0, 'g', 6)
        .arg(s.mean, 0, 'g', 6).arg(s.root_mean_square, 0, 'g', 6);
    if (s.integral) text += QStringLiteral("  |  ∫d(%1)=%2").arg(xLabel).arg(*s.integral, 0, 'g', 6);
    return text;
}
bool parseVector3(const QString& text, std::array<double, 3>& output)
{
    const auto parts = text.trimmed().split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts);
    if (parts.size() != 3) return false;
    for (int i = 0; i < 3; ++i) {
        bool ok = false;
        output[static_cast<std::size_t>(i)] = parts[i].toDouble(&ok);
        if (!ok || !std::isfinite(output[static_cast<std::size_t>(i)])) return false;
    }
    return true;
}
std::vector<std::string> parseFoamWords(const QString& text)
{
    std::vector<std::string> result;
    const auto words = text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    result.reserve(static_cast<std::size_t>(words.size()));
    for (const auto& word : words) result.push_back(word.toStdString());
    return result;
}
std::vector<std::array<double, 3>> parseProbeLocations(const QString& text, bool* valid)
{
    std::vector<std::array<double, 3>> result;
    *valid = true;
    const auto entries = text.split(QRegularExpression(QStringLiteral("[;\\n\\r]+")), Qt::SkipEmptyParts);
    for (const auto& entry : entries) {
        std::array<double, 3> point{};
        if (!parseVector3(entry, point)) { *valid = false; return {}; }
        result.push_back(point);
    }
    return result;
}
}

PostProcessingWidget::PostProcessingWidget(ResultsViewport* resultsViewport, OpenFoamPanel* openFoamPanel,
                                           QWidget* parent)
    : QWidget(parent), m_resultsViewport(resultsViewport), m_openFoamPanel(openFoamPanel)
{
    setObjectName(QStringLiteral("postProcessingWorkspace"));
    auto* root = new QVBoxLayout(this); root->setContentsMargins(8, 8, 8, 8); root->setSpacing(7);

    auto* source = new QGroupBox(QStringLiteral("OpenFOAM post-processing data"), this);
    auto* sourceLayout = new QGridLayout(source);
    sourceLayout->addWidget(new QLabel(QStringLiteral("Case directory:"), source), 0, 0);
    m_casePath = new QLineEdit(source); m_casePath->setObjectName(QStringLiteral("postProcessingCasePath"));
    m_casePath->setPlaceholderText(QStringLiteral("Select a case containing postProcessing/"));
    sourceLayout->addWidget(m_casePath, 0, 1);
    auto* browse = new QPushButton(QStringLiteral("Browse…"), source); browse->setObjectName(QStringLiteral("postProcessingBrowseCase"));
    auto* load = new QPushButton(QStringLiteral("Load / Refresh"), source); load->setObjectName(QStringLiteral("postProcessingLoadData"));
    sourceLayout->addWidget(browse, 0, 2); sourceLayout->addWidget(load, 0, 3);
    sourceLayout->addWidget(new QLabel(QStringLiteral("Data type:"), source), 1, 0);
    m_kindFilter = new QComboBox(source); m_kindFilter->setObjectName(QStringLiteral("postProcessingKindFilter"));
    m_kindFilter->addItem(QStringLiteral("All data"), -1);
    using Kind = cfdworkbench::openfoam::PostProcessingDataKind;
    m_kindFilter->addItem(QStringLiteral("Point probes"), static_cast<int>(Kind::PointProbe));
    m_kindFilter->addItem(QStringLiteral("Line probes"), static_cast<int>(Kind::LineProbe));
    m_kindFilter->addItem(QStringLiteral("Surface integration"), static_cast<int>(Kind::SurfaceIntegral));
    m_kindFilter->addItem(QStringLiteral("Volume integration"), static_cast<int>(Kind::VolumeIntegral));
    m_kindFilter->addItem(QStringLiteral("Forces / moments"), static_cast<int>(Kind::Force));
    m_kindFilter->addItem(QStringLiteral("Boundary flow"), static_cast<int>(Kind::BoundaryFlow));
    m_kindFilter->addItem(QStringLiteral("Inlet / outlet flow balance"), static_cast<int>(Kind::FlowBalance));
    m_kindFilter->addItem(QStringLiteral("Residual history"), static_cast<int>(Kind::ResidualHistory));
    m_kindFilter->addItem(QStringLiteral("Continuity history"), static_cast<int>(Kind::ContinuityHistory));
    m_kindFilter->addItem(QStringLiteral("Pressure drop"), static_cast<int>(Kind::PressureDrop));
    m_kindFilter->addItem(QStringLiteral("Other histories"), static_cast<int>(Kind::TimeHistory));
    sourceLayout->addWidget(m_kindFilter, 1, 1);
    sourceLayout->addWidget(new QLabel(QStringLiteral("Table:"), source), 1, 2);
    m_tableSelector = new QComboBox(source); m_tableSelector->setObjectName(QStringLiteral("postProcessingTableSelector"));
    sourceLayout->addWidget(m_tableSelector, 1, 3); root->addWidget(source);

    auto* setupActions = new QHBoxLayout();
    auto* configure = new QPushButton(QStringLiteral("Configure Probes / Integrals / Forces…"), this);
    configure->setObjectName(QStringLiteral("postProcessingConfigureSetup"));
    auto* runFunctions = new QPushButton(QStringLiteral("Run OpenFOAM Post-process"), this);
    runFunctions->setObjectName(QStringLiteral("postProcessingRunFunctions"));
    setupActions->addWidget(configure); setupActions->addWidget(runFunctions);
    setupActions->addWidget(new QLabel(QStringLiteral("Times:"), this));
    m_timeScope = new QComboBox(this); m_timeScope->setObjectName(QStringLiteral("postProcessingTimeScope"));
    m_timeScope->addItem(QStringLiteral("All available times"), 0);
    m_timeScope->addItem(QStringLiteral("Latest time only"), 1);
    m_timeScope->addItem(QStringLiteral("Choose time range…"), 2);
    setupActions->addWidget(m_timeScope); root->addLayout(setupActions);

    auto* analysis = new QGroupBox(QStringLiteral("Engineering data analysis"), this);
    auto* analysisLayout = new QVBoxLayout(analysis);
    auto* quantityRow = new QHBoxLayout();
    quantityRow->addWidget(new QLabel(QStringLiteral("X axis:"), analysis));
    m_xColumnSelector = new QComboBox(analysis); m_xColumnSelector->setObjectName(QStringLiteral("postProcessingXColumnSelector"));
    quantityRow->addWidget(m_xColumnSelector, 1);
    quantityRow->addWidget(new QLabel(QStringLiteral("Quantity:"), analysis));
    m_columnSelector = new QComboBox(analysis); m_columnSelector->setObjectName(QStringLiteral("postProcessingColumnSelector"));
    quantityRow->addWidget(m_columnSelector, 1);
    auto* compareTimes = new QPushButton(QStringLiteral("Compare Times…"), analysis);
    compareTimes->setObjectName(QStringLiteral("postProcessingCompareTimes"));
    quantityRow->addWidget(compareTimes);
    analysisLayout->addLayout(quantityRow);
    m_plot = new cfdworkbench::ui_detail::PostProcessingPlotWidget(analysis); analysisLayout->addWidget(m_plot, 1);
    m_statistics = new QLabel(QStringLiteral("Load actual solver post-processing output to inspect measurements."), analysis);
    m_statistics->setObjectName(QStringLiteral("postProcessingStatistics")); m_statistics->setWordWrap(true);
    analysisLayout->addWidget(m_statistics); root->addWidget(analysis, 2);

    auto* data = new QGroupBox(QStringLiteral("Numerical samples"), this); auto* dataLayout = new QVBoxLayout(data);
    m_dataGrid = new QTableWidget(data); m_dataGrid->setObjectName(QStringLiteral("postProcessingDataGrid"));
    m_dataGrid->setAlternatingRowColors(true); m_dataGrid->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_dataGrid->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_dataGrid->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_dataGrid->horizontalHeader()->setStretchLastSection(true); m_dataGrid->setMaximumHeight(175);
    dataLayout->addWidget(m_dataGrid); root->addWidget(data, 1);

    auto* exportRow = new QHBoxLayout();
    auto* selectedCsv = new QPushButton(QStringLiteral("Export Selected CSV"), this);
    auto* allCsv = new QPushButton(QStringLiteral("Export All CSV"), this);
    auto* plotImage = new QPushButton(QStringLiteral("Export Plot Image"), this);
    auto* report = new QPushButton(QStringLiteral("Engineering Report (HTML)"), this);
    selectedCsv->setObjectName(QStringLiteral("postProcessingExportSelectedCsv"));
    allCsv->setObjectName(QStringLiteral("postProcessingExportAllCsv"));
    plotImage->setObjectName(QStringLiteral("postProcessingExportPlotImage"));
    report->setObjectName(QStringLiteral("postProcessingExportReport"));
    exportRow->addWidget(selectedCsv); exportRow->addWidget(allCsv); exportRow->addWidget(plotImage); exportRow->addWidget(report);
    root->addLayout(exportRow);

    auto* transient = new QGroupBox(QStringLiteral("Transient result playback"), this);
    m_transientControls = transient;
    auto* transientLayout = new QHBoxLayout(transient);
    m_previousTimeButton = new QPushButton(QStringLiteral("Previous"), transient);
    m_playTimeButton = new QPushButton(QStringLiteral("Play"), transient);
    m_pauseTimeButton = new QPushButton(QStringLiteral("Pause"), transient);
    m_nextTimeButton = new QPushButton(QStringLiteral("Next"), transient);
    auto* previous = m_previousTimeButton;
    auto* play = m_playTimeButton;
    auto* pause = m_pauseTimeButton;
    auto* next = m_nextTimeButton;
    m_animationFieldSelector = new QComboBox(transient);
    m_animationFieldSelector->setObjectName(QStringLiteral("animationFieldSelector"));
    m_animationFieldSelector->setMinimumWidth(175);
    m_animationFieldSelector->setToolTip(QStringLiteral("Select the OpenFOAM field to animate across the available time directories."));
    m_timeSlider = new QSlider(Qt::Horizontal, transient); m_timeSlider->setObjectName(QStringLiteral("postProcessingTimeSlider"));
    m_timeSlider->setRange(0, 0);
    m_playbackSpeed = new QComboBox(transient); m_playbackSpeed->addItem(QStringLiteral("0.5×"), 2);
    m_playbackSpeed->addItem(QStringLiteral("1×"), 1); m_playbackSpeed->addItem(QStringLiteral("2×"), 0); m_playbackSpeed->setCurrentIndex(1);
    m_transientStatus = new QLabel(QStringLiteral("Load a transient case in Results to enable playback."), transient);
    m_transientStatus->setObjectName(QStringLiteral("transientPlaybackStatus"));
    m_transientStatus->setWordWrap(true);
    previous->setObjectName(QStringLiteral("postProcessingPreviousTime")); play->setObjectName(QStringLiteral("postProcessingPlayTime"));
    pause->setObjectName(QStringLiteral("postProcessingPauseTime")); next->setObjectName(QStringLiteral("postProcessingNextTime"));
    transientLayout->addWidget(previous); transientLayout->addWidget(play); transientLayout->addWidget(pause);
    transientLayout->addWidget(next);
    transientLayout->addWidget(new QLabel(QStringLiteral("Field:"), transient));
    transientLayout->addWidget(m_animationFieldSelector);
    transientLayout->addWidget(m_timeSlider, 1);
    transientLayout->addWidget(m_playbackSpeed); transientLayout->addWidget(m_transientStatus); root->addWidget(transient);

    m_status = new QLabel(QStringLiteral("No post-processing data loaded."), this);
    m_status->setObjectName(QStringLiteral("postProcessingStatus")); m_status->setWordWrap(true); root->addWidget(m_status);
    m_playbackTimer = new QTimer(this);
    m_playbackTimer->setObjectName(QStringLiteral("transientPlaybackTimer"));
    m_playbackTimer->setInterval(500);
    connect(m_playbackTimer, &QTimer::timeout, this, [this]() { stepTransientPlayback(1); });
    // The VTK reader discovers newly written time directories asynchronously.
    // Keep the slider and Play/Pause state synchronised with that live time list.
    m_transientUiSyncTimer = new QTimer(this);
    m_transientUiSyncTimer->setObjectName(QStringLiteral("transientPlaybackUiSyncTimer"));
    m_transientUiSyncTimer->setInterval(400);
    connect(m_transientUiSyncTimer, &QTimer::timeout, this, [this]() { updateTransientControls(); });
    m_transientUiSyncTimer->start();
    connect(browse, &QPushButton::clicked, this, [this]() { chooseCaseDirectory(); });
    connect(load, &QPushButton::clicked, this, [this]() { loadCaseData(); });
    connect(configure, &QPushButton::clicked, this, [this]() { configureAndGenerateSetup(); });
    connect(runFunctions, &QPushButton::clicked, this, [this]() { runConfiguredPostProcessing(); });
    if (m_openFoamPanel != nullptr) {
        connect(m_openFoamPanel, &OpenFoamPanel::postProcessingUtilityFinished, this,
                [this](int exitCode, bool normalExit) {
                    m_postProcessingPending = false;
                    if (normalExit && exitCode == 0) {
                        m_status->setText(QStringLiteral("OpenFOAM post-processing completed; reloading actual output tables…"));
                        loadCaseData();
                    } else {
                        m_status->setText(QStringLiteral("OpenFOAM post-processing did not complete successfully (exit %1). Inspect OpenFOAM Integration output.").arg(exitCode));
                    }
                });
    }
    connect(m_kindFilter, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { updateTableSelection(); });
    connect(m_tableSelector, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { updatePlotAndStatistics(); });
    connect(m_xColumnSelector, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { updatePlotAndStatistics(); });
    connect(m_columnSelector, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { updatePlotAndStatistics(); });
    connect(compareTimes, &QPushButton::clicked, this, [this]() { compareSelectedTimes(); });
    connect(selectedCsv, &QPushButton::clicked, this, [this]() { exportSelectedCsv(); });
    connect(allCsv, &QPushButton::clicked, this, [this]() { exportAllCsv(); });
    connect(plotImage, &QPushButton::clicked, this, [this]() { exportPlotImage(); });
    connect(report, &QPushButton::clicked, this, [this]() { exportHtmlReport(); });
    connect(previous, &QPushButton::clicked, this, [this]() { stepTransientPlayback(-1); });
    connect(next, &QPushButton::clicked, this, [this]() { stepTransientPlayback(1); });
    connect(play, &QPushButton::clicked, this, [this]() { startTransientPlayback(); });
    connect(pause, &QPushButton::clicked, this, [this]() { stopTransientPlayback(); });
    connect(m_animationFieldSelector, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        if (index < 0 || m_resultsViewport == nullptr) return;
        const QString field = m_animationFieldSelector->currentData().toString();
        if (field.startsWith(QStringLiteral("alpha."))) {
            m_resultsViewport->setWorkspaceMode(QStringLiteral("phaseFraction"));
        } else if (field == QStringLiteral("p") || field == QStringLiteral("p_rgh")) {
            m_resultsViewport->setWorkspaceMode(QStringLiteral("pressure"));
        } else if (field == QStringLiteral("U") || field.startsWith(QStringLiteral("U."))) {
            m_resultsViewport->setWorkspaceMode(QStringLiteral("velocity"));
        } else {
            // Eulerian phase energy/temperature fields are scalar result arrays,
            // not pressure or velocity. Give them their own selectable contour mode.
            m_resultsViewport->setWorkspaceMode(QStringLiteral("scalarField"));
        }
        (void)m_resultsViewport->selectField(field);
    });
    connect(m_timeSlider, &QSlider::valueChanged, this, [this](int index) {
        if (m_resultsViewport != nullptr) m_resultsViewport->selectTimeStep(index);
        updateTransientControls();
    });
    connect(m_playbackSpeed, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        const int speed = m_playbackSpeed->currentData().toInt();
        m_playbackTimer->setInterval(speed == 2 ? 1000 : speed == 0 ? 250 : 500);
    });
    updateTransientControls();
}

QWidget* PostProcessingWidget::animationControlsWidget() const
{
    return m_transientControls;
}

void PostProcessingWidget::setInitialCaseDirectory(const QString& directory)
{
    if (!directory.isEmpty() && m_casePath->text().isEmpty()) m_casePath->setText(directory);
    updateTransientControls();
}

void PostProcessingWidget::setSolverRunning(bool running)
{
    m_solverRunning = running;
    if (running) stopTransientPlayback();
    updateTransientControls();
}

void PostProcessingWidget::setDarkTheme(bool dark)
{
    m_plot->setPalette(palette()); m_plot->update();
    Q_UNUSED(dark);
}

void PostProcessingWidget::openReferenceValuesEditor()
{
    configureAndGenerateSetup(3);
}

void PostProcessingWidget::openReportDefinitionsEditor()
{
    configureAndGenerateSetup(1);
}

void PostProcessingWidget::openFlowRatesEditor()
{
    configureAndGenerateSetup(2);
}

void PostProcessingWidget::chooseCaseDirectory()
{
    const QString start = m_casePath->text().isEmpty() ? QDir::homePath() : m_casePath->text();
    const QString selected = QFileDialog::getExistingDirectory(this,
        QStringLiteral("Select OpenFOAM Case with postProcessing Data"), start,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!selected.isEmpty()) m_casePath->setText(selected);
}

void PostProcessingWidget::configureAndGenerateSetup(int initialTab)
{
    const QString caseDirectory = m_casePath->text().trimmed();
    if (caseDirectory.isEmpty() || !QFileInfo(caseDirectory).isDir()) {
        QMessageBox::information(this, QStringLiteral("M9 Setup"),
            QStringLiteral("Choose an existing OpenFOAM case directory first."));
        return;
    }
    using cfdworkbench::openfoam::OpenFoamPostProcessingSetup;
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Configure Foundation 14 Post-processing"));
    dialog.setMinimumWidth(760);
    dialog.resize(900, 720);
    auto* root = new QVBoxLayout(&dialog);
    auto* tabs = new QTabWidget(&dialog);
    tabs->setObjectName(QStringLiteral("postProcessingTaskTabs"));
    auto* samplingPage = new QWidget(tabs);
    auto* reportsPage = new QWidget(tabs);
    auto* flowRatesPage = new QWidget(tabs);
    auto* forcePage = new QWidget(tabs);
    auto* samplingForm = new QFormLayout(samplingPage);
    auto* reportsForm = new QFormLayout(reportsPage);
    auto* flowRatesForm = new QFormLayout(flowRatesPage);
    auto* forceForm = new QFormLayout(forcePage);
    tabs->addTab(samplingPage, QStringLiteral("Probes & Sampling"));
    tabs->addTab(reportsPage, QStringLiteral("Report Definitions"));
    tabs->addTab(flowRatesPage, QStringLiteral("Flow Rates"));
    tabs->addTab(forcePage, QStringLiteral("Force Coefficients & Reference Values"));
    tabs->setCurrentIndex(std::clamp(initialTab, 0, 3));
    root->addWidget(tabs, 1);

    auto* fields = new QLineEdit(QStringLiteral("p U"), &dialog);
    fields->setObjectName(QStringLiteral("m9Fields"));
    samplingForm->addRow(QStringLiteral("Fields for probes / volume statistics:"), fields);

    auto* probeLocations = new QPlainTextEdit(&dialog);
    probeLocations->setObjectName(QStringLiteral("m9ProbeLocations"));
    probeLocations->setMaximumHeight(62);
    probeLocations->setPlaceholderText(QStringLiteral("One x y z point per line, or separate points with semicolons. Leave blank to disable."));
    samplingForm->addRow(QStringLiteral("Point probe locations (m):"), probeLocations);

    auto* lineEnabled = new QCheckBox(QStringLiteral("Generate a uniform line sample"), &dialog);
    lineEnabled->setObjectName(QStringLiteral("m9EnableLineSample"));
    samplingForm->addRow(QStringLiteral("Line sampling:"), lineEnabled);
    auto* lineStart = new QLineEdit(QStringLiteral("0 0 0"), &dialog);
    auto* lineEnd = new QLineEdit(QStringLiteral("1 0 0"), &dialog);
    auto* linePoints = new QSpinBox(&dialog); linePoints->setRange(2, 100000); linePoints->setValue(100);
    samplingForm->addRow(QStringLiteral("Line start (x y z):"), lineStart);
    samplingForm->addRow(QStringLiteral("Line end (x y z):"), lineEnd);
    samplingForm->addRow(QStringLiteral("Line sample count:"), linePoints);

    auto* volumeEnabled = new QCheckBox(QStringLiteral("Calculate domain volume average and integral"), &dialog);
    volumeEnabled->setObjectName(QStringLiteral("m9EnableVolumeStats"));
    volumeEnabled->setChecked(initialTab == 1);
    reportsForm->addRow(QStringLiteral("Volume analysis:"), volumeEnabled);
    auto* surfacePatch = new QLineEdit(&dialog);
    surfacePatch->setPlaceholderText(QStringLiteral("e.g. walls — blank disables surface average/integral"));
    reportsForm->addRow(QStringLiteral("Surface patch:"), surfacePatch);
    auto* flowPatch = new QLineEdit(&dialog);
    flowPatch->setPlaceholderText(QStringLiteral("e.g. inlet — blank disables patch flux"));
    flowRatesForm->addRow(QStringLiteral("Flow-rate patch:"), flowPatch);
    auto* flowInletPatch = new QLineEdit(&dialog);
    auto* flowOutletPatch = new QLineEdit(&dialog);
    flowInletPatch->setPlaceholderText(QStringLiteral("e.g. inlet; used with outlet to calculate balance"));
    flowOutletPatch->setPlaceholderText(QStringLiteral("e.g. outlet; used with inlet to calculate balance"));
    flowRatesForm->addRow(QStringLiteral("Flow-balance inlet patch:"), flowInletPatch);
    flowRatesForm->addRow(QStringLiteral("Flow-balance outlet patch:"), flowOutletPatch);
    auto* flowField = new QLineEdit(QStringLiteral("U"), &dialog);
    flowRatesForm->addRow(QStringLiteral("Flow field (U = volume flow; phi/rhoPhi = solver flux):"), flowField);

    auto* pressureInlet = new QLineEdit(&dialog);
    pressureInlet->setPlaceholderText(QStringLiteral("e.g. inlet"));
    auto* pressureOutlet = new QLineEdit(&dialog);
    pressureOutlet->setPlaceholderText(QStringLiteral("e.g. outlet"));
    reportsForm->addRow(QStringLiteral("Pressure-drop inlet patch:"), pressureInlet);
    reportsForm->addRow(QStringLiteral("Pressure-drop outlet patch:"), pressureOutlet);
    auto* forcePatches = new QLineEdit(&dialog);
    forcePatches->setPlaceholderText(QStringLiteral("e.g. cylinder (space-separated); leave blank to disable"));
    forceForm->addRow(QStringLiteral("Force coefficient patches:"), forcePatches);

    auto* referenceDensity = new QLineEdit(QStringLiteral("1"), &dialog);
    auto* referenceVelocity = new QLineEdit(QStringLiteral("1"), &dialog);
    auto* referenceLength = new QLineEdit(QStringLiteral("1"), &dialog);
    auto* referenceArea = new QLineEdit(QStringLiteral("1"), &dialog);
    auto* dragDirection = new QLineEdit(QStringLiteral("1 0 0"), &dialog);
    auto* liftDirection = new QLineEdit(QStringLiteral("0 1 0"), &dialog);
    auto* pitchAxis = new QLineEdit(QStringLiteral("0 0 1"), &dialog);
    auto* centreOfRotation = new QLineEdit(QStringLiteral("0 0 0"), &dialog);
    forceForm->addRow(QStringLiteral("Reference density (kg/m³):"), referenceDensity);
    forceForm->addRow(QStringLiteral("Reference velocity (m/s):"), referenceVelocity);
    forceForm->addRow(QStringLiteral("Reference length (m):"), referenceLength);
    forceForm->addRow(QStringLiteral("Reference area (m²):"), referenceArea);
    forceForm->addRow(QStringLiteral("Drag direction:"), dragDirection);
    forceForm->addRow(QStringLiteral("Lift direction:"), liftDirection);
    forceForm->addRow(QStringLiteral("Pitch axis:"), pitchAxis);
    forceForm->addRow(QStringLiteral("Centre of rotation (m):"), centreOfRotation);
    auto* note = new QLabel(QStringLiteral(
        "Foundation 14 function objects are written to a separate M9 dictionary. Existing controlDict, functions and solver settings are not modified. "
        "For force coefficients, replace the reference values with your actual case values before generating."), &dialog);
    note->setWordWrap(true); note->setObjectName(QStringLiteral("m9SetupSafetyNote"));
    root->addWidget(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;

    OpenFoamPostProcessingSetup setup;
    setup.fields = parseFoamWords(fields->text());
    bool probesValid = false;
    setup.probe_locations = parseProbeLocations(probeLocations->toPlainText(), &probesValid);
    if (!probesValid) {
        QMessageBox::warning(this, QStringLiteral("Invalid Probe Coordinates"),
            QStringLiteral("Each probe must contain exactly three finite coordinates: x y z."));
        return;
    }
    setup.line_sampling_enabled = lineEnabled->isChecked();
    if (setup.line_sampling_enabled) {
        if (!parseVector3(lineStart->text(), setup.line_start) || !parseVector3(lineEnd->text(), setup.line_end)) {
            QMessageBox::warning(this, QStringLiteral("Invalid Line Coordinates"),
                QStringLiteral("Line start and end must each contain three finite coordinates: x y z."));
            return;
        }
        setup.line_points = static_cast<std::size_t>(linePoints->value());
    }
    setup.volume_statistics_enabled = volumeEnabled->isChecked();
    setup.surface_patch = surfacePatch->text().trimmed().toStdString();
    setup.flow_patch = flowPatch->text().trimmed().toStdString();
    setup.flow_inlet_patch = flowInletPatch->text().trimmed().toStdString();
    setup.flow_outlet_patch = flowOutletPatch->text().trimmed().toStdString();
    setup.flow_field = flowField->text().trimmed().toStdString();
    setup.pressure_inlet_patch = pressureInlet->text().trimmed().toStdString();
    setup.pressure_outlet_patch = pressureOutlet->text().trimmed().toStdString();
    setup.force_patches = parseFoamWords(forcePatches->text());
    const auto parsePositive = [](QLineEdit* editor, double& value) {
        bool ok = false; value = editor->text().trimmed().toDouble(&ok);
        return ok && std::isfinite(value) && value > 0.0;
    };
    if (!setup.force_patches.empty()) {
        if (!parsePositive(referenceDensity, setup.reference_density)
            || !parsePositive(referenceVelocity, setup.reference_velocity)
            || !parsePositive(referenceLength, setup.reference_length)
            || !parsePositive(referenceArea, setup.reference_area)
            || !parseVector3(dragDirection->text(), setup.drag_direction)
            || !parseVector3(liftDirection->text(), setup.lift_direction)
            || !parseVector3(pitchAxis->text(), setup.pitch_axis)
            || !parseVector3(centreOfRotation->text(), setup.centre_of_rotation)) {
            QMessageBox::warning(this, QStringLiteral("Invalid Force Coefficient References"),
                QStringLiteral("Force coefficient references must be positive finite numbers; directions and centre of rotation must each contain three finite coordinates."));
            return;
        }
    }
    const auto result = cfdworkbench::openfoam::writeOpenFoamPostProcessingSetup(fsPath(caseDirectory), setup);
    if (!result.valid) {
        QMessageBox::warning(this, QStringLiteral("M9 Setup Generation Failed"), qstr(result.error));
        m_status->setText(qstr(result.error));
        return;
    }
    m_status->setText(QStringLiteral("Generated %1 and %2. Existing solver dictionaries were preserved.")
        .arg(qstr(result.dictionary_file.filename().string()), qstr(result.runner_script.filename().string())));
}

void PostProcessingWidget::runConfiguredPostProcessing()
{
    const QString caseDirectory = m_casePath->text().trimmed();
    if (caseDirectory.isEmpty() || !QFileInfo(caseDirectory).isDir()) {
        QMessageBox::information(this, QStringLiteral("Run Post-processing"),
            QStringLiteral("Choose an existing OpenFOAM case first."));
        return;
    }
    const QString dictionary = QDir(caseDirectory).filePath(QStringLiteral("system/cfdworkbenchPostProcessingDict"));
    const QString runner = QDir(caseDirectory).filePath(QStringLiteral("system/cfdw-postprocess.sh"));
    if (!QFileInfo(dictionary).isFile() || !QFileInfo(runner).isFile()) {
        QMessageBox::information(this, QStringLiteral("Run Post-processing"),
            QStringLiteral("Generate the M9 function-object setup first."));
        return;
    }
    if (m_openFoamPanel == nullptr) {
        QMessageBox::warning(this, QStringLiteral("Run Post-processing"),
            QStringLiteral("The OpenFOAM backend panel is unavailable."));
        return;
    }
    QStringList arguments{QStringLiteral("-solver"), QStringLiteral("incompressibleFluid")};
    const int scope = m_timeScope->currentData().toInt();
    if (scope == 1) arguments << QStringLiteral("-latestTime");
    else if (scope == 2) {
        bool accepted = false;
        const QString range = QInputDialog::getText(this, QStringLiteral("OpenFOAM Time Range"),
            QStringLiteral("Enter a Foundation 14 time selector (for example 0:0.5 or 0.1,0.2,0.5):"),
            QLineEdit::Normal, QStringLiteral(":"), &accepted).trimmed();
        if (!accepted) return;
        if (range.isEmpty() || range.startsWith(QLatin1Char('-'))) {
            QMessageBox::warning(this, QStringLiteral("Invalid Time Range"),
                QStringLiteral("The time selector cannot be empty or begin with an option prefix."));
            return;
        }
        arguments << QStringLiteral("-time") << range;
    }
    m_status->setText(QStringLiteral("Starting Foundation 14 foamPostProcess…"));
    m_postProcessingPending = m_openFoamPanel->runPostProcessingUtility(caseDirectory, arguments);
    if (!m_postProcessingPending)
        m_status->setText(QStringLiteral("Post-processing was not started. Check the OpenFOAM Integration panel and environment."));
}

void PostProcessingWidget::loadCaseData()
{
    const auto casePath = fsPath(m_casePath->text());
    std::error_code pathError;
    if (casePath.empty() || !std::filesystem::is_directory(casePath, pathError) || pathError) {
        m_status->setText(QStringLiteral("Choose an accessible OpenFOAM case directory."));
        return;
    }
    m_dataset = {};
    m_dataset.case_directory = casePath;
    const auto loaded = cfdworkbench::openfoam::readOpenFoamPostProcessingTables(casePath);
    if (loaded.valid) m_dataset = loaded.data;
    else m_dataset.warnings.push_back(loaded.error);

    std::string logWarning;
    const auto logPath = casePath / ".cfdworkbench" / "foamRun.log";
    const bool logLoaded = cfdworkbench::openfoam::appendOpenFoamSolverLogTables(m_dataset, logPath, &logWarning);
    if (!logLoaded && !logWarning.empty()) m_dataset.warnings.push_back(logWarning);
    cfdworkbench::openfoam::appendPressureDropTable(m_dataset);
    cfdworkbench::openfoam::appendFlowBalanceTable(m_dataset);

    if (m_dataset.tables.empty()) {
        m_visibleTableIndices.clear(); m_tableSelector->clear();
        m_xColumnSelector->clear(); m_columnSelector->clear();
        m_dataGrid->clear(); m_dataGrid->setRowCount(0); m_dataGrid->setColumnCount(0);
        m_plot->setData({}, QString(), QString(), QStringLiteral("No post-processing data"));
        m_statistics->setText(QStringLiteral("No measurements are available; no values have been inferred."));
        QString message = loaded.error.empty() ? QStringLiteral("No post-processing tables or solver log samples were found.") : qstr(loaded.error);
        if (!logWarning.empty()) message += QStringLiteral(" %1").arg(qstr(logWarning));
        m_status->setText(message);
        return;
    }
    updateTableSelection();
    QString status = QStringLiteral("Loaded %1 actual result tables from %2 post-processing files (%3 bytes)%4.")
        .arg(static_cast<qulonglong>(m_dataset.tables.size()))
        .arg(static_cast<qulonglong>(m_dataset.files_scanned)).arg(static_cast<qulonglong>(m_dataset.bytes_read))
        .arg(logLoaded ? QStringLiteral(" plus the case-local foamRun.log") : QString());
    if (!m_dataset.warnings.empty()) status += QStringLiteral(" %1 warning(s); see the engineering report for details.").arg(m_dataset.warnings.size());
    if (m_dataset.scan_limit_reached) status += QStringLiteral(" Reader limits were reached; the dataset may be incomplete.");
    m_status->setText(status);
}

void PostProcessingWidget::updateTableSelection()
{
    m_visibleTableIndices.clear();
    const int filter = m_kindFilter->currentData().toInt();
    for (std::size_t i = 0; i < m_dataset.tables.size(); ++i) {
        if (filter < 0 || filter == static_cast<int>(m_dataset.tables[i].kind)) m_visibleTableIndices.push_back(i);
    }
    const QSignalBlocker blocker(m_tableSelector); m_tableSelector->clear();
    for (std::size_t i : m_visibleTableIndices) {
        const auto& table = m_dataset.tables[i];
        m_tableSelector->addItem(QStringLiteral("%1 — %2 rows").arg(qstr(table.name)).arg(table.rows.size()),
                                 static_cast<qulonglong>(i));
    }
    updatePlotAndStatistics();
}

void PostProcessingWidget::updatePlotAndStatistics()
{
    if (m_tableSelector->currentIndex() < 0) {
        m_xColumnSelector->clear(); m_columnSelector->clear();
        m_dataGrid->setRowCount(0); m_dataGrid->setColumnCount(0);
        m_plot->setData({}, QString(), QString(), QStringLiteral("No matching tables")); return;
    }
    const auto index = static_cast<std::size_t>(m_tableSelector->currentData().toULongLong());
    if (index >= m_dataset.tables.size()) return;
    const auto& table = m_dataset.tables[index];
    const QString previousX = m_xColumnSelector->currentText();
    const QString previousY = m_columnSelector->currentText();
    {
        const QSignalBlocker blocker(m_xColumnSelector); m_xColumnSelector->clear();
        for (std::size_t column = 0; column < table.columns.size(); ++column)
            m_xColumnSelector->addItem(qstr(table.columns[column]), static_cast<qulonglong>(column));
        int defaultX = m_xColumnSelector->findText(qstr(table.x_axis_label));
        if (defaultX < 0) defaultX = m_xColumnSelector->findText(QStringLiteral("Time"));
        if (defaultX < 0) defaultX = 0;
        const int preservedX = previousX.isEmpty() ? -1 : m_xColumnSelector->findText(previousX);
        if (m_xColumnSelector->count() > 0)
            m_xColumnSelector->setCurrentIndex(preservedX >= 0 ? preservedX : defaultX);
    }
    {
        const QSignalBlocker blocker(m_columnSelector); m_columnSelector->clear();
        const auto xData = m_xColumnSelector->currentData();
        const qulonglong xIndex = xData.isValid() ? xData.toULongLong() : 0ULL;
        for (std::size_t column = 0; column < table.columns.size(); ++column) {
            if (column == static_cast<std::size_t>(xIndex)) continue;
            m_columnSelector->addItem(qstr(table.columns[column]), static_cast<qulonglong>(column));
        }
        int preservedY = previousY.isEmpty() ? -1 : m_columnSelector->findText(previousY);
        if (preservedY < 0) preservedY = m_columnSelector->findText(QStringLiteral("Final residual"));
        // Prefer the final residual when plotting solver convergence; otherwise
        // select the first measured field rather than an unrelated time column.
        if (m_columnSelector->count() > 0)
            m_columnSelector->setCurrentIndex(preservedY >= 0 ? preservedY : 0);
    }
    updateDataGrid();
    if (m_columnSelector->count() == 0 || m_xColumnSelector->count() == 0) {
        m_statistics->setText(QStringLiteral("This table does not contain separate independent and dependent columns."));
        m_plot->setData({}, QString(), QString(), qstr(table.name)); return;
    }
    const auto xColumn = static_cast<std::size_t>(m_xColumnSelector->currentData().toULongLong());
    const auto yColumn = static_cast<std::size_t>(m_columnSelector->currentData().toULongLong());
    QVector<QPointF> points; points.reserve(static_cast<qsizetype>(table.rows.size()));
    for (const auto& row : table.rows)
        if (row.size() > std::max(xColumn, yColumn)
            && std::isfinite(row[xColumn]) && std::isfinite(row[yColumn]))
            points.push_back(QPointF(row[xColumn], row[yColumn]));
    m_plot->setData(points, qstr(table.columns[xColumn]), qstr(table.columns[yColumn]), qstr(table.name));
    const auto stats = cfdworkbench::openfoam::calculateColumnStatistics(table, yColumn, xColumn);
    m_statistics->setText(stats ? statisticsLabel(*stats, qstr(table.columns[yColumn]), qstr(table.columns[xColumn]))
                                : QStringLiteral("Statistics are unavailable for this column."));
}

void PostProcessingWidget::compareSelectedTimes()
{
    if (m_tableSelector->currentIndex() < 0 || m_columnSelector->currentIndex() < 0) {
        QMessageBox::information(this, QStringLiteral("Compare Time Samples"),
            QStringLiteral("Select a time-history table and a dependent quantity first."));
        return;
    }
    const auto index = static_cast<std::size_t>(m_tableSelector->currentData().toULongLong());
    if (index >= m_dataset.tables.size()) return;
    const auto& table = m_dataset.tables[index];
    const auto valueColumn = static_cast<std::size_t>(m_columnSelector->currentData().toULongLong());
    std::size_t timeColumn = table.columns.size();
    for (std::size_t column = 0; column < table.columns.size(); ++column)
        if (table.columns[column] == "Time" || table.columns[column] == "time") { timeColumn = column; break; }
    if (timeColumn == table.columns.size()) {
        QMessageBox::information(this, QStringLiteral("Compare Time Samples"),
            QStringLiteral("The selected table has no explicit Time column. Choose a transient probe, force, flow, residual or integration history."));
        return;
    }
    double minTime = std::numeric_limits<double>::infinity();
    double maxTime = -std::numeric_limits<double>::infinity();
    for (const auto& row : table.rows) if (row.size() > timeColumn && std::isfinite(row[timeColumn])) {
        minTime = std::min(minTime, row[timeColumn]); maxTime = std::max(maxTime, row[timeColumn]);
    }
    if (!std::isfinite(minTime) || !std::isfinite(maxTime) || minTime == maxTime) {
        QMessageBox::information(this, QStringLiteral("Compare Time Samples"),
            QStringLiteral("The selected table must contain at least two distinct simulation times."));
        return;
    }
    bool accepted = false;
    const double timeA = QInputDialog::getDouble(this, QStringLiteral("First Simulation Time"),
        QStringLiteral("Time A:"), minTime, minTime, maxTime, 8, &accepted);
    if (!accepted) return;
    const double timeB = QInputDialog::getDouble(this, QStringLiteral("Second Simulation Time"),
        QStringLiteral("Time B:"), maxTime, minTime, maxTime, 8, &accepted);
    if (!accepted) return;
    const auto comparison = cfdworkbench::openfoam::comparePostProcessingTimeSamples(
        table, valueColumn, timeA, timeB);
    if (!comparison) {
        QMessageBox::warning(this, QStringLiteral("Compare Time Samples"),
            QStringLiteral("Both requested times must match actual samples in the selected output file. No interpolation was performed."));
        return;
    }
    const QString message = QStringLiteral("%1\n\nTime A = %2\nValue A = %3\n\nTime B = %4\nValue B = %5\n\nDifference (B − A) = %6")
        .arg(qstr(table.columns[valueColumn])).arg(comparison->time_a, 0, 'g', 10)
        .arg(comparison->value_a, 0, 'g', 10).arg(comparison->time_b, 0, 'g', 10)
        .arg(comparison->value_b, 0, 'g', 10).arg(comparison->difference_b_minus_a, 0, 'g', 10);
    QMessageBox::information(this, QStringLiteral("Actual Result Time Comparison"), message);
}

void PostProcessingWidget::updateDataGrid()
{
    if (m_tableSelector->currentIndex() < 0) return;
    const auto index = static_cast<std::size_t>(m_tableSelector->currentData().toULongLong());
    if (index >= m_dataset.tables.size()) return;
    const auto& table = m_dataset.tables[index];
    const std::size_t count = std::min<std::size_t>(table.rows.size(), 2000U);
    m_dataGrid->clear(); m_dataGrid->setColumnCount(static_cast<int>(table.columns.size()));
    m_dataGrid->setRowCount(static_cast<int>(count));
    QStringList headers; for (const auto& column : table.columns) headers.push_back(qstr(column));
    m_dataGrid->setHorizontalHeaderLabels(headers);
    for (std::size_t row = 0; row < count; ++row)
        for (std::size_t column = 0; column < table.rows[row].size(); ++column) {
            auto* item = new QTableWidgetItem(QString::number(table.rows[row][column], 'g', 10));
            item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_dataGrid->setItem(static_cast<int>(row), static_cast<int>(column), item);
        }
}

void PostProcessingWidget::exportSelectedCsv()
{
    if (m_tableSelector->currentIndex() < 0) return;
    const auto index = static_cast<std::size_t>(m_tableSelector->currentData().toULongLong());
    if (index >= m_dataset.tables.size()) return;
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export Selected Data"),
        QStringLiteral("post-processing.csv"), QStringLiteral("CSV files (*.csv)"));
    if (path.isEmpty()) return;
    std::string error;
    if (!cfdworkbench::openfoam::writePostProcessingTableCsv(m_dataset.tables[index], fsPath(path), &error))
        QMessageBox::warning(this, QStringLiteral("CSV Export"), qstr(error));
    else m_status->setText(QStringLiteral("Exported %1").arg(path));
}

void PostProcessingWidget::exportAllCsv()
{
    if (m_dataset.tables.empty()) return;
    const QString folder = QFileDialog::getExistingDirectory(this, QStringLiteral("Export All Tables as CSV"), m_casePath->text());
    if (folder.isEmpty()) return;
    std::string error;
    if (!cfdworkbench::openfoam::writePostProcessingDatasetCsv(m_dataset, fsPath(folder), &error))
        QMessageBox::warning(this, QStringLiteral("CSV Export"), qstr(error));
    else m_status->setText(QStringLiteral("Exported %1 CSV tables to %2").arg(m_dataset.tables.size()).arg(folder));
}

void PostProcessingWidget::exportPlotImage()
{
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export Plot Image"),
        QStringLiteral("post-processing.png"), QStringLiteral("PNG image (*.png);;JPEG image (*.jpg)"));
    if (path.isEmpty()) return;
    if (!m_plot->grab().save(path)) QMessageBox::warning(this, QStringLiteral("Image Export"), QStringLiteral("The plot image could not be saved."));
    else m_status->setText(QStringLiteral("Exported plot image: %1").arg(path));
}

void PostProcessingWidget::exportHtmlReport()
{
    if (m_dataset.tables.empty()) return;
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export Engineering Report"),
        QStringLiteral("CFD_PostProcessing_Report.html"), QStringLiteral("HTML report (*.html)"));
    if (path.isEmpty()) return;
    std::string error;
    if (!cfdworkbench::openfoam::writePostProcessingHtmlReport(m_dataset, fsPath(path), &error))
        QMessageBox::warning(this, QStringLiteral("Report Export"), qstr(error));
    else m_status->setText(QStringLiteral("Exported HTML engineering report: %1").arg(path));
}

void PostProcessingWidget::startTransientPlayback()
{
    updateTransientControls();
    if (m_resultsViewport == nullptr || m_resultsViewport->timeStepCount() < 2) {
        m_transientStatus->setText(QStringLiteral("Load a transient OpenFOAM case with at least two result times in the Results viewport.")); return;
    }
    if (m_resultsViewport->currentTimeStep() >= m_resultsViewport->timeStepCount() - 1) m_resultsViewport->selectTimeStep(0);
    m_playbackTimer->start();
}

void PostProcessingWidget::stopTransientPlayback()
{
    m_playbackTimer->stop(); updateTransientControls();
}

void PostProcessingWidget::stepTransientPlayback(int direction)
{
    if (m_resultsViewport == nullptr || m_resultsViewport->timeStepCount() < 1) return;
    const int count = m_resultsViewport->timeStepCount();
    int next = m_resultsViewport->currentTimeStep() + direction;
    if (next < 0) next = 0;
    if (next >= count) { stopTransientPlayback(); next = count - 1; }
    m_resultsViewport->selectTimeStep(next); updateTransientControls();
}

void PostProcessingWidget::updateTransientControls()
{
    if (m_resultsViewport == nullptr) {
        m_timeSlider->setRange(0, 0);
        m_transientStatus->setText(QStringLiteral("Results viewport unavailable."));
        return;
    }

    const QStringList discoveredFields = m_resultsViewport->availableFields();
    QStringList desiredFields;
    for (const QString& field : discoveredFields) {
        if (field == QStringLiteral("p") || field == QStringLiteral("p_rgh")
            || field == QStringLiteral("U") || field.startsWith(QStringLiteral("alpha."))
            || field.startsWith(QStringLiteral("U.")) || field.startsWith(QStringLiteral("e."))
            || field.startsWith(QStringLiteral("T.")))
            desiredFields.append(field);
    }
    if (m_animationFieldSelector != nullptr) {
        QStringList existingFields;
        for (int i = 0; i < m_animationFieldSelector->count(); ++i)
            existingFields.append(m_animationFieldSelector->itemData(i).toString());
        if (existingFields != desiredFields) {
            const QString previous = m_resultsViewport->selectedField();
            const QSignalBlocker fieldBlocker(m_animationFieldSelector);
            m_animationFieldSelector->clear();
            for (const QString& field : desiredFields) {
                const QString label = field.startsWith(QStringLiteral("alpha."))
                    ? QStringLiteral("Volume fraction α — %1").arg(field)
                    : field == QStringLiteral("p") ? QStringLiteral("Pressure — p")
                    : field == QStringLiteral("p_rgh") ? QStringLiteral("Modified pressure — p_rgh")
                    : field == QStringLiteral("U") ? QStringLiteral("Velocity — |U|")
                    : field.startsWith(QStringLiteral("U.")) ? QStringLiteral("Phase velocity — %1").arg(field)
                    : field.startsWith(QStringLiteral("e.")) ? QStringLiteral("Phase internal energy — %1").arg(field)
                    : QStringLiteral("Phase temperature — %1").arg(field);
                m_animationFieldSelector->addItem(label, field);
            }
            int preferred = m_animationFieldSelector->findData(previous);
            if (preferred < 0 && m_animationFieldSelector->count() > 0) preferred = 0;
            if (preferred >= 0) m_animationFieldSelector->setCurrentIndex(preferred);
        }
        m_animationFieldSelector->setEnabled(!desiredFields.isEmpty());
    }

    const int count = m_resultsViewport->timeStepCount();
    const int selected = m_resultsViewport->currentTimeStep();
    const int current = std::max(0, selected);
    const QSignalBlocker blocker(m_timeSlider);
    m_timeSlider->setRange(0, std::max(0, count - 1));
    m_timeSlider->setValue(std::min(current, std::max(0, count - 1)));

    // The controls are reparented into MainWindow's Animation tab. They are
    // therefore not children of this widget any more; use the retained pointers
    // rather than findChild(), which silently returned null after reparenting.
    const bool playbackAvailable = count >= 2 && !m_solverRunning;
    if (m_previousTimeButton != nullptr) m_previousTimeButton->setEnabled(playbackAvailable && current > 0);
    if (m_playTimeButton != nullptr) m_playTimeButton->setEnabled(playbackAvailable);
    if (m_nextTimeButton != nullptr) m_nextTimeButton->setEnabled(playbackAvailable && current < count - 1);
    if (m_pauseTimeButton != nullptr) {
        m_pauseTimeButton->setEnabled(!m_solverRunning && m_playbackTimer != nullptr
                                      && m_playbackTimer->isActive());
    }
    m_timeSlider->setEnabled(playbackAvailable);
    if (m_playbackSpeed != nullptr) m_playbackSpeed->setEnabled(playbackAvailable);

    if (m_solverRunning) {
        if (count > 0) {
            m_transientStatus->setText(QStringLiteral(
                "Playback is disabled until calculation completes; live solver view displays the latest completed "
                "OpenFOAM time step (%1 of %2) while the next time step is calculated. The display updates "
                "when its complete fields are published.")
                .arg(current + 1).arg(count));
        } else {
            m_transientStatus->setText(QStringLiteral(
                "Solver running: waiting for the first complete pressure and velocity result time. "
                "The animation view will follow the most recently completed time step."));
        }
    } else if (count < 2) {
        m_transientStatus->setText(QStringLiteral("No transient sequence loaded (one or zero result times)."));
    } else {
        m_transientStatus->setText(QStringLiteral("Time step %1 of %2%3")
            .arg(current + 1).arg(count)
            .arg(m_playbackTimer != nullptr && m_playbackTimer->isActive()
                ? QStringLiteral(" — playing") : QString()));
    }
}
