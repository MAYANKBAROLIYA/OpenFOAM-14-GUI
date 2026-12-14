#!/usr/bin/env python3
"""Source-level contracts for Phase 3 turbulence and Phase 4 time schemes."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(relative: str) -> str:
    path = ROOT / relative
    assert path.is_file(), f"missing source: {relative}"
    return path.read_text(encoding="utf-8")


def need(source: str, token: str, description: str) -> None:
    assert token in source, f"{description}: missing {token!r}"


project_h = read("src/core/project_simulation_setup.h")
project_cpp = read("src/core/project_simulation_setup.cpp")
engineering_h = read("src/physics/engineering_model_setup.h")
engineering_cpp = read("src/physics/engineering_model_setup.cpp")
engineering_ui = read("src/ui/engineering_model_setup_dialog.cpp")
physics_ui = read("src/ui/physics_setup_dialog.cpp")
physics_cpp = read("src/backends/openfoam/physics_configuration.cpp")
three_d = read("src/backends/openfoam/three_d_case_generator.cpp")

need(project_h, "d2dt2_scheme", "project-level second-derivative scheme persistence")
need(project_cpp, "schema=8", "project simulation schema migration")
need(project_h, 'd2dt2_scheme = "Euler"', "backward-compatible project migration default")
need(project_cpp, 'if (schema == "8") s.d2dt2_scheme = get("d2dt2_scheme");', "schema-8 project scheme load")
need(engineering_cpp, "format=3", "engineering-model format migration")
need(engineering_cpp, "turbulence_wall_treatment", "persisted wall treatment")
need(engineering_h, "TurbulenceWallTreatment", "typed turbulence wall treatment")

for text, label in (
    (engineering_ui, "Ship resistance — k-ω SST + standard wall functions"),
    (engineering_ui, "Ship resistance — k-ω SST + continuous Spalding wall function"),
    (engineering_ui, "Ship resistance comparison — k-ε + standard wall functions"),
    (engineering_ui, "Ship resistance comparison — k-ε + continuous Spalding wall function"),
):
    need(text, label, "ship CFD turbulence presets")
need(engineering_ui, "Continuous Spalding wall function (nut)", "near-wall treatment controls and explanatory text")
need(engineering_ui, "isTwoEquationRasModel", "restrict wall treatment to two-equation RANS")
need(physics_ui, "Ship RANS — k-ω SST", "ship SST spatial-scheme profile")
need(physics_ui, "Ship RANS comparison — k-ε", "ship k-epsilon spatial-scheme profile")
need(physics_ui, 'QStringLiteral("CrankNicolson 0.9")', "Crank-Nicolson time integration selector")
need(physics_ui, 'QStringLiteral("localEuler")', "local pseudo-time selector")
need(physics_ui, 'QStringLiteral("Euler")', "Foundation 14 second-derivative selector")
need(physics_ui, "d2dt2Schemes/default", "second derivative UI label")
need(physics_ui, "isTwoEquationRasModel", "restrict Physics Setup wall-treatment selector to two-equation RANS")
need(physics_cpp, "nutUSpaldingWallFunction", "Physics Setup writes the selected Spalding wall treatment")
need(physics_cpp, "d2dt2Schemes", "Physics Setup updates/inserts second-derivative dictionary")
need(three_d, "nutUSpaldingWallFunction", "3D case generator writes the selected Spalding wall treatment")

for relative in (
    "src/backends/openfoam/case_generator.cpp",
    "src/backends/openfoam/lid_driven_cavity_case_generator.cpp",
    "src/backends/openfoam/three_d_case_generator.cpp",
    "src/backends/openfoam/vof_case_generator.cpp",
    "src/backends/openfoam/eulerian_case_generator.cpp",
):
    need(read(relative), "d2dt2Schemes", f"Foundation 14 d2dt2 output in {relative}")

for relative in (
    "tests/core_tests.cpp",
    "tests/lid_driven_cavity_case_generator_tests.cpp",
    "tests/three_d_case_generator_tests.cpp",
    "tests/multiphase_vof_tests.cpp",
    "tests/multiphase_eulerian_tests.cpp",
):
    need(read(relative), "d2dt2Schemes", f"regression coverage in {relative}")

# The completed Phase 2 contract remains registered and unchanged in purpose.
cmake = read("CMakeLists.txt")
need(cmake, "phase2_live_visualization_contract", "Phase 2 live visualization regression remains registered")
need(cmake, "phase2_live_visualization_structure_test.py", "Phase 2 live visualization test script remains registered")
need(read("tests/phase2_live_visualization_structure_test.py"), "latest-frame coalescing", "Phase 2 latest-frame behavior")
need(read("docs/PHASE34_TURBULENCE_AND_TEMPORAL_DISCRETIZATION.md"), "not a substitute for a resolved boundary layer", "wall-treatment caveat documented")

print("PASS: ship RANS presets, wall-treatment selection, project migrations, ddt/d2dt2 controls, all case generators, and retained Phase 2 contract")
