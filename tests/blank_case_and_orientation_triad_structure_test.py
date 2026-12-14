from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(path: str) -> str:
    file = ROOT / path
    if not file.is_file():
        raise SystemExit(f"FAIL: missing expected source {path}")
    return file.read_text(encoding="utf-8")

settings = read("cmake/ProjectSettings.cmake")
cmake = read("CMakeLists.txt")
main_window = read("src/app/main_window.cpp")
viewport_h = read("src/ui/viewport_placeholder.h")
viewport_cpp = read("src/ui/viewport_placeholder.cpp")
scaffold_h = read("src/backends/openfoam/case_scaffold_generator.h")
scaffold_cpp = read("src/backends/openfoam/case_scaffold_generator.cpp")

for token in ("case_scaffold_generator.cpp", "case_scaffold_generator.h"):
    if token not in settings:
        raise SystemExit(f"FAIL: core build does not include {token}")
for token in ("cfdworkbench_case_scaffold_tests", "blank_case_scaffold_contract",
              "blank_case_and_orientation_triad_structure"):
    if token not in cmake:
        raise SystemExit(f"FAIL: missing registered scaffold/triad test integration: {token}")
for token in ("OpenFoamCaseScaffoldGenerator", "constant/triSurface/",
              "openNativeOpenFoamCaseBrowser(QStringLiteral(\"system\"))",
              ".cfdworkbench-scaffold", "Manual Case Is Not Ready to Run",
              "isGeneratedOpenFoamCaseRoot"):
    if token not in main_window:
        raise SystemExit(f"FAIL: main-window legacy scaffold compatibility missing {token}")
if "Create Blank Case Scaffold" in main_window or "Generate Case From Loaded Gmsh Mesh" in main_window:
    raise SystemExit("FAIL: obsolete blank-scaffold/Gmsh choice must not appear in the Generate Case UI")
if "Generate Poiseuille Reference Case" in main_window:
    raise SystemExit("FAIL: legacy Poiseuille reference-case action must not be exposed in the Workbench GUI")
legacy_case_dialog = read("src/ui/case_generator_dialog.cpp")
if "Pressure-driven channel (Poiseuille reference)" in legacy_case_dialog or "ChannelBoundaryMode::PressureDriven" in legacy_case_dialog:
    raise SystemExit("FAIL: Poiseuille reference mode must not be exposed in the Workbench GUI")
for token in ("CaseScaffoldConfiguration", "OpenFoamCaseScaffoldGenerator",
              "validateGeneratedScaffold", "system/blockMeshDict", "application     blockMesh;",
              "caseType=manual-scaffold", "No Poiseuille/channel geometry"):
    if token not in scaffold_h + scaffold_cpp:
        raise SystemExit(f"FAIL: scaffold generator contract missing {token}")
for token in ("drawOrientationTriad", "QPainter& painter"):
    if token not in viewport_h:
        raise SystemExit(f"FAIL: viewport has no orientation-triad declaration: {token}")
if viewport_cpp.count("drawOrientationTriad(painter)") < 2:
    raise SystemExit("FAIL: orientation triad must remain visible with and without model geometry")
for token in ("projectDirection", "std::cos(m_yaw)", "std::sin(m_pitch)",
              "const double axisLength = 54.0", "height() - 92.0", "QRect(150, height() - 17",
              "QStringLiteral(\"X\")", "QStringLiteral(\"Y\")", "QStringLiteral(\"Z\")"):
    if token not in viewport_cpp:
        raise SystemExit(f"FAIL: camera-oriented fixed triad is missing {token}")
if "project(\n        cfdworkbench::geometry::CadPoint{1.0, 0.0, 0.0}" in viewport_cpp:
    raise SystemExit("FAIL: triad still uses scene-translated model projection")

print("PASS: backward-compatible OpenFOAM scaffold support, unified Generate Case UI, and fixed-size CAD XYZ orientation triad are structurally wired.")
