#!/usr/bin/env python3
"""M7 acceptance guard for tabbed Fluent-style workspace and Foundation 14 setup."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]


def read(path: str) -> str:
    file = ROOT / path
    if not file.is_file():
        raise AssertionError(f"missing required source file: {path}")
    return file.read_text(encoding="utf-8")


def require(source: str, token: str, reason: str) -> None:
    if token not in source:
        raise AssertionError(f"{reason}: missing {token!r}")


main = read("src/app/main_window.cpp")
main_h = read("src/app/main_window.h")
tree = read("src/ui/simulation_tree_widget.cpp")
viewport_h = read("src/ui/results_viewport.h")
viewport_vtk = read("src/ui/results_viewport_vtk.cpp")
viewport_stub = read("src/ui/results_viewport_stub.cpp")
monitor_h = read("src/ui/solver_monitoring_widgets.h")
monitor_cpp = read("src/ui/solver_monitoring_widgets.cpp")
monitor_data_h = read("src/backends/openfoam/solver_monitoring.h")
monitor_data_cpp = read("src/backends/openfoam/solver_monitoring.cpp")
control_h = read("src/ui/control_dict_dialog.h")
control_cpp = read("src/ui/control_dict_dialog.cpp")
post_processing = read("src/ui/post_processing_widgets.cpp")
openfoam_panel = read("src/ui/openfoam_panel.cpp")
wsl_runner = read("src/backends/openfoam/wsl_process_runner.cpp")
solution_h = read("src/ui/solution_controls_dialog.h")
solution_cpp = read("src/ui/solution_controls_dialog.cpp")
physics_dialog = read("src/ui/physics_setup_dialog.cpp")
engineering_dialog = read("src/ui/engineering_model_setup_dialog.cpp")
cmake = read("CMakeLists.txt")

# Layout: single central tab workspace; bottom exactly Console and Progress.
for tab in ("Geometry / Mesh", "Pressure", "Velocity", "Velocity Components", "Vectors (Beta)",
            "Streamlines (Beta)", "Residuals", "Drag", "Lift", "Force Components", "Continuity", "Flow Rates",
            "Courant Number", "Data Reports", "Animation"):
    require(main, f'QStringLiteral("{tab}")', f"Central workspace tab {tab}")
for token in ("bottomConsoleProgressPanel", "dockConsoleProgress", "Simulation Progress",
              "dockSimulationTree", "dockProperties", "dockOpenFoamIntegration"):
    require(main, token, "Main window layout contract")
if any(old in main for old in ("dockResiduals", "dockForceMonitoring", "dockMassBalance", "dockPostProcessing", "m_bottomTabs", "bottomConsoleProgressTabs")):
    raise AssertionError("Residual/force/continuity/post-processing must not remain separate bottom docks")
require(main, "m_bottomPanel->layout()->indexOf(m_simulationProgressWidget) < 0", "Console and Simulation Progress are visible together")
require(main, "saveState(3)", "Dock state version is bumped for redesigned layout")
require(main, "restoreState(state, 3)", "Old saved layouts must not override the new workspace")
require(main, "setMinimumHeight(145)", "Compact bottom dock minimum size")
require(main, "setMaximumHeight(340)", "Compact bottom dock maximum size")
require(main_h, "CourantMonitorWidget* m_courantMonitorWidget", "Courant monitor page owner")
require(main_h, "FlowRateMonitorWidget* m_flowRateMonitorWidget", "Flow-rate page owner")
require(main_h, "ForceComponentsMonitorWidget* m_forceComponentsMonitorWidget", "Force components page owner")
require(main_h, "ForceComponentsMonitorWidget* m_forceComponentsMonitorWidget", "Force component page owner")

# Shared result reader with independently selected views and contextual controls.
for token in ("setWorkspaceMode", "workspaceMode", "pressureMode", "velocityMode",
              "componentMode", "vectorMode", "streamlineMode", "vectorControlsWidget",
              "streamlineControlsWidget", "seedControlsWidget", "contourControlsWidget",
              "rangeControlsWidget", "refreshTimer->setInterval(m_visualization->refreshIntervalSelector->currentData().toInt())",
              "configureFieldSelectorForMode", "Pressure field:", "Modified pressure p_rgh",
              "GetNumberOfComponents() != 1", "finiteScalarRange", "will not substitute another field"):
    require(viewport_vtk, token, "VTK central result-view behaviour")
for source in (viewport_h, viewport_stub):
    require(source, "setWorkspaceMode", "ResultsViewport API parity")
require(viewport_vtk, "autoRefreshCheck->setChecked(false)", "Manual time selection disables Follow Latest")
require(viewport_vtk, 'QGroupBox(QStringLiteral("Vectors (Beta)")', "Vectors feature is visibly marked Beta")
require(viewport_vtk, 'QGroupBox(QStringLiteral("Streamlines (Beta)")', "Streamlines feature is visibly marked Beta")
require(main, 'Create CAD Mesh Workspace (ShipMesher — Beta)', "ShipMesher action is visibly marked Beta")
require(main, "BETA:", "Beta ShipMesher tooltip explains the experimental status")
require(read("docs/USER_MANUAL.md"), "separate case directory for every independent simulation configuration", "Manual documents isolated cases for independent runs")
require(main, "setAutoRefresh(solverActiveNow)", "Live result following follows the actual solver-running state when first results attach")
require(main, "m_resultsViewport->setAutoRefresh(false)", "Live result following stops at solver completion")
require(main, "loadOpenFoamCase(caseDirectory", "Run calculation binds visualization to the selected case")
require(main, "liveResultsDiscoveryTimer", "First live result directory is discovered independently of slow report polling")
require(main, "m_resultsViewport->autoRefreshInterval()", "First live result discovery follows the user-configured polling interval")
require(main, "autoRefreshIntervalChanged", "Results refresh interval changes also update first-result discovery cadence")
require(viewport_vtk, "hasLoadedSnapshot", "Repeated polling does not re-read an unchanged result time")
require(viewport_vtk, "vtkBandedPolyDataContourFilter", "Filled contours use a real banded contour filter")
require(viewport_vtk, "SetScalarModeToValue", "Filled contour bands retain physical scalar values")
require(viewport_vtk, "GenerateContourEdgesOff", "Filled contour view renders bands rather than a line-only overlay")
require(viewport_vtk, "bandedContourMapper->SetScalarModeToUseCellData", "Band mapper uses actual band cell scalars")
require(viewport_vtk, "readOpenFoamSnapshot(nativeMarker, inspection.info.latest_time", "Follow Latest reads the newest real written timestep in the background worker")
require(viewport_vtk, "if (!hasCheckedPatch)", "Invalid patch-only selection is rejected before the loading state is acquired")
require(viewport_vtk, "if (!hasCheckedPatch)", "Patch-only rendering requires a selected patch before starting a read")
require(main, "actionOpenInParaView", "ParaView external post-processing action")
toolbar = main.split("void MainWindow::createToolBar()", 1)[1].split("void MainWindow::createDockWidgets()", 1)[0]
require(toolbar, "QStringLiteral(\"actionOpenInParaView\")", "ParaView action is present in the main toolbar")
require(main, "m_resultsViewport->hide();", "The unattached ResultsViewport is hidden on startup")
require(main, "Ctrl+Shift+V", "ParaView has a direct keyboard shortcut")
require(main, "paraFoam", "ParaView launches through Foundation 14 paraFoam")
require(main, "Prefer the active simulation/configuration case", "ParaView opens the active final case without unnecessary rebrowsing")

# Actual monitoring sources: no fabricated Courant or flow-rate history.
for token in ("CourantSample", "std::vector<CourantSample> courant"):
    require(monitor_data_h, token, "Courant data contract")
require(monitor_data_cpp, "Courant\\s+Number\\s+mean", "Courant parser reads actual OpenFOAM log records")
require(monitor_cpp, "CourantMonitorWidget::setData", "Courant monitor page")
require(monitor_cpp, "FlowRateMonitorWidget::setData", "Flow-rate monitor page")
require(monitor_cpp, "Values are not inferred", "Unavailable Courant data is not fabricated")
require(monitor_cpp, "No mass flow or volumetric flux is estimated", "Unavailable flow data is not fabricated")
require(monitor_cpp, "simulationElapsedWallTime", "Elapsed wall-clock time display")
require(monitor_cpp, "simulationPhysicalTime", "Physical simulation time display")
require(monitor_cpp, "simulationTimeStepInfo", "Actual deltaT display")
require(monitor_cpp, "ForceComponentsMonitorWidget::setData", "Force components use actual OpenFOAM output tables")
require(monitor_cpp, "Pressure Fx", "Pressure force components remain distinguishable")
require(monitor_cpp, "Viscous Fx", "Viscous force components remain distinguishable")
require(monitor_cpp, "ForceComponentsMonitorWidget::setData", "Force components must use actual OpenFOAM forces tables")
require(monitor_cpp, "Pressure Fx", "Pressure force components must be reported independently")
require(monitor_cpp, "Viscous Fx", "Viscous force components must be reported independently")

# Foundation 14 controlDict: independent Run / Time Controls task + native mode.
for token in ("controlDictDialog", "solver", "startFrom", "startTime", "stopAt", "endTime",
              "deltaT", "adjustTimeStep", "maxCo", "maxDeltaT", "writeControl",
              "writeInterval", "purgeWrite", "writeFormat", "writePrecision",
              "writeCompression", "timeFormat", "timePrecision", "runTimeModifiable",
              "controlDictNativeEditor", "QSaveFile", "backups"):
    require(control_cpp, token, "Foundation 14 controlDict editor")
require(control_h, "ControlDictDialog", "controlDict editor class")
require(main, "configureRunTimeControls()", "Dedicated Run / Time Controls action")
require(main, "actionRunTimeControls", "Dedicated Run / Time Controls menu action")
require(main, "openFlowRatesEditor()", "Separate flow-rate report configuration action")
require(main, "No OpenFOAM case has been generated yet. Configure the project-level time controls now", "controlDict uses project-first setup before case generation")
require(main, "No geometry or mesh is loaded yet. Import geometry and generate a mesh before configuring patch-dependent physics", "Physics editor does not request an OpenFOAM case when no mesh exists")
require(main, "A native OpenFOAM dictionary can be edited after a case exists", "Native dictionaries do not trigger implicit case-folder selection")
require(tree, "runTimeControls", "Dedicated controlDict Simulation Tree item")
require(cmake, "src/ui/control_dict_dialog.cpp", "controlDict dialog build registration")
for model in ("RAS — kEpsilon", "RAS — RNGkEpsilon", "RAS — realizableKE", "RAS — kOmega",
              "RAS — kOmega2006", "RAS — kOmegaSST", "RAS — kOmegaSSTSAS",
              "RAS — SpalartAllmaras", "LES — Smagorinsky", "LES — WALE", "LES — kEqn", "LES — dynamicKEqn"):
    require(physics_dialog, model, f"Foundation 14 model choice {model}")
for model in ("RAS — kEpsilon", "RAS — RNGkEpsilon", "RAS — realizableKE", "RAS — kOmega",
              "RAS — kOmega2006", "RAS — kOmegaSST", "RAS — kOmegaSSTSAS",
              "RAS — SpalartAllmaras", "LES — Smagorinsky", "LES — WALE", "LES — kEqn", "LES — dynamicKEqn"):
    require(engineering_dialog, model, f"Foundation 14 engineering model choice {model}")
require(tree, "dictionary:0/nuTilda", "Native dictionary tree includes Spalart-Allmaras field entry")
require(tree, "dictionary:0/R", "Native dictionary tree includes Reynolds-stress field entry")
require(tree, "dictionary:system/fvModels", "Native dictionary tree exposes fvModels")
require(tree, "dictionary:system/fvConstraints", "Native dictionary tree exposes fvConstraints")

# fvSolution: SIMPLE/PIMPLE and a complete native advanced dictionary escape hatch.
for token in ("nOuterCorrectors", "nCorrectors", "nNonOrthogonalCorrectors",
              "momentumPredictor", "pRefCell", "pRefValue", "fvSolutionNativeEditor",
              "Native Dictionary", "relaxationFactors", "tolerance", "relTol", "smoother",
              "preconditioner", "solvers"):
    require(solution_cpp, token, "Foundation 14 fvSolution editor/advanced dictionary")
require(solution_h, "m_nativeEditor", "fvSolution native editor state")

# Existing tasks must keep responsibility boundaries.
require(main, "Updated system/controlDict", "Run/Time Controls writes only controlDict")
require(solution_cpp, "Use the fvSchemes task to edit fvSchemes", "fvSolution does not edit fvSchemes")
require(main, "Generate OpenFOAM Case", "Case generation remains a distinct action")
require(tree, "Run Calculation", "Solver execution remains a distinct action")

# New structure regression must remain registered.
require(cmake, "milestone7_workspace_redesign_structure_test.py", "M7 workspace regression registration")
print("PASS: M7 central tabs, compact Console/Progress bottom panel, shared live result workspace, actual Courant/flow monitoring, Foundation 14 controlDict/fvSolution native editing and task routing are structurally present.")

require(post_processing, "setSolverRunning(bool running)", "Animation knows when solver is active")
require(post_processing, "Playback is disabled until calculation completes; live solver view displays the latest completed", "Playback is paused while solver follows complete live snapshots")
require(main, "m_postProcessingWidget->setSolverRunning(active)", "Solver state pauses transient playback")
require(main, "Keep the Animation workspace accessible during a transient run", "Animation tab remains accessible during solver execution")
require(main, "m_postProcessingWidget->animationControlsWidget()", "Playback controls are embedded in the Animation workspace")
require(main, "attachResultsViewport(page, m_lastResultsViewMode)", "Animation displays the shared result viewport")
require(main, "setWorkspaceTab(QStringLiteral(\"animation\"))", "Animation has a dedicated central workspace tab")

# CAD/mesh geometry viewport must expose direct Cartesian camera presets.
geometry_viewport_h = (ROOT / "src/ui/viewport_placeholder.h").read_text(encoding="utf-8")
geometry_viewport_cpp = (ROOT / "src/ui/viewport_placeholder.cpp").read_text(encoding="utf-8")
for fragment in ("setStandardView", "geometryViewportCameraSelector", "Front (−Y)", "Back (+Y)",
                 "Left (+X)", "Right (−X)", "Top (+Z)", "Bottom (−Z)"):
    if fragment not in geometry_viewport_h + geometry_viewport_cpp:
        raise AssertionError(f"CAD/mesh viewport is missing standard camera view feature: {fragment}")
