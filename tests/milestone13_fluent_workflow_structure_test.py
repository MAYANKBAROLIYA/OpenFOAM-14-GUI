#!/usr/bin/env python3
"""Structural regressions for the M13 solver/task-workflow refactor."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")

main = read("src/app/main_window.cpp")
tree = read("src/ui/simulation_tree_widget.cpp")
solver_ui = read("src/ui/solution_controls_dialog.cpp")
solver_header = read("src/ui/solution_controls_dialog.h")
three_d = read("src/backends/openfoam/three_d_case_generator.cpp")
wrapper = read("src/backends/openfoam/wsl_utils.cpp")
physics_ui = read("src/ui/physics_setup_dialog.cpp")
three_d_ui = read("src/ui/three_d_case_generator_dialog.cpp")
post_processing_ui = read("src/ui/post_processing_widgets.cpp")

checks = {
    "separate numerical schemes task": 'configureNumericalSchemes();' in main and 'system/fvSchemes' in main and 'configureProjectSimulationSetup(1)' in main,
    "case generation has an explicit tree task instead of masquerading as Solver": 'QStringLiteral("Generate OpenFOAM Case")' in tree and 'QStringLiteral("generateCase")' in tree and 'key == QStringLiteral("generateCase")' in main,
    "separate solution controls task": 'configureSolutionControls();' in main and 'actionSolutionControls' in main,
    "reference values remain in the project monitor manager before generation": 'configureProjectSimulationSetup(1)' in main and 'setup.reference_density = rho->value()' in main and 'setup.force_coefficients = forceCoeffs->isChecked()' in main and 'Force Coefficients & Reference Values' in post_processing_ui,
    "report definitions retain case editor and pre-case project setup": 'openReportDefinitionsEditor()' in main and 'configureProjectSimulationSetup(1)' in main and 'Report Definitions' in post_processing_ui and 'Flow Rates' in post_processing_ui,
    "tree contains separate report definitions and monitor leaves": all(x in tree for x in ['"reportDefinitions"', '"monitors"', '"forceCoefficients"', '"massBalance"', '"flowRates"']),
    "Global Mesh Settings and Gmsh Meshing invoke different tasks": 'trigger(QStringLiteral("actionMeshSettings"))' in main and 'trigger(QStringLiteral("actionGenerateMesh"))' in main,
    "solver controls select SIMPLE/PIMPLE independently": 'extractBlock(solution, QStringLiteral("PIMPLE"))' in solver_ui and 'QStringLiteral("SIMPLE")' in solver_ui,
    "solver controls preserve backups": '".cfdworkbench" / "backups"' in solver_ui and 'QSaveFile' in solver_ui,
    "PIMPLE controls expose outer and pressure correctors": all(x in solver_ui for x in ['nOuterCorrectors', 'nCorrectors', 'nNonOrthogonalCorrectors', 'momentumPredictor']),
    "PIMPLE transient UFinal emitted": 'UFinal' in three_d and 'relTol          0;' in three_d,
    "failed runtime dictionaries retained": all(x in wrapper for x in ['.cfdworkbench/failed-runs', 'system/fvSolution', 'system/fvSchemes', 'system/controlDict']),
    "failure is not reported as success": 'solver FAILED' in wrapper and 'partial result data copied back after solver failure' in wrapper,
    "GUI only refreshes results on successful exit": 'const bool succeeded = normalExit && exitCode == 0 && !stoppedByUser;' in main and 'if (succeeded)' in main,
    "scheme presets remain in Physics while case generation no longer duplicates Solution controls": 'incompressibleSchemeProfileCombo' in physics_ui and 'm_projectSetup.gradient_scheme' in three_d_ui and 'does not edit fvSchemes' in three_d_ui,
    "momentum convection and scalar transport separated": 'Momentum convection div(phi,U) — vector' in physics_ui and 'RAS scalar convection' in physics_ui,
}
failed = [name for name, passed in checks.items() if not passed]
for name, passed in checks.items():
    print(f"{'PASS' if passed else 'FAIL'}: {name}")
if failed:
    raise SystemExit(f"{len(failed)} M13 structure check(s) failed")
print(f"PASS: {len(checks)} M13 Fluent-inspired workflow and transient-solver checks")
