#!/usr/bin/env python3
"""M7 contract: native dictionary names, focused leaves and inert folder nodes."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]

def read(path: str) -> str:
    p = ROOT / path
    if not p.is_file():
        raise AssertionError(f"missing source: {path}")
    return p.read_text(encoding="utf-8")

main = read("src/app/main_window.cpp")
route_start = main.index("void MainWindow::performSelectedTreeAction()")
route_end = main.index("void MainWindow::showTreeContextMenu", route_start)
routing = main[route_start:route_end]
tree = read("src/ui/simulation_tree_widget.cpp")
physics = read("src/ui/physics_setup_dialog.cpp")
engineering = read("src/ui/engineering_model_setup_dialog.cpp")

# Parent folders are navigation-only. The physics folder explicitly does not
# instantiate the prior all-in-one Engineering Physics dialog.
if 'key == QStringLiteral("physics")' not in main:
    raise AssertionError("Physics folder routing is missing")
physics_branch = re.search(r'key == QStringLiteral\("physics"\)\)\s*\{(.*?)\n\s*\}', main, re.S)
if not physics_branch or "is a folder" not in physics_branch.group(1):
    raise AssertionError("Physics parent must be a navigation-only folder")
if 'key == QStringLiteral("solution")' in routing:
    raise AssertionError("Solution parent must not dispatch a combined workflow")
if 'key == QStringLiteral("solution")' not in main or "navigation folder" not in main:
    raise AssertionError("Solution folder must explain that it is navigation-only")

for key, action in (
    ("fluidModels", 'configurePhysics(QStringLiteral("models"))'),
    ("materials", 'configurePhysics(QStringLiteral("materials"))'),
    ("boundaryConditions", 'configurePhysics(QStringLiteral("boundaries"))'),
    ("initialization", 'configurePhysics(QStringLiteral("initialization"))'),
    ("numericalSchemes", "configureNumericalSchemes()"),
    ("solutionControls", "configureSolutionControls()"),
    ("runTimeControls", "configureRunTimeControls()"),
    ("generateCase", 'trigger(QStringLiteral("actionGenerateOpenFoamCase"))'),
):
    if f'key == QStringLiteral("{key}")' not in routing or action not in routing:
        raise AssertionError(f"Simulation Tree leaf {key} has no dedicated action {action}")

# The legacy combined dialog must not expose all task pages as one tabbed form.
for source, label in ((physics, "Physics setup"), (engineering, "Engineering model setup")):
    if "tabs->tabBar()->setVisible(false)" not in source:
        raise AssertionError(f"{label} still exposes the combined all-in-one tab strip")

# Exact OpenFOAM terms are the user-visible task names.
for token in ('QStringLiteral("momentumTransport")', 'QStringLiteral("physicalProperties")',
              'QStringLiteral("fvSchemes")', 'QStringLiteral("fvSolution")',
              'QStringLiteral("controlDict")'):
    if token not in tree:
        raise AssertionError(f"Native OpenFOAM tree item missing: {token}")

# Dictionary path identifiers must be unique; duplicate path nodes make the
# same file appear more than once in the Simulation Tree.
ids = re.findall(r'QStringLiteral\("dictionary:([^"\n]+)"\)', tree)
duplicates = sorted({item for item in ids if ids.count(item) > 1})
if duplicates:
    raise AssertionError(f"Duplicate native dictionary tree nodes: {duplicates}")

# Generate case, run, and dictionary editors are separate actions.
for token in ("actionGenerateOpenFoamCase", "actionRunSimulation", "actionStopSimulation",
              "actionRunTimeControls", "actionSolutionControls", "actionSolverSettings"):
    if token not in main:
        raise AssertionError(f"Independent action not registered: {token}")

print("PASS: parent folders are inert, leaves have dedicated actions, native dictionary names are visible, and duplicate dictionary nodes are absent")
