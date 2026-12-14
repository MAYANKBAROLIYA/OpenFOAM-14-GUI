#!/usr/bin/env python3
"""Static contract checks for the Phase 1 Qt workbench structure."""

from pathlib import Path
import json
import sys

ROOT = Path(__file__).resolve().parents[1]


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> int:
    cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    main_window = (ROOT / "src/app/main_window.cpp").read_text(encoding="utf-8")
    main_header = (ROOT / "src/app/main_window.h").read_text(encoding="utf-8")
    tree = (ROOT / "src/ui/simulation_tree_widget.cpp").read_text(encoding="utf-8")
    viewport = (ROOT / "src/ui/viewport_placeholder.cpp").read_text(encoding="utf-8")
    preferences = (ROOT / "src/ui/preferences_dialog.cpp").read_text(encoding="utf-8")
    presets = json.loads((ROOT / "CMakePresets.json").read_text(encoding="utf-8"))

    required_menus = [
        "menuFile", "menuEdit", "menuView", "menuGeometry", "menuMesh", "menuPhysics",
        "menuMaterials", "menuBoundaryConditions", "menuSolution", "menuResults", "menuTools", "menuHelp",
    ]
    for menu in required_menus:
        require(menu in main_window, f"Missing required menu declaration: {menu}")

    required_docks = [
        "dockSimulationTree", "dockProperties", "dockConsoleProgress", "dockOpenFoamIntegration",
    ]
    for dock in required_docks:
        require(dock in main_window, f"Missing required dock: {dock}")

    for feature in ["topToolBar", "viewportPlaceholder", "simulationTree", "propertiesPanel"]:
        require(feature in main_window or feature in tree or feature in viewport,
                f"Missing Phase 1 UI component: {feature}")

    require("restoreState" in main_window and "saveState" in main_window,
            "Dock/window layout persistence hooks are missing")
    require("toggleViewAction" in main_window, "Dock visibility actions are missing from the View menu")
    require("Reset Window Layout" in main_window, "Reset layout command is missing")
    require("restoreLayoutOnStartup" in preferences, "Startup layout preference is missing")
    require("themeSelector" in preferences, "Theme selector is missing")
    require("uiContractErrors" in main_header and "qt_widgets_startup_smoke" in cmake,
            "GUI startup contract test is not wired into CTest")
    require("src/ui/viewport_placeholder.cpp" in cmake,
            "Viewport source is not registered in the Qt application target")
    require("qt_add_executable(CFDWorkbench" in cmake,
            "Qt application target should use qt_add_executable()")
    require(any(preset["name"] == "windows-msvc2022" for preset in presets["configurePresets"]),
            "Windows MSVC 2022 configure preset is missing")

    require("bottomConsoleProgressPanel" in main_window and "Simulation Progress" in main_window,
            "Compact Console / Simulation Progress bottom workspace is missing")
    require("mainViewportTabs" in main_window and "Residuals" in main_window and "Pressure" in main_window,
            "Central tabbed results and monitor workspace is missing")
    print("PASS: Phase 1 menus, compact dock set, central workspace, toolbar, tree, properties and preferences are declared.")
    print("PASS: layout persistence, reset-layout command and GUI startup smoke test are wired.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (AssertionError, KeyError, json.JSONDecodeError) as error:
        print(f"FAIL: {error}", file=sys.stderr)
        raise SystemExit(1)
