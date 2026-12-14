from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def read(path: str) -> str:
    file = ROOT / path
    if not file.is_file():
        raise SystemExit(f"FAIL: missing expected M8 source {path}")
    return file.read_text(encoding="utf-8")

cmake = read("CMakeLists.txt")
main_cpp = read("src/main.cpp")
main_window = read("src/app/main_window.cpp")
main_header = read("src/app/main_window.h")
results_header = read("src/ui/results_viewport.h")
vtk = read("src/ui/results_viewport_vtk.cpp")
stub = read("src/ui/results_viewport_stub.cpp")
tree = read("src/ui/simulation_tree_widget.cpp")
inspector = read("src/backends/openfoam/visualization_case.cpp")
inspector_header = read("src/backends/openfoam/visualization_case.h")
case_tests = read("tests/visualization_case_tests.cpp")

for token in ("visualization_case.cpp", "visualization_case.h"):
    settings = read("cmake/ProjectSettings.cmake")
    if token not in settings:
        raise SystemExit(f"FAIL: visualization case inspector is not in core source list: {token}")
for token in ("visualization_case_contract", "cfdworkbench_visualization_case_tests", "milestone8_visualization_structure"):
    if token not in cmake:
        raise SystemExit(f"FAIL: missing M8 test registration: {token}")
for token in ("CFDWORKBENCH_ENABLE_VTK", "CFDWORKBENCH_REQUIRE_VTK", "GUISupportQt", "vtk_module_autoinit", "results_viewport_vtk.cpp", "results_viewport_stub.cpp"):
    if token not in cmake:
        raise SystemExit(f"FAIL: CMake does not provide optional/required VTK configuration: {token}")
for token in ("inspectVisualizationCase", "latest_time_name", "available_fields", "weakly_canonical", "hasEmptyBoundaryPatch"):
    if token not in inspector:
        raise SystemExit(f"FAIL: OpenFOAM result inspector missing {token}")
if "is_two_dimensional" not in inspector_header:
    raise SystemExit("FAIL: case metadata has no 2D/3D classification")
for token in ("type empty", "is_two_dimensional", "commented-out empty patch"):
    if token not in case_tests:
        raise SystemExit(f"FAIL: missing 2D/3D case inspection test: {token}")
for token in ("vtkOpenFOAMReader", "SetCellArrayStatus", "GetTimeValues", "SetPatchArrayStatus", "vtkContourFilter", "vtkGlyph3D", "vtkStreamTracer", "vtkScalarBarActor", "SetColorModeToMapScalars"):
    if token not in vtk:
        raise SystemExit(f"FAIL: embedded OpenFOAM VTK pipeline is missing {token}")
for token in ("firstInternalMesh", "fieldArrayWithValidAssociation", "vtkCutter", "SetCutFunction", "sliceContours", "SetActiveScalars", "Previous valid frame", "maximumVelocityMagnitude", "The time selector lists discovered times", "state->timeSelector->setEnabled(state->timeSelector->count() > 0)"):
    if token not in vtk:
        raise SystemExit(f"FAIL: robust field validation or 3D mid-plane result pipeline is missing {token}")
for token in ("resultsFieldSelector", "resultsTimeSelector", "resultsRepresentationSelector", "Boundary patches only", "resultsBoundaryPatchList", "resultsVectorsToggle", "resultsStreamlinesToggle", "resultsRangeMinimum", "resultsRangeMaximum", "resultsSeedXFraction", "resultsStreamlineDirection", "resultsCameraSelector", "resultsVtkRenderViewport"):
    if token not in vtk:
        raise SystemExit(f"FAIL: Results viewport UI control missing {token}")
for token in ("loadOpenFoamCase", "clearOpenFoamCase", "refreshOpenFoamCase", "setWorkspaceMode", "vtkVisualizationAvailable"):
    if token not in results_header or token not in stub:
        raise SystemExit(f"FAIL: Results viewport fallback contract missing {token}")
for token in ("mainViewportTabs", "Geometry / Mesh", "Pressure", "Velocity", "Velocity Components", "actionResults", "actionViewResults", "QTabWidget"):
    if token not in main_window:
        raise SystemExit(f"FAIL: Qt application Results integration missing {token}")
if "QVTKOpenGLNativeWidget::defaultFormat()" not in main_cpp:
    raise SystemExit("FAIL: Qt/VTK OpenGL surface format is not initialised before QApplication")
if "set(CFDWORKBENCH_GEOMETRY_VIEWPORT_SOURCE src/ui/viewport_placeholder_vtk.cpp)" not in cmake:
    raise SystemExit("FAIL: Qt/VTK build does not select the Phase 1 GPU CAD/Mesh viewport")
if "${CFDWORKBENCH_GEOMETRY_VIEWPORT_SOURCE}" not in cmake:
    raise SystemExit("FAIL: CAD/Mesh viewport source is not selected through the configured VTK/fallback path")
if "SP_FileIcon" in tree or "SP_DirIcon" in tree:
    raise SystemExit("FAIL: generic file/folder icons remain in Simulation Tree; the custom engineering icon set must be used")
for token in ("engineeringTreeIcon", "pressure", "velocity", "cadFace:", "boundaryPatch:"):
    if token not in tree:
        raise SystemExit(f"FAIL: custom engineering tree icon mapping missing {token}")

validator = read("scripts/validate-vtk-openfoam-results.py")
for token in ("vtkOpenFOAMReader", "vtkCutter", "vtkBandedPolyDataContourFilter", "max|U|", "does not establish that the CFD solution is numerically stable", "--all-times", "LATEST_VTK_READABLE_TIME"):
    if token not in validator:
        raise SystemExit(f"FAIL: repeatable VTK/OpenFOAM diagnostic is missing {token}")

print("PASS: M8 Qt Results tab, VTK reader pipeline, 2D/3D inspector, fallback configuration and consistent custom tree icons are structurally integrated.")
