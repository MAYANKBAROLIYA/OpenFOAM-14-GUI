#!/usr/bin/env python3
"""M17 regression guard for project-first monitors, live outputs and UI behavior."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(path: str) -> str:
    candidate = ROOT / path
    assert candidate.is_file(), f"missing source file: {path}"
    return candidate.read_text(encoding="utf-8")


def require(source: str, fragment: str, context: str) -> None:
    assert fragment in source, f"{context}: missing {fragment!r}"


main = read("src/app/main_window.cpp")
workflow = read("src/backends/openfoam/case_generation_workflow.cpp")
main_h = read("src/app/main_window.h")
tree = read("src/ui/simulation_tree_widget.cpp")
post = read("src/backends/openfoam/post_processing.cpp")
post_h = read("src/backends/openfoam/post_processing.h")
monitoring_ui = read("src/ui/solver_monitoring_widgets.cpp")
playback = read("src/ui/post_processing_widgets.cpp")
playback_h = read("src/ui/post_processing_widgets.h")
viewport = read("src/ui/results_viewport_vtk.cpp")
solution_dialog = read("src/ui/solution_controls_dialog.cpp")
control_dialog = read("src/ui/control_dict_dialog.cpp")
native_dialog = read("src/ui/openfoam_dictionary_dialog.cpp")
physics_dialog = read("src/ui/physics_setup_dialog.cpp")
physics_dialog_h = read("src/ui/physics_setup_dialog.h")
setup = read("src/core/project_simulation_setup.cpp")
setup_h = read("src/core/project_simulation_setup.h")
post_tests = read("tests/post_processing_tests.cpp")
core_tests = read("tests/core_tests.cpp")

# Unified monitor manager, including moment and user-defined Function Objects.
for fragment in (
    'QStringLiteral("Moment (Cm)")', 'momentMonitoringPanel',
    'QStringLiteral("monitorManager")', 'Configure Monitors / Reference Values',
    'projectUserFunctionObjects', 'custom_function_objects',
    'Patch-integrated forces and Cd / Cl / Cm histories',
):
    require(main + main_h + tree, fragment, "Monitor Manager UI")
require(monitoring_ui, 'normalized == QStringLiteral("Cm")', "Moment coefficient history")
require(monitoring_ui, 'data.force_coefficients', "Actual forceCoeffs result history")
require(main, 'QStringLiteral("Forces (N)")', "Dedicated dimensional force history tab")
require(main, 'm_forceComponentsMonitorWidget->setData(m_postProcessingDataset)',
        "Live force page refresh uses the newly scanned actual forces dataset")
require(monitoring_ui, 'Live forces (N)', "Force panel clearly identifies dimensional Newton histories")
# The dimensional forces file must be rescanned by the same live monitor cycle
# as the coefficient file, not only read once after solver completion.
poll_start = main.index('void MainWindow::pollPostProcessingData(bool finalPass)')
poll_end = main.index('void MainWindow::updateMonitoringWidgets()', poll_start)
poll_body = main[poll_start:poll_end]
require(poll_body, 'readOpenFoamPostProcessingTables(caseDirectory)',
        "Live polling rescans the dimensional forces.dat tables")
require(poll_body, 'window->m_postProcessingDataset = std::move(tables.data)',
        "Live polling publishes the newly read dimensional forces dataset")
require(main, 'm_monitoringTimer->setInterval(2000)',
        "Dimensional forces refresh on the same 2-second live monitor cycle as coefficients")

# Foundation 14 live function-object integration and safe custom dictionary validation.
for fragment in (
    'type forces;', 'type forceCoeffs;', 'pitchAxis ', 'magUInf ', 'lRef ', 'Aref ',
    'cfdworkbenchFunctionObjects', 'const std::string includeLine =',
    'installLiveFunctionObjects', 'validFunctionObjectEntries',
    'User-defined function objects have unbalanced dictionary delimiters',
):
    require(post, fragment, "Live OpenFOAM Function Objects")
require(post_h, 'install_live_function_objects', "Live Function Object setup API")
require(post_h, 'replace_existing_setup', "Backed-up monitor setup refresh API")
require(main, 'generationRequest.projectSetup = projectSetup', "Case generation passes project monitor settings to the shared workflow")
require(workflow, 'monitor.install_live_function_objects = true', "Shared workflow installs monitors for live solver output")
require(workflow, 'writeOpenFoamPostProcessingSetup(result.caseDirectory, postProcessing)', "Shared workflow writes the optional monitor dictionary")
require(setup_h, 'std::string custom_function_objects', "Project-level custom Function Objects")
require(setup, 'custom_function_objects=', "Custom Function Object persistence field")
require(setup, 'schema=8', "Project simulation setup schema including model-aware pressure field")
require(setup, 'if (schema == "7" || schema == "8") s.pressure_field = get("pressure_field")', "Schema-7/8 model-aware pressure field persistence")
require(core_tests, 'schema=6', "Backward-compatible schema-6 project loading")
require(setup, 'pressure_drop=', "Pressure-drop monitor persistence")
require(post_tests, 'invalidCustomResult', "Custom Function Object validation regression")
require(post_tests, 'unbalanced custom function-object', "Custom Function Object validation regression")
require(post_tests, 'liveCaseWithoutFunctions', "Creating functions{} in controlDict when absent")
require(core_tests, 'custom_function_objects', "Backward-compatible project serialization regression")

# Live result polling/refresh and animation controls must remain explicit and functional.
require(main, 'm_resultsViewport->autoRefreshInterval()', "Live discovery uses the user-selected result polling interval")
require(viewport, 'm_visualization->refreshTimer->setInterval(m_visualization->refreshIntervalSelector->currentData().toInt())', "Live VTK result refresh uses the selected interval")
require(viewport, 'resultsLiveUpdateInterval', "Live result update interval selector")
require(viewport, 'setAutoRefreshInterval(int intervalMs)', "Live refresh interval API")
require(viewport, 'autoRefreshIntervalChanged', "Discovery and reader timers share the selected interval")
require(viewport, 'setAutoRefresh(bool enabled)', "Live refresh control")
require(playback, 'transientPlaybackUiSyncTimer', "Transient UI time-list synchronization")
for fragment in (
    'startTransientPlayback()', 'stopTransientPlayback()', 'stepTransientPlayback(1)',
    'stepTransientPlayback(-1)', 'postProcessingPauseTime', 'postProcessingPlayTime',
    'setInterval(speed == 2 ? 1000 : speed == 0 ? 250 : 500)',
):
    require(playback, fragment, "Animation playback controls")
require(playback_h, 'm_transientUiSyncTimer', "Playback UI sync timer ownership")
for fragment in (
    'm_previousTimeButton', 'm_playTimeButton', 'm_pauseTimeButton', 'm_nextTimeButton',
    "The controls are reparented into MainWindow\'s Animation tab",
    'live solver view displays the latest completed',
):
    require(playback + playback_h, fragment, "Animation transport controls and live completed-step status")
require(main, 'Keep the Animation workspace accessible during a transient run',
        "Animation workspace remains accessible while solver is calculating")
require(main, 'displaying the most recently completed time and following subsequent written times',
        "Live results do not force the user out of the Animation workspace")

# Editors are resizable and support Apply without closing (Save still closes).
for source, name in (
    (solution_dialog, "fvSolution"),
    (control_dialog, "controlDict"),
    (native_dialog, "Native OpenFOAM dictionary"),
    (physics_dialog, "Physics / fvSchemes / boundary configuration"),
):
    if source == physics_dialog:
        require(source, 'setSizeGripEnabled(true)', f"{name} resizable dialog")
        require(source, 'setMinimumSize(620, 420)', f"{name} useful minimum size")
        require(source, 'QScrollArea', f"{name} scrollable pages")
        require(source, 'QStringLiteral("Apply")', f"{name} Apply action")
        require(source, 'm_applyHandler(configuration())', f"{name} Apply saves without closing")
    else:
        require(source, 'setSizeGripEnabled(true)', f"{name} resizable dialog")
        if name == "fvSolution":
            require(source, 'QGuiApplication::primaryScreen()', f"{name} adapts to the active display")
            require(source, 'availableGeometry()', f"{name} stays within the usable screen")
            require(source, 'fvSolutionGraphicalScrollArea', f"{name} graphical page scrolls vertically")
            require(source, 'graphicalScroll->setWidget(graphicalPage)', f"{name} puts controls inside the scroll area")
            require(source, 'setMinimumSize(minimumWidth, minimumHeight)', f"{name} uses a screen-aware minimum")
        else:
            require(source, 'setMinimumSize(620, 420)', f"{name} useful minimum size")
        require(source, 'QStringLiteral("Apply")', f"{name} Apply action")
        require(source, 'saveChanges()', f"{name} safe save function")
require(physics_dialog_h, 'void setApplyHandler(ApplyHandler handler)', "Physics editor Apply callback")
require(main, 'dialog.setApplyHandler', "Physics editor connected to active case writer")

# Pre-case project setup must remain available independently of an OpenFOAM case.
require(main, 'configureProjectSimulationSetup', "Project setup manager")
require(main, 'projectSimulationSetupTabs', "Project setup tabbed editor")
require(main, 'Inlet-to-outlet pressure-drop history', "Built-in pressure-drop monitor")
for fragment in ('projectGradientScheme', 'projectConvectionScheme', 'projectTurbulenceConvectionScheme',
                 'projectLaplacianScheme', 'projectInterpolationScheme', 'projectSnGradScheme',
                 'projectWallDistanceMethod'):
    require(main, fragment, "Pre-case fvSchemes configuration")
require(main, 'configureProjectSimulationSetup(1)', "fvSchemes routes to its focused pre-case project editor")
require(setup, 'gradient_scheme=', "fvSchemes project persistence")
require(setup, 'wall_distance_method=', "wall-distance method project persistence")
case_generator_dialog = read("src/ui/three_d_case_generator_dialog.cpp")
require(case_generator_dialog, 'result.convectionScheme = m_projectSetup.convection_scheme',
        "case generation consumes the saved project fvSchemes configuration")
require(case_generator_dialog, 'does not edit fvSchemes',
        "case generation dialog does not duplicate scheme editing")
require(main, 'setup.custom_function_objects = customFunctionObjects->toPlainText().toStdString()',
        "Custom Function Object persistence from editor")
require(main, 'QObject::connect(applyButton', "Project setup Apply action")
require(main, 'persisted independently of the generated case', "Project settings remain independently persisted")
require(main, 'native case files become authoritative', "Post-generation monitor dictionary edits remain native-file-owned")
require(main, 'configureProjectSimulationSetup(3)', "Monitor Manager remains available after case generation")

print("M17 monitor manager / UI / live results structure: passed")

# Project-level Solution, fvSchemes and Monitor tasks must open focused editors.
require(main, 'configureProjectSimulationSetup(1);', "fvSchemes task selects the fvSchemes editor (tab index 1)")
require(main, 'configureProjectSimulationSetup(3);', "Monitor task selects the Monitor editor (tab index 3)")
require(main, 'if (initialTab >= 0 && initialTab < tabs->count())', "Focused project setup opens only the selected editor page")
require(main, 'const bool saveMonitors = allPages || initialTab == 3;', "Focused Monitor editor persists project settings")
require(main, 'setup.force_coefficients = forceCoeffs->isChecked()', "Monitor settings persist in project metadata before generation")
require(main, 'void MainWindow::configureProjectSimulationSetup(int initialTab, bool forceProjectSettings)', "Project setup editor accepts focused scope and explicit pre-generation mode")
