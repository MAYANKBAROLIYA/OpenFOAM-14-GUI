#!/usr/bin/env python3
"""Static acceptance checks for Milestone 1 workbench navigation and persistence."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(relative: str) -> str:
    path = ROOT / relative
    if not path.is_file():
        raise SystemExit(f"FAIL: missing {relative}")
    return path.read_text(encoding="utf-8")


main = read("src/app/main_window.cpp")
main_h = read("src/app/main_window.h")
tree = read("src/ui/simulation_tree_widget.cpp")
tree_h = read("src/ui/simulation_tree_widget.h")
properties = read("src/ui/properties_panel.cpp")
properties_h = read("src/ui/properties_panel.h")
project_h = read("src/core/project_store.h")
project_cpp = read("src/core/project_store.cpp")
workspace_assets_h = read("src/core/workspace_assets.h")
workspace_assets_cpp = read("src/core/workspace_assets.cpp")
startup = read("src/main.cpp")
cmake = read("CMakeLists.txt")

for token in (
    "performSelectedTreeAction", "showTreeContextMenu", "refreshTreePresentation",
    "restoreProjectWorkspace", "markProjectWorkspaceDirty", "raiseDock",
):
    if token not in main or token not in main_h:
        raise SystemExit(f"FAIL: missing MainWindow workflow method {token}")

for token in ("itemDoubleClicked", "customContextMenuRequested", "CustomContextMenu",
              "propertiesPrimaryAction", "setPrimaryAction", "item->childCount() == 0"):
    if token not in main and token not in properties:
        raise SystemExit(f"FAIL: missing tree/property workflow interaction {token}")

if "setNodeStatus" not in tree or "Qt::UserRole + 1" not in tree:
    raise SystemExit("FAIL: Simulation Tree nodes do not expose dynamic object status")
for key in ("cellZones", "numericalSchemes", "solutionControls", "initialization", "animations"):
    if f'QStringLiteral("{key}")' not in main:
        raise SystemExit(f"FAIL: unsupported tree object {key} has no explicit availability status")
if "primaryActionButton" not in properties_h or "setPrimaryAction" not in properties_h:
    raise SystemExit("FAIL: Properties panel has no wired primary workflow action")

for field in ("geometry_asset", "geometry_kind", "mesh_asset", "mesh_kind",
              "physics_case", "active_case", "physics_summary"):
    if field not in project_h or field not in project_cpp:
        raise SystemExit(f"FAIL: project workspace field is not persisted: {field}")

for token in ("copyWorkspaceAssetIntoProject", "makeWorkspaceAssetReference",
              "resolveWorkspaceAssetReference"):
    if token not in workspace_assets_h or token not in workspace_assets_cpp:
        raise SystemExit(f"FAIL: tested core project asset service is missing {token}")
for token in ("readGmsh", "readOpenFoamPolyMesh", "cadKernelAvailable"):
    if token not in main:
        raise SystemExit(f"FAIL: project workspace restore path is missing {token}")

if "workspace asset references cannot escape" not in read("tests/core_tests.cpp"):
    raise SystemExit("FAIL: project workspace path traversal regression test is missing")
if "restoreCaseReference" not in main or "resolveWorkspaceAssetReference" not in main:
    raise SystemExit("FAIL: project case restore does not validate canonical path containment")
if "rejectDirectorySymlinks" not in workspace_assets_cpp:
    raise SystemExit("FAIL: copied directory assets are not checked for symbolic-link escapes")
if "targetDirectory = canonicalRoot" not in workspace_assets_cpp:
    raise SystemExit("FAIL: project asset copy destination is not rooted in the canonical project directory")
if "workspace_assets.cpp" not in read("cmake/ProjectSettings.cmake"):
    raise SystemExit("FAIL: project asset filesystem service is not part of the core build")
if "Import CAD Geometry" not in startup:
    raise SystemExit("FAIL: Qt startup smoke test does not exercise the Properties action")
if "milestone1_workbench_structure" not in cmake:
    raise SystemExit("FAIL: Milestone 1 structure test is not registered in CTest")

print("PASS: Simulation Tree contextual and double-click workflows are wired.")
print("PASS: Properties panel primary action is present and tested by the startup smoke contract.")
print("PASS: project-relative geometry, mesh, physics and case references are persisted.")
print("PASS: workspace asset copy/restore and path-containment checks are present.")
