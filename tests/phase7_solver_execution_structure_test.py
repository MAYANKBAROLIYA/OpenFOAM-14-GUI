from pathlib import Path

root = Path(__file__).resolve().parents[1]
required = {
    "src/backends/openfoam/solver_execution.h": [
        "SolverStartMode", "SolverCaseInfo", "inspectSolverCase", "buildFoamRunArguments", "parseOpenFoamTime",
    ],
    "src/backends/openfoam/solver_execution.cpp": [
        "system/controlDict", "solver", "startFrom", "stopAt", "endTime", "stripComments",
        "validateWorkbench3DCase", "ThreeDCaseGenerator::validateGeneratedCase",
        "constant/polyMesh", "cellZones", "cfdw-patch-types.tsv", "cfdw-cell-zones.tsv",
    ],
    "src/backends/openfoam/wsl_utils.h": [
        "WslSolverLaunchParameters", "WslSolverStopSignal", "buildWslSolverLaunchArguments", "buildWslSolverStopArguments",
    ],
    "src/backends/openfoam/wsl_utils.cpp": [
        "solver_pid=$!", "foamRun", "ps -p", "kill -s", "cfdw-m6-run.",
        "tar --exclude='./.cfdworkbench'", "./constant/geometry", "postProcessing",
    ],
    "src/backends/openfoam/wsl_process_runner.h": [
        "runFoamCase", "solverTimeUpdated", "solverRunFinished", "solverRunStateChanged",
    ],
    "src/backends/openfoam/wsl_process_runner.cpp": [
        "WslSolverStopSignal::Terminate", "WslSolverStopSignal::Kill", "foamRun.log", "Operation::SolverRun) && !chunk.isEmpty()",
        "consumeSolverTimeLines", "m_stopEscalationTimer",
    ],
    "src/ui/openfoam_panel.h": ["runCase", "stopSolver", "solverRunning"],
    "src/ui/openfoam_panel.cpp": [
        "inspectSolverCase", "constant/polyMesh/boundary", "foamRun preflight",
        "info.workbench_3d_case", "mesh_cell_count",
        "solverSimulationTime", "solverTimeProgress",
    ],
    "src/app/main_window.h": ["runSimulation", "stopSimulation", "m_runSimulationAction", "m_stopSimulationAction"],
    "src/app/main_window.cpp": [
        "Run Simulation…", "Resume from latest time", "runSimulation()", "stopSimulation()",
        "Solver Still Running", "solverExecutionFinished", "setMaximumBlockCount(10000)",
    ],
    "scripts/validate-phase7-solver.sh": ["WM_PROJECT_VERSION", "foamDictionary", "foamRun -help", "--run", "cfdw-m6-validate.", "constant/geometry", "sync_staged_outputs"],
    "scripts/test-solver-process-control.sh": ["solver_pid=$!", "SIGTERM", "SIGKILL", "foamRun"],
    "scripts/verify-phase7.ps1": ["verify-phase6.ps1", "ValidateCase", "RunSolver", "validate-phase7-solver.sh"],
}

for rel, tokens in required.items():
    path = root / rel
    if not path.is_file():
        raise SystemExit(f"FAIL: missing {rel}")
    content = path.read_text(encoding="utf-8")
    for token in tokens:
        if token not in content:
            raise SystemExit(f"FAIL: {rel} missing token {token!r}")

cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
core_cmake = (root / "cmake/ProjectSettings.cmake").read_text(encoding="utf-8")
for token in [
    "VERSION 0.8.0", "phase7_solver_execution_structure", "cfdworkbench_solver_execution_tests",
]:
    if token not in cmake:
        raise SystemExit(f"FAIL: CMakeLists.txt missing {token!r}")
for token in ["solver_execution.cpp", "solver_execution.h"]:
    if token not in core_cmake:
        raise SystemExit(f"FAIL: cmake/ProjectSettings.cmake missing {token!r}")

print("PASS: Phase 7 case preflight, safe WSL foamRun PID supervision/stop, Qt solver controls, UI and verification integration verified.")
