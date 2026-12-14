from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]

def read(path):
    return (ROOT / path).read_text(encoding="utf-8")

def require(condition, message):
    if not condition:
        raise SystemExit(message)

main = read("src/app/main_window.cpp")
viewport = read("src/ui/results_viewport_vtk.cpp")
post_ui = read("src/ui/post_processing_widgets.cpp")
visual = read("src/backends/openfoam/visualization_case.cpp")
visual_h = read("src/backends/openfoam/visualization_case.h")
post = read("src/backends/openfoam/post_processing.cpp")
post_tests = read("tests/post_processing_tests.cpp")
setup = read("src/core/project_simulation_setup.cpp")
store = read("src/core/project_store.cpp")
generator_h = read("src/backends/openfoam/three_d_case_generator.h")
generator = read("src/backends/openfoam/three_d_case_generator.cpp")
dialog = read("src/ui/three_d_case_generator_dialog.cpp")

# B — live results and playback: live discovery is gated on a complete field
# pair, snapshot reads are asynchronous, and stale/failed reads retain prior data.
require("complete_velocity_pressure_fields" in visual_h and "isCompleteFieldFile" in visual,
        "Phase B: visualization inspection must distinguish complete, non-empty U+p/p_rgh snapshots")
require("complete_velocity_pressure_fields" in main and "m_resultsViewport->autoRefreshInterval()" in main
        and "autoRefreshIntervalChanged" in main,
        "Phase B: live discovery must wait for a complete result snapshot and use the configurable refresh interval")
require("QRunnable::create" in viewport and "requestGeneration" in viewport and "Previous valid frame" in viewport,
        "Phase B: result reads must remain asynchronous and preserve a valid prior frame")
require("hasLoadedSnapshot" in viewport and "latestTime" in viewport
        and "inspection.info.latest_time <= knownLatestTime + 1.0e-12" in viewport,
        "Phase B: viewport must skip VTK reads when the inspected latest time is unchanged")
require("setAutoRefresh(false)" in main and "m_liveResultsDiscoveryTimer->stop()" in main,
        "Phase B: live follow must stop at solver completion")
require('QStringLiteral("postProcessingPlayTime")' in post_ui and "startTransientPlayback" in post_ui
        and "!m_solverRunning" in post_ui,
        "Phase B: historical playback must require explicit Play and be unavailable while the solver runs")

# C — actual patch-integrated forces, coefficients and coefficient history.
require('type forces;' in post and 'type forceCoeffs;' in post,
        "Phase C: Foundation function objects forces and forceCoeffs must both be generated")
require('dragDir ' in post and 'liftDir ' in post and 'magUInf ' in post
        and 'lRef ' in post and 'Aref ' in post,
        "Phase C: forceCoeffs must receive its reference values and directions")
require('Cd' in post and 'Cl' in post and "forceCoeffs" in post_tests,
        "Phase C: post-processing parser/tests must retain Cd and Cl columns")
post_renderer = post.split('std::string renderPostProcessingDictionary(', 1)[1].split('std::string renderPostProcessingRunner(', 1)[0]
require('\\nfunctions\\n{' not in post_renderer,
        "Phase C: foamPostProcess -dict functions must be emitted at dictionary root level")
require('\\nfunctions\\n{' not in read("src/backends/openfoam/lid_driven_cavity_case_generator.cpp"),
        "Phase B: line-sampling dictionary must use the Foundation 14 root-level function-object contract")
require("Actual forceCoeffs output" in main and "Cd history from actual forceCoeffs output" in main
        and "Cl history from actual forceCoeffs output" in main,
        "Phase C: GUI must identify coefficients as actual forceCoeffs output, not contour-derived estimates")

# D — pre-case project configuration, persistence, validation, case generation.
require("simulation_setup" in store and "serializeProjectSimulationSetup" in setup
        and "deserializeProjectSimulationSetup" in setup,
        "Phase D: solution/monitor setup must persist and round-trip in project metadata")
require("actionProjectSimulationSetup" in main and "configureProjectSimulationSetup" in main,
        "Phase D: project-level pre-case configuration dialog must be reachable")
require("residual_monitor" in main and "force_coefficients" in main
        and "mass_balance" in main and "flow_rates" in main
        and "setTabEnabled(index" in main,
        "Phase D: configured monitor options must control monitor workspace availability")
workflow = read("src/backends/openfoam/case_generation_workflow.cpp")
require("writeOpenFoamPostProcessingSetup(result.caseDirectory, postProcessing)" in workflow
        and "generationRequest.projectSetup = projectSetup" in main,
        "Phase D: the shared backend must transfer project monitors into every generated case")

# E — separate mode/coupling/ddt controls and compatibility validation.
require("PressureVelocityCoupling" in generator_h and "PISO" in generator_h and "PIMPLE" in generator_h,
        "Phase E: generator must model coupling separately from steady/transient mode")
require("effectiveCoupling" in generator and "nOuterCorrectors" in generator
        and "Transient" in generator and "steadyState" in generator,
        "Phase E: generated fvSolution/fvSchemes must be based on the validated selected algorithm and ddt")
require("PISO-style (PIMPLE with one outer corrector)" in dialog,
        "Phase E: GUI must explain Foundation 14 PISO-style configuration correctly")

# F — startup dock normalization and tree/property contextual routing.
require("redockIfFloating" in main and "dockSimulationTree" in main
        and "dockProperties" in main and "dockConsoleProgress" in main,
        "Phase F: legacy floating docks must be normalized to the workbench layout at startup")
require('key == QStringLiteral("solutionControls")' in main
        and "configureProjectSimulationSetup();" in main,
        "Phase F: pre-case fvSolution routing must go to project setup rather than an empty case picker")
require("showSelection(title, description, properties)" in main and "updatePropertiesForItem" in main,
        "Phase F: contextual Properties panel routing must remain connected to the selected tree item")

print("Integrated Phase B–F acceptance structure: passed")
