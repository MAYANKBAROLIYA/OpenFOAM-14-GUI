#pragma once

#include <QWidget>
#include <QString>
#include <QStringList>

namespace cfdworkbench::openfoam { struct VisualizationCaseInfo; }

#include <memory>

class ResultsViewport final : public QWidget {
    Q_OBJECT
public:
    explicit ResultsViewport(QWidget* parent = nullptr);
    ~ResultsViewport() override;

    // Read-only result loading: the only case-side artifact created is the
    // conventional empty .foam marker required by vtkOpenFOAMReader.
    [[nodiscard]] bool loadOpenFoamCase(const QString& caseDirectory, QString* error = nullptr);
    [[nodiscard]] bool loadOpenFoamCase(const QString& caseDirectory,
                                        const cfdworkbench::openfoam::VisualizationCaseInfo& inspection,
                                        QString* error = nullptr);
    void clearOpenFoamCase();
    void refreshOpenFoamCase();
    void setAutoRefresh(bool enabled);
    void setAutoRefreshInterval(int intervalMs);
    [[nodiscard]] int autoRefreshInterval() const noexcept;
    // Changes the shared reader/renderer presentation for the selected central workspace tab.
    void setWorkspaceMode(const QString& mode);
    void setDarkTheme(bool enabled);
    [[nodiscard]] bool hasOpenFoamCase() const noexcept;
    [[nodiscard]] int timeStepCount() const noexcept;
    [[nodiscard]] int currentTimeStep() const noexcept;
    [[nodiscard]] bool selectTimeStep(int index);
    [[nodiscard]] QStringList availableFields() const;
    [[nodiscard]] QString selectedField() const;
    [[nodiscard]] bool selectField(const QString& field);
    [[nodiscard]] static bool vtkVisualizationAvailable() noexcept;

signals:
    void autoRefreshIntervalChanged(int intervalMs);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct VisualizationState;
    void requestSnapshot(double requestedTime, bool requestLatest, bool refreshTimeList = false);
    void requestInternalRepresentation();

    std::unique_ptr<VisualizationState> m_visualization;
};
