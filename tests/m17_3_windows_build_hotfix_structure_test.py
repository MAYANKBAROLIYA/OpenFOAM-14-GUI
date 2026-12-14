#!/usr/bin/env python3
"""Guard the M17.3 Windows build fixes against regression."""
from __future__ import annotations

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
main = (ROOT / "src/app/main_window.cpp").read_text(encoding="utf-8")
stub = (ROOT / "src/ui/results_viewport_stub.cpp").read_text(encoding="utf-8")
header = (ROOT / "src/ui/results_viewport.h").read_text(encoding="utf-8")
presets = json.loads((ROOT / "CMakePresets.json").read_text(encoding="utf-8"))

# Both 2D-extruded and imported-3D branches share function-scope model flags;
# the actual phase configuration objects remain local to their branch.
function_start = main.find("void MainWindow::generateOpenFoamCase()")
start = main.find("if (m_currentMesh && m_currentMesh->topological_dimension == 2)", function_start)
end = main.find("if (m_currentMesh && m_currentMesh->topological_dimension == 3)", start + 1)
assert function_start >= 0 and start > function_start and end > start, "Could not locate the 2D/3D case-generation branches"
function_prelude = main[function_start:start]
two_d_branch = main[start:end]
for declaration in ("const bool useVofModel", "const bool useEulerianModel", "const bool useMultiphaseModel"):
    assert declaration in function_prelude, f"model flag is not declared before the branch: {declaration}"
for fragment in ("CaseGenerationRequest generationRequest",
                 "CaseGenerationWorkflow::prepare(",
                 "CaseGenerationWorkflow{}.generate(",
                 "result.postProcessingWarning"):
    assert fragment in two_d_branch, f"2D branch does not use the common case workflow: {fragment}"
workflow = (ROOT / "src/backends/openfoam/case_generation_workflow.cpp").read_text(encoding="utf-8")
assert "makePostProcessingSetup" in workflow, "physics-aware monitoring must be configured by the shared backend"
assert 'monitor.fields = {"p", "U"};' in workflow, "single-phase monitor fields must be generated in the shared backend"
for fragment in ("ThreeDCaseGenerator{}.generate", "VofCaseGenerator{}.generate", "EulerianCaseGenerator{}.generate"):
    assert fragment in workflow, f"shared workflow is missing physics serializer dispatch: {fragment}"

# makeNumber must be declared before its first call in configurePhysics().
physics_start = main.find("void MainWindow::configurePhysics()")
assert physics_start >= 0, "configurePhysics() definition not found"
physics_body = main[physics_start:]
lambda_pos = physics_body.find("auto makeNumber =")
first_call_pos = physics_body.find("makeNumber(")
assert lambda_pos >= 0 and first_call_pos > lambda_pos, "makeNumber is used before declaration"

# The no-VTK class still owns unique_ptr<VisualizationState> and overrides eventFilter.
assert "struct ResultsViewport::VisualizationState {};" in stub
assert "bool eventFilter(QObject* watched, QEvent* event) override;" in header
assert "bool ResultsViewport::eventFilter(QObject* watched, QEvent* event)" in stub
assert "return QWidget::eventFilter(watched, event);" in stub

# configurePhysics() already converts the selected QString into a filesystem::path.
# Passing that path through fileSystemPath() again is a Windows-only compile error.
assert "const auto casePath = fileSystemPath(caseDirectory);" in physics_body
physics_page_start = main.find("void MainWindow::configurePhysics(const QString& initialPage)")
physics_page_end = main.find("void MainWindow::importGeometry()", physics_page_start)
physics_page_body = main[physics_page_start:physics_page_end]
assert "ensureStandardCaseWorkspace" not in physics_page_body, \
    "opening Physics configuration must not create or mutate an OpenFOAM case scaffold"
assert "openNativeOpenFoamCaseBrowser(nativeDirectory)" in physics_page_body, \
    "generated cases must route Physics edits to native OpenFOAM files"
assert "isGeneratedOpenFoamCaseRoot" in physics_page_body, \
    "legacy blank scaffolds must not block the project-level Physics setup"
assert "fileSystemPath(casePath)" not in physics_page_body, \
    "configurePhysics must not pass std::filesystem::path to the QString converter"

# The main Windows GUI preset must not silently produce a no-VTK executable.
win = next(p for p in presets["configurePresets"] if p["name"] == "windows-msvc2022")
cache = win["cacheVariables"]
assert cache.get("CFDWORKBENCH_ENABLE_VTK") == "ON"
assert cache.get("CFDWORKBENCH_REQUIRE_VTK") == "ON"

print("PASS: Physics project-first routing, lambda-order, no-VTK stub link-completeness, and Windows VTK-required preset checks")

# MSVC cannot implicitly convert std::filesystem::path to std::string when
# appending native-polyMesh file requirements to the validators' string lists.
for generator in ("vof_case_generator.cpp", "eulerian_case_generator.cpp"):
    source = (ROOT / "src/backends/openfoam" / generator).read_text(encoding="utf-8")
    assert '.generic_string()' in source, f"{generator} must convert native polyMesh relative paths explicitly for MSVC"

# Keep the nested local error_code names distinct under MSVC /W4 shadow checks.
execution = (ROOT / "src/backends/openfoam/solver_execution.cpp").read_text(encoding="utf-8")
assert "polyMeshSizeError" in execution, "the nested polyMesh file-size error_code must not shadow sizeError"
