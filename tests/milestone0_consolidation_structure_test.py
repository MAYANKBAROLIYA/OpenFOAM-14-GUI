from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def read(path: str) -> str:
    file = ROOT / path
    if not file.is_file():
        raise SystemExit(f"FAIL: missing {path}")
    return file.read_text(encoding="utf-8")

cmake = read("CMakeLists.txt")
main = read("src/app/main_window.cpp")
foam = read("src/ui/openfoam_panel.cpp")
viewport = read("src/ui/viewport_placeholder.cpp")
metadata = read("RELEASE_METADATA.txt")

for token in ("set(CMAKE_AUTOMOC ON)", "solver_monitoring_contract", "visualization_case_contract"):
    if token not in cmake:
        raise SystemExit(f"FAIL: CMake integration missing {token}")
for token in ("this->openProject()", "ResidualMonitorWidget", "ForceMonitorWidget", "MassBalanceMonitorWidget", "SimulationProgressWidget", "makeUnavailableAction"):
    if token not in main:
        raise SystemExit(f"FAIL: main window integration missing {token}")
if "QScrollArea" not in foam or "openFoamIntegrationScrollArea" not in foam:
    raise SystemExit("FAIL: scrollable OpenFOAM panel regression detected")
if "DEBUG: Help button clicked." in foam:
    raise SystemExit("FAIL: temporary Help debug diagnostic remains")
if "lightThemeStyleSheet()" not in main or "qApp->setStyleSheet(lightThemeStyleSheet())" not in main:
    raise SystemExit("FAIL: Light theme stylesheet or application path was removed")
if "#191919" not in main or "#252525" not in main:
    raise SystemExit("FAIL: dark theme is not the intended neutral black/charcoal palette")
if "#202a36" in main or "#263342" in main:
    raise SystemExit("FAIL: old navy/blue-grey dark palette remains")
if "3D GRAPHICS WORKSPACE" not in viewport or "3D GEOMETRY VIEWPORT" in viewport:
    raise SystemExit("FAIL: empty viewport still shows the old cube-placeholder messaging")
if "Import CAD geometry or a CFD mesh" not in viewport:
    raise SystemExit("FAIL: neutral empty viewport guidance is missing")
if "Application version: 0.8.0" not in metadata:
    raise SystemExit("FAIL: release provenance must match project metadata and Git baseline")
if "Authoritative baseline: user-supplied CFDWorkbench_LargeMesh_Performance_FULL_SOURCE(2).zip" not in metadata:
    raise SystemExit("FAIL: release provenance does not identify the user-supplied end-to-end benchmark source ZIP")
if "Architecture reference: inherited M17.3 phase handoff documentation included in the source tree" not in metadata:
    raise SystemExit("FAIL: release provenance does not identify the architecture reference ZIP")

print("PASS: milestone 0 consolidation invariants, CAD-aware viewport, neutral dark theme, disabled unsupported actions and source provenance verified.")
