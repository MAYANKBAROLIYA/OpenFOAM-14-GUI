#include "app/main_window.h"
#include "core/app_info.h"

#include <QAction>
#include <QApplication>
#include <QDebug>
#include <QDockWidget>
#include <QMenu>
#include <QPushButton>
#include <QMenuBar>
#include <QLabel>
#include <QStringList>
#include <QToolBar>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QSurfaceFormat>
#if CFDWORKBENCH_WITH_VTK
#include <QVTKOpenGLNativeWidget.h>
#endif

namespace {

int run_startup_smoke_test(MainWindow& window)
{
    QStringList errors = window.uiContractErrors();

    if (window.windowTitle().trimmed().isEmpty()) {
        errors.append(QStringLiteral("Window title is empty."));
    }
    if (window.width() <= 0 || window.height() <= 0) {
        errors.append(QStringLiteral("Initial window size is invalid."));
    }
    auto* saveProjectAction = window.findChild<QAction*>(QStringLiteral("actionSaveProject"));
    if (saveProjectAction == nullptr || saveProjectAction->isEnabled()) {
        errors.append(QStringLiteral("Save Project must be present and disabled when no project is open."));
    }
    auto* newProjectAction = window.findChild<QAction*>(QStringLiteral("actionNewProject"));
    if (newProjectAction == nullptr || !newProjectAction->isEnabled()) {
        errors.append(QStringLiteral("New Project action must be available at startup."));
    }

    window.show();
    QApplication::processEvents();

    if (!window.isVisible()) {
        errors.append(QStringLiteral("Main window did not become visible."));
    }
    const auto docks = window.findChildren<QDockWidget*>();
    for (auto* dock : docks) {
        if (window.dockWidgetArea(dock) == Qt::NoDockWidgetArea) {
            errors.append(QStringLiteral("Dock widget is not assigned to a dock area: %1")
                              .arg(dock->objectName()));
        }
        if (!dock->toggleViewAction()->isCheckable()) {
            errors.append(QStringLiteral("Dock visibility action is not checkable: %1")
                              .arg(dock->objectName()));
        }
    }

    // Exercise dock visibility, save/restore and Reset Layout, not just object existence.
    auto* simulationDock = window.findChild<QDockWidget*>(QStringLiteral("dockSimulationTree"));
    QAction* treeVisibilityAction = simulationDock != nullptr
        ? simulationDock->toggleViewAction() : nullptr;
    if (treeVisibilityAction != nullptr) {
        const bool wasChecked = treeVisibilityAction->isChecked();
        treeVisibilityAction->trigger();
        QApplication::processEvents();
        if (treeVisibilityAction->isChecked() == wasChecked) {
            errors.append(QStringLiteral("Dock visibility action did not toggle the Simulation Tree."));
        }
        treeVisibilityAction->trigger();
    }

    const QByteArray savedLayout = window.saveState(1);
    if (savedLayout.isEmpty()) {
        errors.append(QStringLiteral("Main window layout state could not be serialized."));
    } else {
        auto* propertiesDock = window.findChild<QDockWidget*>(QStringLiteral("dockProperties"));
        const Qt::DockWidgetArea originalArea = window.dockWidgetArea(propertiesDock);
        window.addDockWidget(Qt::LeftDockWidgetArea, propertiesDock);
        if (!window.restoreState(savedLayout, 1)) {
            errors.append(QStringLiteral("Saved dock layout could not be restored."));
        }
        QApplication::processEvents();
        if (window.dockWidgetArea(propertiesDock) != originalArea) {
            errors.append(QStringLiteral("Dock layout round-trip did not restore the Properties dock."));
        }

        auto* resetLayoutAction = window.findChild<QAction*>(QStringLiteral("actionResetLayout"));
        if (resetLayoutAction == nullptr) {
            errors.append(QStringLiteral("Reset Window Layout action is missing."));
        } else {
            window.addDockWidget(Qt::LeftDockWidgetArea, propertiesDock);
            resetLayoutAction->trigger();
            QApplication::processEvents();
            if (window.dockWidgetArea(propertiesDock) != Qt::RightDockWidgetArea) {
                errors.append(QStringLiteral("Reset Window Layout did not return Properties to the right dock area."));
            }
        }
    }

    auto* simulationTree = window.findChild<QTreeWidget*>(QStringLiteral("simulationTree"));
    auto* propertiesTitle = window.findChild<QLabel*>(QStringLiteral("propertiesTitle"));
    if (simulationTree != nullptr && propertiesTitle != nullptr
        && simulationTree->topLevelItemCount() > 0) {
        simulationTree->setCurrentItem(simulationTree->topLevelItem(0)->child(0));
        QApplication::processEvents();
        if (propertiesTitle->text() != QStringLiteral("Geometry")) {
            errors.append(QStringLiteral("Selecting a Simulation Tree item did not update the Properties panel."));
        }
        auto* primaryAction = window.findChild<QPushButton*>(QStringLiteral("propertiesPrimaryAction"));
        if (primaryAction == nullptr || primaryAction->text() != QStringLiteral("Import CAD Geometry")
            || !primaryAction->isEnabled()) {
            errors.append(QStringLiteral("Selecting Geometry did not expose the enabled CAD import workflow action."));
        }
        if (simulationTree->contextMenuPolicy() != Qt::CustomContextMenu) {
            errors.append(QStringLiteral("Simulation Tree does not expose contextual engineering actions."));
        }
        simulationTree->setCurrentItem(simulationTree->topLevelItem(0));
    } else {
        errors.append(QStringLiteral("Simulation Tree selection test could not be initialized."));
    }

    if (!window.restoreGeometry(window.saveGeometry())) {
        errors.append(QStringLiteral("Main window geometry save/restore round-trip failed."));
    }

    if (!errors.isEmpty()) {
        for (const auto& error : errors) {
            qCritical().noquote() << "UI contract failure:" << error;
        }
        return 2;
    }

    qInfo().noquote() << "Qt Widgets Phase 6 UI contract smoke test passed."
                      << "Window:" << window.windowTitle()
                      << "Docks:" << docks.size()
                      << "Menus:" << window.menuBar()->findChildren<QMenu*>(QString(), Qt::FindDirectChildrenOnly).size()
                      << "Toolbars:" << window.findChildren<QToolBar*>().size();
    return 0;
}

} // namespace

int main(int argc, char* argv[])
{
#if CFDWORKBENCH_WITH_VTK
    QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());
#endif
    QApplication application(argc, argv);

    const auto appName = cfdworkbench::core::application_name();
    const auto appVersion = cfdworkbench::core::application_version();
    QApplication::setApplicationName(
        QString::fromUtf8(appName.data(), static_cast<qsizetype>(appName.size())));
    QApplication::setApplicationVersion(
        QString::fromUtf8(appVersion.data(), static_cast<qsizetype>(appVersion.size())));
    QApplication::setOrganizationName(QStringLiteral("CFDWorkbench"));
    QApplication::setOrganizationDomain(QStringLiteral("local.cfdworkbench"));

    MainWindow mainWindow;
    if (application.arguments().contains(QStringLiteral("--self-test"))) {
        return run_startup_smoke_test(mainWindow);
    }

    mainWindow.show();
    return application.exec();
}
