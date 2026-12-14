#include "ui/results_viewport.h"

#include "backends/openfoam/visualization_case.h"

#include <QLabel>
#include <QFont>
#include <QVBoxLayout>
#include <QEvent>

// The no-VTK build still owns this state through std::unique_ptr. Define the
// otherwise opaque state type here so its destructor is complete in this TU.
struct ResultsViewport::VisualizationState {};

ResultsViewport::ResultsViewport(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("resultsViewport"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 24, 24, 24);
    auto* title = new QLabel(QStringLiteral("Embedded CFD Results Visualization"), this);
    title->setObjectName(QStringLiteral("resultsViewportTitle"));
    QFont heading = title->font();
    heading.setPointSize(16);
    heading.setBold(true);
    title->setFont(heading);
    auto* details = new QLabel(
        QStringLiteral("Native result rendering is not enabled because this build was configured without VTK.\n\n"
                       "Install a VTK 9.2+ x64 package built with Qt 6 and the same MSVC toolset as this application, "
                       "then configure with -DVTK_DIR=... -DCFDWORKBENCH_REQUIRE_VTK=ON.\n\n"
                       "The Geometry / Mesh viewport and all existing project workflows remain available."), this);
    details->setObjectName(QStringLiteral("resultsViewportUnavailableMessage"));
    details->setWordWrap(true);
    details->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    layout->addWidget(title);
    layout->addWidget(details);
    layout->addStretch(1);
}

ResultsViewport::~ResultsViewport() = default;

bool ResultsViewport::eventFilter(QObject* watched, QEvent* event)
{
    // Keep the no-VTK implementation link-complete while preserving QWidget's
    // normal event-filter behaviour. The VTK implementation has its own handler.
    return QWidget::eventFilter(watched, event);
}

bool ResultsViewport::loadOpenFoamCase(const QString&, QString* error)
{
    if (error != nullptr) {
        *error = QStringLiteral("This build does not include VTK. Configure the project with a Qt 6-enabled VTK 9.2+ package to load OpenFOAM results.");
    }
    return false;
}

bool ResultsViewport::loadOpenFoamCase(
    const QString&,
    const cfdworkbench::openfoam::VisualizationCaseInfo&,
    QString* error)
{
    // Keep the no-VTK implementation ABI-complete: MainWindow uses this
    // overload after asynchronously inspecting a case. A no-VTK build must
    // fail gracefully at runtime rather than leave an unresolved symbol.
    if (error != nullptr) {
        *error = QStringLiteral("This build does not include VTK. Configure the project with a Qt 6-enabled VTK 9.2+ package to load OpenFOAM results.");
    }
    return false;
}

void ResultsViewport::clearOpenFoamCase() {}
void ResultsViewport::refreshOpenFoamCase() {}
void ResultsViewport::setAutoRefresh(bool) {}
void ResultsViewport::setAutoRefreshInterval(int) {}
int ResultsViewport::autoRefreshInterval() const noexcept { return 1000; }
void ResultsViewport::setWorkspaceMode(const QString&) {}
void ResultsViewport::setDarkTheme(bool) {}
bool ResultsViewport::hasOpenFoamCase() const noexcept { return false; }
bool ResultsViewport::vtkVisualizationAvailable() noexcept { return false; }

int ResultsViewport::timeStepCount() const noexcept { return 0; }
int ResultsViewport::currentTimeStep() const noexcept { return -1; }
bool ResultsViewport::selectTimeStep(int) { return false; }
QStringList ResultsViewport::availableFields() const { return {}; }
QString ResultsViewport::selectedField() const { return {}; }
bool ResultsViewport::selectField(const QString&) { return false; }
