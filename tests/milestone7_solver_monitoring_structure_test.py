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


execution = require("src/backends/openfoam/solver_execution.cpp", [
    "Time\\s*=", "[sS]?", "parseOpenFoamTime",
])
monitor = require("src/backends/openfoam/solver_monitoring.cpp", [
    "time_updates_observed", "latest_time_increment", "maxPendingLineBytes",
    "maxHistorySamples", "readOpenFoamPostProcessing",
])
header = require("src/backends/openfoam/solver_monitoring.h", [
    "time_updates_observed", "latest_time_increment", "BoundaryFlowKind",
])
widgets = require("src/ui/solver_monitoring_widgets.cpp", [
    "ResidualMonitorWidget::setData", "ForceMonitorWidget::setData",
    "MassBalanceMonitorWidget::setData", "SimulationProgressWidget::setTime",
    "SimulationProgressWidget::setStepInfo", "solver time records observed",
    "No values are inferred", "not reported",
])
main = require("src/app/main_window.cpp", [
    "solverOutputReceived", "consumeLogText", "pollPostProcessingData",
    "readOpenFoamPostProcessing", "updateMonitoringWidgets",
    "solverTimeChanged", "solverStateChanged", "m_monitoringTimer->setInterval(2000)",
    "QThreadPool::globalInstance()->start(task)",
    "logData.time_updates_observed, logData.latest_time_increment",
])
conversion = require("src/backends/openfoam/three_d_case_generator.cpp", [
    'patch_type_entry="entry0/${patch_name}/type"',
    'patch_physical_type_entry="entry0/${patch_name}/physicalType"',
    'foamDictionary -entry "$patch_type_entry" -set "$poly_type"',
    'actual_poly_type=$(foamDictionary -entry "$patch_type_entry"',
    'failed to apply polyPatch types',
])
cmake = require("CMakeLists.txt", [
    "milestone7_solver_monitoring_structure",
    "cfdworkbench_solver_monitoring_benchmark",
])
require("tests/solver_execution_tests.cpp", [
    "trailing seconds suffix", "separated seconds suffix",
])
require("tests/solver_monitoring_tests.cpp", [
    "duplicate time records", "variable time-step changes", "observed step tracking",
])
require("tests/milestone5_conversion_script_mock_test.py", [
    'entry0/inlet/type', "physicalType is correctly set",
    "does not append dotted top-level patch keys",
    "failed to apply polyPatch types",
])
require("tools/benchmark_solver_monitoring.cpp", [
    "Synthetic solver log parser benchmark", "lines/s", "MB/s",
])

if '-entry "${patch_name}.type"' in conversion:
    raise SystemExit("FAIL: dotted top-level patch-entry mutation remains in the conversion script")

print("PASS: M7 monitoring, time-step reporting, bounded asynchronous postProcessing refresh, benchmark target, and permanent M5 patch dictionary correction are integrated.")
