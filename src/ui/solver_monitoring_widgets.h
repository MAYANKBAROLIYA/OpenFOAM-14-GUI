#pragma once

#include <QWidget>
#include <QElapsedTimer>

#include "backends/openfoam/post_processing.h"

#include <cstddef>
#include <optional>

class QLabel;
class QString;
class QProgressBar;
class QTimer;

namespace cfdworkbench::openfoam {
struct SolverLogMonitoringData;
struct PostProcessingMonitoringData;
}

namespace cfdworkbench::ui_detail {
class HistoryPlotWidget;
}

class ResidualMonitorWidget final : public QWidget {
public:
    explicit ResidualMonitorWidget(QWidget* parent = nullptr);
    void setData(const cfdworkbench::openfoam::SolverLogMonitoringData& data);

private:
    QLabel* m_summary = nullptr;
    cfdworkbench::ui_detail::HistoryPlotWidget* m_plot = nullptr;
};

class ForceMonitorWidget final : public QWidget {
public:
    explicit ForceMonitorWidget(QWidget* parent = nullptr);
    void setData(const cfdworkbench::openfoam::PostProcessingMonitoringData& data);
    void setMetric(const QString& metric); // "Cd", "Cl", "Cm" or "all"

private:
    QString m_metric = QStringLiteral("all");
    QLabel* m_summary = nullptr;
    cfdworkbench::ui_detail::HistoryPlotWidget* m_plot = nullptr;
};

class MassBalanceMonitorWidget final : public QWidget {
public:
    explicit MassBalanceMonitorWidget(QWidget* parent = nullptr);
    void setData(const cfdworkbench::openfoam::SolverLogMonitoringData& logData,
                 const cfdworkbench::openfoam::PostProcessingMonitoringData& postData);

private:
    QLabel* m_summary = nullptr;
    cfdworkbench::ui_detail::HistoryPlotWidget* m_plot = nullptr;
};


class CourantMonitorWidget final : public QWidget {
public:
    explicit CourantMonitorWidget(QWidget* parent = nullptr);
    void setData(const cfdworkbench::openfoam::SolverLogMonitoringData& data);

private:
    QLabel* m_summary = nullptr;
    cfdworkbench::ui_detail::HistoryPlotWidget* m_plot = nullptr;
};

class ForceComponentsMonitorWidget final : public QWidget {
public:
    explicit ForceComponentsMonitorWidget(QWidget* parent = nullptr);
    void setData(const cfdworkbench::openfoam::PostProcessingDataset& data);

private:
    QLabel* m_summary = nullptr;
    cfdworkbench::ui_detail::HistoryPlotWidget* m_plot = nullptr;
};

class FlowRateMonitorWidget final : public QWidget {
public:
    explicit FlowRateMonitorWidget(QWidget* parent = nullptr);
    void setData(const cfdworkbench::openfoam::PostProcessingMonitoringData& data);

private:
    QLabel* m_summary = nullptr;
    cfdworkbench::ui_detail::HistoryPlotWidget* m_plot = nullptr;
};

class SimulationProgressWidget final : public QWidget {
public:
    explicit SimulationProgressWidget(QWidget* parent = nullptr);
    void setState(const QString& state);
    void setTime(double currentTime, double startTime, double endTime, bool bounded);
    void setStepInfo(std::size_t updatesObserved, std::optional<double> latestIncrement);

private:
    QLabel* m_state = nullptr;
    QLabel* m_time = nullptr;
    QLabel* m_stepInfo = nullptr;
    QLabel* m_elapsed = nullptr;
    QTimer* m_elapsedTimer = nullptr;
    QElapsedTimer m_elapsedClock;
    QLabel* m_progressText = nullptr;
    QProgressBar* m_progress = nullptr;
};
