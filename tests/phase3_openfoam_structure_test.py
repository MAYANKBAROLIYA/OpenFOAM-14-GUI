from pathlib import Path

root = Path(__file__).resolve().parents[1]
required = {
    "src/backends/common/process_backend.h": [
        "class IProcessBackend", "struct BackendCommand", "virtual void launch", "virtual void terminate"
    ],
    "src/backends/openfoam/wsl_utils.h": [
        "UTF-16LE", "parseWslDistributionList", "parseOpenFoamProbe", "windowsPathToWsl",
        "wslPathToWindows", "buildWslLaunchArguments"
    ],
    "src/backends/openfoam/wsl_utils.cpp": [
        "//wsl.localhost/", "static const std::string wrapper", "exec \\\"$@\\\"", "validateDistribution"
    ],
    "src/backends/openfoam/wsl_process_runner.h": [
        "class WslProcessRunner", "IProcessBackend", "detectEnvironment", "runOpenFoamCommand",
        "stopCurrentCommand", "outputReceived", "commandFinished"
    ],
    "src/backends/openfoam/wsl_process_runner.cpp": [
        "QStandardPaths::findExecutable", "--verbose", "/opt/openfoam14/etc/bashrc",
        "readyReadStandardOutput", "readyReadStandardError", "processFinished", "QStringLiteral(\"-c\")",
        "OpenFOAM bashrc is missing or unreadable", "exitStatus == QProcess::NormalExit && probe.isUbuntu()",
        "distribution.isUbuntu() && distribution.isWsl2()"
    ],
    "src/ui/openfoam_panel.h": ["class OpenFoamPanel", "detectEnvironment", "backendStatusChanged"],
    "src/ui/openfoam_panel.cpp": [
        "Detect Environment", "Run foamRun -help", "Convert to WSL path",
        "openFoamCommandOutput", "runOpenFoamCommand",
        "connect(m_detectButton, &QPushButton::clicked, this, &OpenFoamPanel::detectEnvironment)"
    ],
    "scripts/verify-phase3.ps1": [
        "wsl.exe --list --verbose", "OpenFOAM Foundation 14", "windows-debug",
        "windows-release", "phase3-"
    ],
    "docs/OPENFOAM_INTEGRATION.md": [
        "wsl.exe", "UTF-16LE", "foamRun -help", "Phase 4", "not benchmark validation"
    ],
    "docs/PHASE_03_REPORT.md": ["Implemented", "Portable tests", "Windows acceptance pending"],
    "docs/handoffs/PHASE_03_HANDOFF.md": ["Current checkpoint: Phase 3", "Next phase — Phase 4"],
    "docs/HANDOFF_CURRENT.md": ["Current checkpoint: Milestone 6", "Next milestone — Milestone 7", "Milestone 3 — 3D meshing"],
}

errors = []
for relative, tokens in required.items():
    path = root / relative
    if not path.is_file():
        errors.append(f"Missing required file: {relative}")
        continue
    content = path.read_text(encoding="utf-8")
    for token in tokens:
        if token not in content:
            errors.append(f"{relative} is missing contract token: {token}")

cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
settings = (root / "cmake/ProjectSettings.cmake").read_text(encoding="utf-8")
main_window = (root / "src/app/main_window.cpp").read_text(encoding="utf-8")
for token in ["src/backends/openfoam/wsl_process_runner.cpp", "src/ui/openfoam_panel.cpp", "phase3_openfoam_structure"]:
    if token not in cmake:
        errors.append(f"CMakeLists.txt is missing Phase 3 integration: {token}")
for token in ["src/backends/common/process_backend.h", "src/backends/openfoam/wsl_utils.cpp", "src/backends/openfoam/wsl_utils.h"]:
    if token not in settings:
        errors.append(f"ProjectSettings.cmake is missing Phase 3 core integration: {token}")
for token in ["dockOpenFoamIntegration", "actionDetectOpenFoamBackend"]:
    if token not in main_window:
        errors.append(f"Main window is missing Phase 3 wiring: {token}")

main_cpp = (root / "src/main.cpp").read_text(encoding="utf-8")
if "Qt Widgets Phase 6 UI contract smoke test passed" not in main_cpp:
    errors.append("src/main.cpp is missing the current Phase 5 GUI smoke-test label")

if errors:
    for error in errors:
        print(f"FAIL: {error}")
    raise SystemExit(1)

print("PASS: Phase 3 backend interface, WSL utilities, QProcess integration, UI, verifier and handoff structure verified.")
