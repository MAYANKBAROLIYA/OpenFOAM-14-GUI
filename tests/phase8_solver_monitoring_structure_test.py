from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def require(path: str, tokens: list[str]) -> str:
    file = ROOT / path
    if not file.is_file():
        raise SystemExit(f"FAIL: missing {path}")
    data = file.read_text(encoding="utf-8")
    for token in tokens:
        if token not in data:
            raise SystemExit(f"FAIL: {path} missing {token!r}")
    return data

settings = require("cmake/ProjectSettings.cmake", [
    "solver_monitoring.cpp", "solver_monitoring.h", "visualization_case.cpp"
])
cmake = require("CMakeLists.txt", [
    "solver_monitoring_contract", "cfdworkbench_solver_monitoring_tests",
    "phase8_solver_monitoring_structure", "solver_monitoring_widgets.cpp"
])
core = require("src/backends/openfoam/solver_monitoring.cpp", [
    "SolverLogMonitor", "readOpenFoamPostProcessing", "summarizeLatestBoundaryFlux",
    "max_files", "max_total_bytes"
])
ui = require("src/ui/solver_monitoring_widgets.cpp", [
    "ResidualMonitorWidget::setData", "ForceMonitorWidget::setData",
    "MassBalanceMonitorWidget::setData", "SimulationProgressWidget::setTime",
    "No values are inferred", "not reported"
])
main = require("src/app/main_window.cpp", [
    "solverOutputReceived", "consumeLogText", "pollPostProcessingData",
    "readOpenFoamPostProcessing", "updateMonitoringWidgets",
    "solverTimeChanged", "solverStateChanged", "bool standardError",
    "if (!standardError && !m_monitoringCaseDirectory.isEmpty())",
    "Do not clear m_postProcessingScanActive"
])
header = require("src/app/main_window.h", [
    "SolverLogMonitor", "PostProcessingMonitoringData", "m_monitoringTimer"
])
require("tests/solver_monitoring_tests.cpp", [
    "split across process chunks", "mixed dimensional flow quantities",
    "non-synchronous inlet/outlet samples", "missing postProcessing directories"
])

if "setData({});\n    setData({});" in ui:
    raise SystemExit("FAIL: duplicated empty-data initialization remains in ForceMonitorWidget")
if "VERSION 1.0.0" in cmake:
    raise SystemExit("FAIL: current application version must not be inferred from archived Phase 9 metadata")

print("PASS: Phase 8 parser, bounded postProcessing reader, monitoring widgets, live-log wiring and contract tests are included in the active build.")
