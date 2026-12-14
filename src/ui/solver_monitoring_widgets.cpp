#include "ui/solver_monitoring_widgets.h"

#include "backends/openfoam/solver_monitoring.h"

#include <QColor>
#include <QFontMetrics>
#include <QFont>
#include <QLabel>
#include <QPainter>
#include <QPaintEvent>
#include <QPainterPath>
#include <QPen>
#include <QProgressBar>
#include <QSizePolicy>
#include <QTimer>
#include <QHBoxLayout>
#include <QVector>
#include <QStringList>
#include <QPointF>
#include <QPalette>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <map>
#include <limits>
#include <utility>
#include <vector>

namespace cfdworkbench::ui_detail {

struct PlotSeries {
    QString name;
    QVector<QPointF> points;
};

class HistoryPlotWidget final : public QWidget {
public:
    explicit HistoryPlotWidget(bool logarithmicY, QWidget* parent = nullptr)
        : QWidget(parent), m_logarithmicY(logarithmicY)
    {
        setMinimumHeight(190);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void setSeries(QVector<PlotSeries> series)
    {
        m_series = std::move(series);
        update();
    }

    void setEmptyText(const QString& value)
    {
        m_emptyText = value;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.fillRect(rect(), palette().color(QPalette::Base));

        const QRectF plotRect(55.0, 18.0, std::max(10, width() - 78), std::max(10, height() - 62));
        QVector<QVector<QPointF>> visible;
        double xMin = std::numeric_limits<double>::infinity();
        double xMax = -std::numeric_limits<double>::infinity();
        double yMin = std::numeric_limits<double>::infinity();
        double yMax = -std::numeric_limits<double>::infinity();
        for (const PlotSeries& series : m_series) {
            QVector<QPointF> points;
            for (const QPointF& point : series.points) {
                if (!std::isfinite(point.x()) || !std::isfinite(point.y())) continue;
                if (m_logarithmicY && point.y() <= 0.0) continue;
                points.push_back(point);
                xMin = std::min(xMin, point.x());
                xMax = std::max(xMax, point.x());
                const double y = m_logarithmicY ? std::log10(point.y()) : point.y();
                yMin = std::min(yMin, y);
                yMax = std::max(yMax, y);
            }
            visible.push_back(std::move(points));
        }

        if (!std::isfinite(xMin) || !std::isfinite(yMin)) {
            painter.setPen(palette().color(QPalette::PlaceholderText));
            painter.drawText(plotRect, Qt::AlignCenter | Qt::TextWordWrap, m_emptyText);
            painter.setPen(palette().color(QPalette::Mid));
            painter.drawRect(plotRect);
            return;
        }
        if (xMin == xMax) { xMin -= 0.5; xMax += 0.5; }
        if (yMin == yMax) {
            const double padding = std::max(0.5, std::abs(yMin) * 0.1);
            yMin -= padding;
            yMax += padding;
        } else {
            const double padding = (yMax - yMin) * 0.08;
            yMin -= padding;
            yMax += padding;
        }

        const QColor gridColor = palette().color(QPalette::Mid);
        painter.setPen(QPen(gridColor, 1.0, Qt::DotLine));
        for (int tick = 0; tick <= 4; ++tick) {
            const double fraction = static_cast<double>(tick) / 4.0;
            const double y = plotRect.bottom() - fraction * plotRect.height();
            painter.drawLine(QPointF(plotRect.left(), y), QPointF(plotRect.right(), y));
            const double value = yMin + fraction * (yMax - yMin);
            const QString label = m_logarithmicY
                ? QStringLiteral("1e%1").arg(value, 0, 'f', 1)
                : QString::number(value, 'g', 3);
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(QRectF(2.0, y - 9.0, 48.0, 18.0), Qt::AlignRight | Qt::AlignVCenter, label);
            painter.setPen(QPen(gridColor, 1.0, Qt::DotLine));
        }
        for (int tick = 0; tick <= 4; ++tick) {
            const double fraction = static_cast<double>(tick) / 4.0;
            const double x = plotRect.left() + fraction * plotRect.width();
            painter.drawLine(QPointF(x, plotRect.top()), QPointF(x, plotRect.bottom()));
            const double value = xMin + fraction * (xMax - xMin);
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(QRectF(x - 31.0, plotRect.bottom() + 5.0, 62.0, 16.0),
                             Qt::AlignHCenter | Qt::AlignTop, QString::number(value, 'g', 3));
            painter.setPen(QPen(gridColor, 1.0, Qt::DotLine));
        }
        painter.setPen(palette().color(QPalette::Mid));
        painter.drawRect(plotRect);

        for (qsizetype seriesIndex = 0; seriesIndex < visible.size(); ++seriesIndex) {
            const auto& points = visible[seriesIndex];
            if (points.isEmpty()) continue;
            const QColor color = QColor::fromHsv((205 + static_cast<int>(seriesIndex) * 67) % 360, 190, 205);
            painter.setPen(QPen(color, 1.7));
            QPainterPath path;
            bool first = true;
            for (const QPointF& point : points) {
                const double yValue = m_logarithmicY ? std::log10(point.y()) : point.y();
                const double xFraction = (point.x() - xMin) / (xMax - xMin);
                const double yFraction = (yValue - yMin) / (yMax - yMin);
                const QPointF mapped(plotRect.left() + xFraction * plotRect.width(),
                                     plotRect.bottom() - yFraction * plotRect.height());
                if (first) { path.moveTo(mapped); first = false; }
                else { path.lineTo(mapped); }
            }
            painter.drawPath(path);
            if (points.size() == 1) painter.drawEllipse(path.currentPosition(), 3.0, 3.0);
        }

        double legendX = plotRect.left();
        painter.setFont(QFont(painter.font().family(), 8));
        for (qsizetype i = 0; i < m_series.size(); ++i) {
            if (visible[i].isEmpty()) continue;
            const QColor color = QColor::fromHsv((205 + static_cast<int>(i) * 67) % 360, 190, 205);
            painter.setPen(QPen(color, 2.0));
            painter.drawLine(QPointF(legendX, height() - 15.0), QPointF(legendX + 13.0, height() - 15.0));
            painter.setPen(palette().color(QPalette::Text));
            const QString name = m_series[i].name;
            painter.drawText(QPointF(legendX + 17.0, height() - 11.0), name);
            legendX += 24.0 + QFontMetrics(painter.font()).horizontalAdvance(name);
            if (legendX > width() - 80.0) break;
        }
    }

private:
    bool m_logarithmicY = false;
    QString m_emptyText = QStringLiteral("No data has been reported by the solver yet.");
    QVector<PlotSeries> m_series;
};

} // namespace cfdworkbench::ui_detail

namespace {

QWidget* makePanelRoot(QWidget* parent, const QString& title, QLabel** summary,
                       cfdworkbench::ui_detail::HistoryPlotWidget** plot,
                       bool logarithmicY)
{
    auto* root = new QWidget(parent);
    auto* layout = new QVBoxLayout(root);
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(6);
    auto* heading = new QLabel(title, root);
    heading->setStyleSheet(QStringLiteral("font-weight: 600;"));
    *summary = new QLabel(root);
    (*summary)->setWordWrap(true);
    (*summary)->setTextInteractionFlags(Qt::TextSelectableByMouse);
    *plot = new cfdworkbench::ui_detail::HistoryPlotWidget(logarithmicY, root);
    layout->addWidget(heading);
    layout->addWidget(*summary);
    layout->addWidget(*plot, 1);
    return root;
}

QString number(double value)
{
    return QString::number(value, 'g', 5);
}

} // namespace

ResidualMonitorWidget::ResidualMonitorWidget(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* root = makePanelRoot(this, QStringLiteral("Final residual history (log scale)"),
                               &m_summary, &m_plot, true);
    layout->addWidget(root);
    setObjectName(QStringLiteral("residualMonitorPanel"));
    setData({});
}

void ResidualMonitorWidget::setData(const cfdworkbench::openfoam::SolverLogMonitoringData& data)
{
    std::map<std::string, QVector<QPointF>> byField;
    for (const auto& sample : data.residuals) {
        if (sample.final_residual > 0.0 && std::isfinite(sample.final_residual)) {
            byField[sample.field].push_back(QPointF(sample.time, sample.final_residual));
        }
    }
    QVector<cfdworkbench::ui_detail::PlotSeries> series;
    QStringList latest;
    for (const auto& entry : byField) {
        series.push_back({QString::fromStdString(entry.first), entry.second});
    }
    std::map<std::string, cfdworkbench::openfoam::ResidualSample> lastByField;
    for (const auto& sample : data.residuals) lastByField[sample.field] = sample;
    for (const auto& entry : lastByField) {
        latest.append(QStringLiteral("%1: %2 (iters %3)")
            .arg(QString::fromStdString(entry.first), number(entry.second.final_residual))
            .arg(entry.second.iterations));
    }
    m_plot->setEmptyText(QStringLiteral("No residual lines have been recognized yet. Start a solver that reports 'Solving for ... Initial residual ...'."));
    m_plot->setSeries(std::move(series));
    m_summary->setText(data.residuals.empty()
        ? QStringLiteral("Waiting for solver residual output. No values are inferred.")
        : QStringLiteral("%1 residual samples. Latest by field: %2")
              .arg(static_cast<qulonglong>(data.residuals.size())).arg(latest.join(QStringLiteral("   |   "))));
}

ForceMonitorWidget::ForceMonitorWidget(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* root = makePanelRoot(this, QStringLiteral("Force coefficient history"),
                               &m_summary, &m_plot, false);
    layout->addWidget(root);
    setObjectName(QStringLiteral("forceMonitoringPanel"));
    setData({});
}

void ForceMonitorWidget::setMetric(const QString& metric)
{
    const QString normalized = metric.trimmed();
    m_metric = (normalized == QStringLiteral("Cd") || normalized == QStringLiteral("Cl")
                || normalized == QStringLiteral("Cm")) ? normalized : QStringLiteral("all");
}

void ForceMonitorWidget::setData(const cfdworkbench::openfoam::PostProcessingMonitoringData& data)
{
    std::map<std::string, QVector<QPointF>> byObjectCd;
    std::map<std::string, QVector<QPointF>> byObjectCl;
    std::map<std::string, QVector<QPointF>> byObjectCm;
    for (const auto& sample : data.force_coefficients) {
        if (sample.cd) byObjectCd[sample.function_object].push_back(QPointF(sample.time, *sample.cd));
        if (sample.cl) byObjectCl[sample.function_object].push_back(QPointF(sample.time, *sample.cl));
        if (sample.cm) byObjectCm[sample.function_object].push_back(QPointF(sample.time, *sample.cm));
    }
    QVector<cfdworkbench::ui_detail::PlotSeries> series;
    if (m_metric == QStringLiteral("all") || m_metric == QStringLiteral("Cd")) {
        for (const auto& entry : byObjectCd) series.push_back({QString::fromStdString(entry.first + " Cd"), entry.second});
    }
    if (m_metric == QStringLiteral("all") || m_metric == QStringLiteral("Cl")) {
        for (const auto& entry : byObjectCl) series.push_back({QString::fromStdString(entry.first + " Cl"), entry.second});
    }
    if (m_metric == QStringLiteral("all") || m_metric == QStringLiteral("Cm")) {
        for (const auto& entry : byObjectCm) series.push_back({QString::fromStdString(entry.first + " Cm"), entry.second});
    }
    m_plot->setEmptyText(QStringLiteral("No %1 data detected in the actual forceCoeffs tables. Configure the matching OpenFOAM function object to provide this history.").arg(m_metric == QStringLiteral("all") ? QStringLiteral("force coefficient") : m_metric));
    m_plot->setSeries(std::move(series));
    if (data.force_coefficients.empty()) {
        QString message = QStringLiteral("Force coefficients unavailable. No values are estimated from pressure or velocity fields.");
        if (!data.warnings.empty()) {
            message += QStringLiteral("\nReader: %1").arg(QString::fromStdString(data.warnings.front()));
        }
        m_summary->setText(message);
    } else {
        const auto latestIterator = std::max_element(data.force_coefficients.begin(), data.force_coefficients.end(),
            [](const auto& left, const auto& right) { return left.time < right.time; });
        const auto& latest = *latestIterator;
        QStringList values;
        if (latest.cd) values.append(QStringLiteral("Cd = %1").arg(number(*latest.cd)));
        if (latest.cl) values.append(QStringLiteral("Cl = %1").arg(number(*latest.cl)));
        if (latest.cm) values.append(QStringLiteral("Cm = %1").arg(number(*latest.cm)));
        m_summary->setText(QStringLiteral("%1 samples; latest t = %2; %3; source: %4")
            .arg(static_cast<qulonglong>(data.force_coefficients.size()))
            .arg(number(latest.time), values.join(QStringLiteral(", ")),
                 QString::fromStdString(latest.function_object)));
    }
}

MassBalanceMonitorWidget::MassBalanceMonitorWidget(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* root = makePanelRoot(this, QStringLiteral("Continuity error history"),
                               &m_summary, &m_plot, false);
    layout->addWidget(root);
    setObjectName(QStringLiteral("massBalancePanel"));
    setData({}, {});
}

void MassBalanceMonitorWidget::setData(
    const cfdworkbench::openfoam::SolverLogMonitoringData& logData,
    const cfdworkbench::openfoam::PostProcessingMonitoringData& postData)
{
    QVector<cfdworkbench::ui_detail::PlotSeries> series;
    cfdworkbench::ui_detail::PlotSeries local{QStringLiteral("sum local"), {}};
    cfdworkbench::ui_detail::PlotSeries global{QStringLiteral("global"), {}};
    cfdworkbench::ui_detail::PlotSeries cumulative{QStringLiteral("cumulative"), {}};
    for (const auto& sample : logData.continuity) {
        local.points.push_back(QPointF(sample.time, sample.sum_local));
        global.points.push_back(QPointF(sample.time, sample.global));
        cumulative.points.push_back(QPointF(sample.time, sample.cumulative));
    }
    if (!local.points.isEmpty()) {
        series.push_back(std::move(local));
        series.push_back(std::move(global));
        series.push_back(std::move(cumulative));
    }
    m_plot->setEmptyText(QStringLiteral("No continuity-error lines have been reported by the solver yet."));
    m_plot->setSeries(std::move(series));

    QStringList information;
    if (!logData.continuity.empty()) {
        const auto& last = logData.continuity.back();
        information.append(QStringLiteral("t = %1: sum local = %2, global = %3, cumulative = %4")
            .arg(number(last.time), number(last.sum_local), number(last.global), number(last.cumulative)));
    } else {
        information.append(QStringLiteral("Continuity errors: waiting for solver output."));
    }
    const auto balance = cfdworkbench::openfoam::summarizeLatestBoundaryFlux(postData.boundary_flows);
    if (balance) {
        const QString quantity = balance->kind == cfdworkbench::openfoam::BoundaryFlowKind::MassFlowRate
            ? QStringLiteral("mass-flow")
            : (balance->kind == cfdworkbench::openfoam::BoundaryFlowKind::VolumetricFlux
                ? QStringLiteral("volumetric-flux") : QStringLiteral("boundary-flux"));
        information.append(QStringLiteral("Latest signed %1 imbalance = %2% at t = %3 (%4 patches)")
            .arg(quantity).arg(balance->relative_imbalance * 100.0, 0, 'f', 5)
            .arg(number(balance->time)).arg(balance->patch_count));
    } else {
        information.append(QStringLiteral("Boundary imbalance: not reported (requires synchronous named inlet and outlet surfaceFieldValue data)."));
    }
    if (!postData.warnings.empty()) {
        information.append(QStringLiteral("Reader: %1").arg(QString::fromStdString(postData.warnings.front())));
    }
    m_summary->setText(information.join(QLatin1Char('\n')));
}


CourantMonitorWidget::CourantMonitorWidget(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* root = makePanelRoot(this, QStringLiteral("Courant number history"),
                               &m_summary, &m_plot, false);
    layout->addWidget(root);
    setObjectName(QStringLiteral("courantMonitorPanel"));
    setData({});
}

void CourantMonitorWidget::setData(const cfdworkbench::openfoam::SolverLogMonitoringData& data)
{
    cfdworkbench::ui_detail::PlotSeries mean{QStringLiteral("Co mean"), {}};
    cfdworkbench::ui_detail::PlotSeries maximum{QStringLiteral("Co max"), {}};
    for (const auto& sample : data.courant) {
        mean.points.push_back(QPointF(sample.time, sample.mean));
        maximum.points.push_back(QPointF(sample.time, sample.maximum));
    }
    QVector<cfdworkbench::ui_detail::PlotSeries> series;
    if (!mean.points.isEmpty()) {
        series.push_back(std::move(mean));
        series.push_back(std::move(maximum));
    }
    m_plot->setEmptyText(QStringLiteral("No Courant Number mean/max records have been reported by this solver yet. Values are not inferred."));
    m_plot->setSeries(std::move(series));
    if (data.courant.empty()) {
        m_summary->setText(QStringLiteral("Courant history unavailable until the solver reports 'Courant Number mean: ... max: ...'."));
    } else {
        const auto& latest = data.courant.back();
        m_summary->setText(QStringLiteral("%1 actual samples; latest t = %2; mean Co = %3; max Co = %4")
            .arg(static_cast<qulonglong>(data.courant.size()))
            .arg(number(latest.time), number(latest.mean), number(latest.maximum)));
    }
}

ForceComponentsMonitorWidget::ForceComponentsMonitorWidget(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* root = makePanelRoot(this, QStringLiteral("Live forces (N) — actual pressure, viscous and porous forces"),
                               &m_summary, &m_plot, false);
    layout->addWidget(root);
    setObjectName(QStringLiteral("forceComponentsMonitorPanel"));
    setData({});
}

void ForceComponentsMonitorWidget::setData(
    const cfdworkbench::openfoam::PostProcessingDataset& data)
{
    QVector<cfdworkbench::ui_detail::PlotSeries> series;
    std::size_t matchingTables = 0;
    std::size_t samples = 0;
    const auto findColumn = [](const std::vector<std::string>& columns, const QString& sought) {
        for (std::size_t i = 0; i < columns.size(); ++i) {
            if (QString::fromStdString(columns[i]).compare(sought, Qt::CaseInsensitive) == 0)
                return static_cast<int>(i);
        }
        return -1;
    };
    const QStringList names = {
        QStringLiteral("Pressure Fx"), QStringLiteral("Pressure Fy"), QStringLiteral("Pressure Fz"),
        QStringLiteral("Viscous Fx"), QStringLiteral("Viscous Fy"), QStringLiteral("Viscous Fz"),
        QStringLiteral("Porous Fx"), QStringLiteral("Porous Fy"), QStringLiteral("Porous Fz")
    };
    std::map<QString, QVector<QPointF>> byComponent;
    for (const auto& table : data.tables) {
        if (table.kind != cfdworkbench::openfoam::PostProcessingDataKind::Force) continue;
        const int timeColumn = findColumn(table.columns, QStringLiteral("Time"));
        if (timeColumn < 0) continue;
        bool hasForceComponent = false;
        std::vector<int> componentColumns;
        componentColumns.reserve(static_cast<std::size_t>(names.size()));
        for (const QString& name : names) {
            const int column = findColumn(table.columns, name);
            componentColumns.push_back(column);
            hasForceComponent = hasForceComponent || column >= 0;
        }
        if (!hasForceComponent) continue;
        ++matchingTables;
        for (const auto& row : table.rows) {
            if (static_cast<std::size_t>(timeColumn) >= row.size()) continue;
            const double time = row[static_cast<std::size_t>(timeColumn)];
            if (!std::isfinite(time)) continue;
            for (std::size_t i = 0; i < componentColumns.size(); ++i) {
                const int column = componentColumns[i];
                if (column < 0 || static_cast<std::size_t>(column) >= row.size()) continue;
                const double value = row[static_cast<std::size_t>(column)];
                if (!std::isfinite(value)) continue;
                byComponent[QString::fromStdString(table.name) + QStringLiteral(" — ")
                    + names[static_cast<qsizetype>(i)] + QStringLiteral(" (N)")]
                    .push_back(QPointF(time, value));
                ++samples;
            }
        }
    }

    // OpenFOAM's `forces` object writes dimensional pressure, viscous and
    // optional porous vectors. Reconstruct the actual resultant independently
    // for each function object; do not combine separate patch groups or infer
    // Newtons from Cd/Cl.
    const auto resultants = cfdworkbench::openfoam::calculateResultantForces(data);
    for (const auto& sample : resultants) {
        const QString source = QString::fromStdString(sample.force_object);
        byComponent[source + QStringLiteral(" — Total Fx (N)")].push_back(QPointF(sample.time, sample.total[0]));
        byComponent[source + QStringLiteral(" — Total Fy (N)")].push_back(QPointF(sample.time, sample.total[1]));
        byComponent[source + QStringLiteral(" — Total Fz (N)")].push_back(QPointF(sample.time, sample.total[2]));
        byComponent[source + QStringLiteral(" — |F| (N)")].push_back(QPointF(sample.time, sample.magnitude));
    }
    for (auto& entry : byComponent) {
        series.push_back({entry.first, std::move(entry.second)});
    }
    m_plot->setEmptyText(QStringLiteral("No actual pressure/viscous force-vector tables found. Configure the Foundation 14 forces function object and run the case. Coefficient data alone is not substituted."));
    m_plot->setSeries(std::move(series));
    if (!resultants.empty()) {
        const auto latest = std::max_element(resultants.begin(), resultants.end(),
            [](const auto& left, const auto& right) { return left.time < right.time; });
        m_summary->setText(QStringLiteral(
            "%1 force table(s), %2 component samples.\n"
            "Actual resultant at t = %3: Fx = %4 N, Fy = %5 N, Fz = %6 N, |F| = %7 N.\n"
            "Source: %8 (pressure + viscous + porous where available).")
            .arg(static_cast<qulonglong>(matchingTables))
            .arg(static_cast<qulonglong>(samples))
            .arg(number(latest->time))
            .arg(number(latest->total[0]))
            .arg(number(latest->total[1]))
            .arg(number(latest->total[2]))
            .arg(number(latest->magnitude))
            .arg(QString::fromStdString(latest->force_object)));
    } else {
        m_summary->setText(samples == 0U
            ? QStringLiteral("Actual force unavailable: no complete pressure and viscous force-vector records were found. Run the `forces` function object; Cd/Cl coefficients are not converted into estimated forces.")
            : QStringLiteral("%1 force table(s), %2 component samples. Actual total force requires complete pressure and viscous X/Y/Z components in the same forces.dat record.")
                  .arg(static_cast<qulonglong>(matchingTables)).arg(static_cast<qulonglong>(samples)));
    }
}

FlowRateMonitorWidget::FlowRateMonitorWidget(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* root = makePanelRoot(this, QStringLiteral("Boundary flow-rate history"),
                               &m_summary, &m_plot, false);
    layout->addWidget(root);
    setObjectName(QStringLiteral("flowRateMonitorPanel"));
    setData({});
}

void FlowRateMonitorWidget::setData(const cfdworkbench::openfoam::PostProcessingMonitoringData& data)
{
    std::map<std::string, QVector<QPointF>> byPatch;
    for (const auto& sample : data.boundary_flows) {
        byPatch[sample.patch].push_back(QPointF(sample.time, sample.value));
    }
    QVector<cfdworkbench::ui_detail::PlotSeries> series;
    for (const auto& entry : byPatch) {
        series.push_back({QString::fromStdString(entry.first), entry.second});
    }
    m_plot->setEmptyText(QStringLiteral("No actual boundary flow tables were found. Configure the appropriate surfaceFieldValue flow function object and run the case."));
    m_plot->setSeries(std::move(series));
    if (data.boundary_flows.empty()) {
        m_summary->setText(QStringLiteral("Flow-rate history unavailable. No mass flow or volumetric flux is estimated from velocity fields."));
        return;
    }
    const auto& latest = *std::max_element(data.boundary_flows.begin(), data.boundary_flows.end(),
        [](const auto& a, const auto& b) { return a.time < b.time; });
    const QString unitKind = latest.kind == cfdworkbench::openfoam::BoundaryFlowKind::MassFlowRate
        ? QStringLiteral("mass-flow table")
        : (latest.kind == cfdworkbench::openfoam::BoundaryFlowKind::VolumetricFlux
            ? QStringLiteral("volumetric-flux table") : QStringLiteral("unclassified boundary-flow table"));
    m_summary->setText(QStringLiteral("%1 actual records; latest t = %2; %3 = %4; source patch/object: %5")
        .arg(static_cast<qulonglong>(data.boundary_flows.size()))
        .arg(number(latest.time), unitKind, number(latest.value), QString::fromStdString(latest.patch)));
}

SimulationProgressWidget::SimulationProgressWidget(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(10, 5, 10, 5);
    layout->setSpacing(16);

    m_state = new QLabel(QStringLiteral("Solver: Idle"), this);
    m_state->setObjectName(QStringLiteral("simulationSolverState"));
    m_state->setStyleSheet(QStringLiteral("font-weight: 600;"));
    m_time = new QLabel(QStringLiteral("Simulation time: —"), this);
    m_time->setObjectName(QStringLiteral("simulationPhysicalTime"));
    m_stepInfo = new QLabel(QStringLiteral("deltaT: —  |  time records: 0"), this);
    m_stepInfo->setObjectName(QStringLiteral("simulationTimeStepInfo"));
    m_elapsed = new QLabel(QStringLiteral("Elapsed: 00:00:00"), this);
    m_elapsed->setObjectName(QStringLiteral("simulationElapsedWallTime"));
    m_progress = new QProgressBar(this);
    m_progress->setObjectName(QStringLiteral("simulationTimeProgress"));
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    m_progress->setFormat("—");
    m_progress->setMinimumWidth(130);
    m_progressText = new QLabel(QStringLiteral("Progress uses the configured time bounds; it is not a convergence measure."), this);
    m_progressText->setObjectName(QStringLiteral("simulationProgressExplanation"));
    m_progressText->setWordWrap(true);
    m_progressText->setVisible(false);

    layout->addWidget(m_state);
    layout->addWidget(m_time);
    layout->addWidget(m_stepInfo);
    layout->addWidget(m_elapsed);
    layout->addWidget(m_progress, 1);

    m_elapsedTimer = new QTimer(this);
    m_elapsedTimer->setObjectName(QStringLiteral("simulationElapsedWallClockTimer"));
    m_elapsedTimer->setInterval(1000);
    connect(m_elapsedTimer, &QTimer::timeout, this, [this]() {
        if (!m_elapsedClock.isValid() || m_elapsed == nullptr) return;
        const qint64 seconds = m_elapsedClock.elapsed() / 1000;
        const qint64 hours = seconds / 3600;
        const qint64 minutes = (seconds % 3600) / 60;
        const qint64 remaining = seconds % 60;
        m_elapsed->setText(QStringLiteral("Elapsed: %1:%2:%3")
            .arg(hours, 2, 10, QLatin1Char('0'))
            .arg(minutes, 2, 10, QLatin1Char('0'))
            .arg(remaining, 2, 10, QLatin1Char('0')));
    });
    setObjectName(QStringLiteral("simulationProgressPanel"));
}

void SimulationProgressWidget::setState(const QString& state)
{
    m_state->setText(QStringLiteral("Solver: %1").arg(state));
    const bool active = state.contains(QStringLiteral("starting"), Qt::CaseInsensitive)
        || state.contains(QStringLiteral("running"), Qt::CaseInsensitive);
    const bool terminal = state.contains(QStringLiteral("completed"), Qt::CaseInsensitive)
        || state.contains(QStringLiteral("failed"), Qt::CaseInsensitive)
        || state.contains(QStringLiteral("stopped"), Qt::CaseInsensitive)
        || state.contains(QStringLiteral("idle"), Qt::CaseInsensitive);
    if (active && !m_elapsedClock.isValid()) {
        m_elapsedClock.start();
        if (m_elapsed != nullptr) m_elapsed->setText(QStringLiteral("Elapsed: 00:00:00"));
        if (m_elapsedTimer != nullptr) m_elapsedTimer->start();
    } else if (terminal && m_elapsedClock.isValid()) {
        if (m_elapsedTimer != nullptr) m_elapsedTimer->stop();
        m_elapsedClock.invalidate();
    }
    if (state.contains(QStringLiteral("completed"), Qt::CaseInsensitive)) {
        m_progress->setRange(0, 100);
        m_progress->setValue(100);
        m_progress->setFormat(QStringLiteral("Completed"));
    } else if (state.contains(QStringLiteral("failed"), Qt::CaseInsensitive)) {
        m_progress->setRange(0, 100);
        m_progress->setFormat(QStringLiteral("Failed"));
    } else if (state.contains(QStringLiteral("stopped"), Qt::CaseInsensitive)) {
        m_progress->setRange(0, 100);
        m_progress->setFormat(QStringLiteral("Stopped"));
    } else if (active) {
        m_progress->setRange(0, 0);
        m_progress->setFormat(QStringLiteral("Running"));
    } else {
        m_progress->setRange(0, 100);
        m_progress->setValue(0);
        m_progress->setFormat(QStringLiteral("Idle"));
    }
}

void SimulationProgressWidget::setTime(double currentTime, double startTime,
                                       double endTime, bool bounded)
{
    m_time->setText(QStringLiteral("Simulation time: %1%2")
        .arg(number(currentTime))
        .arg(bounded ? QStringLiteral(" / %1").arg(number(endTime)) : QString()));
    if (bounded && std::isfinite(startTime) && std::isfinite(endTime) && endTime > startTime) {
        const double fraction = std::clamp((currentTime - startTime) / (endTime - startTime), 0.0, 1.0);
        m_progress->setRange(0, 100);
        m_progress->setValue(static_cast<int>(std::lround(fraction * 100.0)));
        m_progress->setFormat(QStringLiteral("%p% — controlDict time estimate"));
        m_progressText->setText(QStringLiteral("Estimated time progress only. Residual convergence and successful completion are monitored separately."));
    } else {
        m_progress->setRange(0, 0);
        m_progress->setFormat(QStringLiteral("Running — end time not known"));
        m_progressText->setText(QStringLiteral("No bounded end-time estimate is available in controlDict."));
    }
}

void SimulationProgressWidget::setStepInfo(
    std::size_t updatesObserved, std::optional<double> latestIncrement)
{
    const QString increment = latestIncrement && std::isfinite(*latestIncrement)
        ? number(*latestIncrement) : QStringLiteral("—");
    m_stepInfo->setText(QStringLiteral("deltaT: %1  |  solver time records observed: %2")
        .arg(increment).arg(static_cast<qulonglong>(updatesObserved)));
}
