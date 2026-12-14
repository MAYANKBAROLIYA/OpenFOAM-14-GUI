#!/usr/bin/env python3
"""Source integration checks for Milestone 4's 3D engineering setup."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")

def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(f"Milestone 4 source check failed: {message}")

service_h = read("src/physics/engineering_model_setup.h")
service_cpp = read("src/physics/engineering_model_setup.cpp")
dialog_h = read("src/ui/engineering_model_setup_dialog.h")
dialog_cpp = read("src/ui/engineering_model_setup_dialog.cpp")
main_cpp = read("src/app/main_window.cpp")
project_h = read("src/core/project_store.h")
project_cpp = read("src/core/project_store.cpp")
settings = read("cmake/ProjectSettings.cmake")
cmake = read("CMakeLists.txt")

for api in (
    "discoverMeshModelDefinitions", "makeDefaultEngineeringModelConfiguration",
    "validateEngineeringModelConfiguration", "serializeEngineeringModelConfiguration",
    "deserializeEngineeringModelConfiguration", "meshModelSignature",
):
    require(api in service_h and api in service_cpp, f"core service API {api} is declared and implemented")

for token in (
    "physical_volume_groups", "unassigned_volume_cells", "ambiguous_boundary_faces",
    "VelocityInlet", "PressureOutlet", "NoSlipWall", "Symmetry", "ZeroGradient",
    "pressureReferenceCell", "turbulenceIntensity", "turbulenceLengthScale",
):
    require(token in service_cpp, f"engineering model validates/supports {token}")

for token in (
    "engineeringMaterialNameEdit", "engineeringDensitySpin", "engineeringNuSpin",
    "engineeringCellZoneTable", "engineeringBoundaryConditionTable",
    "engineeringInitialPressureSpin", "engineeringPressureReferenceCellSpin",
    "engineeringTurbulenceIntensitySpin", "Save Engineering Model",
):
    require(token in dialog_cpp, f"the imported-mesh dialog exposes {token}")

require("EngineeringModelSetupDialog" in dialog_h and "configuration() const" in dialog_h,
        "the imported-mesh setup dialog exposes its typed configuration")
require("validateEngineeringModelConfiguration(*m_mesh, candidate)" in dialog_cpp
        and "Engineering Model Validation" in dialog_cpp,
        "the dialog validates before closing and keeps invalid user input editable")
require("availableGeometry()" in dialog_cpp and "setMaximumSize(targetWidth, targetHeight)" in dialog_cpp,
        "the 3D dialog fits within the active screen's usable area")
require(dialog_cpp.index("root->addWidget(scroll, 1)") < dialog_cpp.index("root->addWidget(buttons)"),
        "the form scrolls while the Save/Cancel action footer remains outside the scroll area")
require("closed domain with wall/symmetry boundaries is valid" in dialog_cpp,
        "the dialog explains that mesh-check and closed-domain cases do not require artificial inlet/outlet patches")
require("m_currentMesh->topological_dimension == 2 || m_currentMesh->topological_dimension == 3" in main_cpp,
        "MainWindow selects project-first engineering setup for imported 2D and 3D meshes")
require("EngineeringModelSetupDialog dialog" in main_cpp,
        "MainWindow launches the integrated imported-mesh model editor")
require("serializeEngineeringModelConfiguration(configuration)" in main_cpp,
        "accepted engineering settings are serialized into the project")
require("deserializeEngineeringModelConfiguration(savedEngineeringModel)" in main_cpp
        and "Restoring project mesh in background" in main_cpp,
        "saved engineering settings are restored and checked after asynchronous mesh restoration")
require("metadata.engineering_model.clear()" in main_cpp,
        "new geometry/mesh invalidates stale mesh-bound model assignments")
require("PhysicsConfigurationService::discoverPatches" in main_cpp,
        "legacy case-based Phase 6 physics path remains available")

require("std::string engineering_model;" in project_h,
        "project metadata includes the optional saved engineering-model field")
require('"engineering_model="' in project_cpp and 'optional("engineering_model")' in project_cpp,
        "project save/open round-trips the engineering-model field")
require("engineering_model_setup.cpp" in settings and "engineering_model_setup.h" in settings,
        "the service is part of the portable core target")
require("engineering_model_setup_dialog.cpp" in cmake,
        "the new dialog is part of the Windows Qt target")
require("engineering_model_setup_contract" in cmake,
        "the dedicated service contract test is registered")

# Guard the core design split: M4 stores model intent; M5 owns case writing.
require("case generation happens afterward" in dialog_cpp.lower(),
        "the user-facing workflow clearly configures project physics before generating a case")
require("TwoDMeshExtruder::extrude" in main_cpp and "extrudedTwoDimensional = true" in main_cpp,
        "imported 2D meshes are extruded into a one-cell-thick OpenFOAM case after project configuration")

print("Milestone 4 source integration checks passed")
