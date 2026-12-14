"""Regression checks for the source-independent, project-first case architecture."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(relative: str) -> str:
    path = ROOT / relative
    if not path.is_file():
        raise SystemExit(f"FAIL: missing required source file: {relative}")
    return path.read_text(encoding="utf-8")


def require(content: str, tokens: tuple[str, ...], label: str) -> None:
    missing = [token for token in tokens if token not in content]
    if missing:
        raise SystemExit(f"FAIL: {label} missing contract token(s): {missing}")


main = read("src/app/main_window.cpp")
workflow_h = read("src/backends/openfoam/case_generation_workflow.h")
workflow_cpp = read("src/backends/openfoam/case_generation_workflow.cpp")
project = read("src/core/project_store.h")
project_cpp = read("src/core/project_store.cpp")
physics = read("src/backends/openfoam/physics_configuration.cpp")
physics_header = read("src/backends/openfoam/physics_configuration.h")
scaffold = read("src/backends/openfoam/case_scaffold_generator.cpp")
three_d = read("src/backends/openfoam/three_d_case_generator.cpp")
solution = read("src/ui/solution_controls_dialog.cpp")
cmake = read("CMakeLists.txt")
project_settings = read("cmake/ProjectSettings.cmake")

# The GUI chooses source-specific preparation, then calls one workflow service.
require(main, (
    "CaseGenerationWorkflow::prepare(",
    "CaseGenerationWorkflow{}.generate(",
    "Convert 2D Mesh to 3D Extruded Mesh",
    "m_openFoamPanel->convertGmshMesh",
    "Mesh Required Before Case Generation",
    "OpenFoamCaseScaffoldGenerator::initializeMeshPreparationWorkspace(",
), "MainWindow mesh preparation and case generation integration")
require(workflow_h, (
    "struct CaseGenerationRequest",
    "CaseGenerationPreparation",
    "CaseGenerationPreparation prepare(",
    "struct CaseGenerationWorkflowResult",
    "class CaseGenerationWorkflow final",
    "physics::PhysicsModelKind physicsModel",
), "shared case generation API")
require(workflow_cpp, (
    "ThreeDCaseGenerator::validateConfiguration",
    "VofCaseGenerator::validateConfiguration",
    "EulerianCaseGenerator::validateConfiguration",
    "ThreeDCaseGenerator{}.generate",
    "VofCaseGenerator{}.generate",
    "EulerianCaseGenerator{}.generate",
    "single convergence point",
    "CaseGenerationWorkflow::prepare",
    "writeOpenFoamPostProcessingSetup",
), "physics-model dispatch at the common backend boundary")

# All supported mesh origins feed the same prepared-mesh contract; the native
# polyMesh path must not require Gmsh conversion, while Gmsh preserves it.
require(three_d, (
    "OpenFOAMPolyMesh",
    "constant/polyMesh",
    "cfdw-convert-gmsh-to-foam.sh",
    "meshSource=OpenFOAMPolyMesh",
), "prepared mesh source adapters")

# A CAD/ShipMesher workspace is not a solver case and must not receive Physics,
# numerical, phase or initial-field dictionaries before the actual mesh exists.
require(scaffold, (
    "initializeMeshPreparationWorkspace(",
    ".cfdworkbench-mesh-workspace",
    "workspaceType=meshPreparationOnly",
    "system/blockMeshDict",
    "system/snappyHexMeshDict",
    "minimal controlDict",
), "CAD mesh-preparation workspace")
for forbidden in ("system/fvSchemes", "system/fvSolution", "system/decomposeParDict",
                  "0/U", "constant/physicalProperties", "constant/momentumTransport"):
    # The initializer's implementation must not create solver inputs.
    body_start = scaffold.find("CaseScaffoldResult OpenFoamCaseScaffoldGenerator::initializeMeshPreparationWorkspace")
    body_end = scaffold.find("CaseScaffoldResult OpenFoamCaseScaffoldGenerator::initializeExistingMeshCase", body_start)
    assert forbidden not in scaffold[body_start:body_end], f"mesh workspace initializer creates solver data: {forbidden}"

# Project settings are persisted before generation, while a generated native
# case becomes authoritative and is edited with the native directory browser.
project_setup_start = main.find("void MainWindow::configureProjectSimulationSetup(int initialTab, bool forceProjectSettings)")
project_setup_end = main.find("void MainWindow::configureSolutionControls()", project_setup_start)
project_setup = main[project_setup_start:project_setup_end]
require(project_setup, (
    "metadata.simulation_setup = cfdworkbench::core::serializeProjectSimulationSetup(setup)",
    "native case files become authoritative",
), "project-level simulation settings storage")
for forbidden in ("OpenFoamProjectSettingsService::readFromCase", "OpenFoamProjectSettingsService{}.apply"):
    assert forbidden not in project_setup, f"project settings dialog touches generated native files: {forbidden}"
physics_page_start = main.find("void MainWindow::configurePhysics(const QString& initialPage)")
physics_page_end = main.find("void MainWindow::importGeometry()", physics_page_start)
physics_page = main[physics_page_start:physics_page_end]
require(physics_page, (
    "EngineeringModelSetupDialog dialog",
    "isGeneratedOpenFoamCaseRoot",
    "openNativeOpenFoamCaseBrowser(nativeDirectory)",
), "Physics project-first/native-after-generation routing")
assert "ensureStandardCaseWorkspace" not in physics_page, "opening Physics must not create a case scaffold"

# Mesh-preparation workspace identity persists separately from active solver cases.
require(project, ("std::string mesh_workspace",), "project mesh workspace metadata")
require(project_cpp, ("mesh_workspace=", "metadata.mesh_workspace = optional("), "project workspace persistence")
require(main, (
    "isMeshPreparationWorkspace(const QString& path)",
    "isGeneratedOpenFoamCaseRoot(const QString& path)",
    "metadata.mesh_workspace =",
    "metadata.active_case.clear()",
), "mesh workspace and solver case identity separation")

# Native dictionary editor remains scoped and transactional, preserving user
# edits instead of syncing saved GUI state over them.
require(physics_header, ("enum class PhysicsConfigurationScope", "class PhysicsConfigurationService"),
        "native Physics dictionary service")
require(physics, ("writeAtomically(", "backupDirectory", "transactional rollback",
                  '"system/fvSchemes"', '"system/fvSolution"', '"0/U"'),
        "safe native dictionary editing")

# FV Solution page must stay within screen bounds and its graphical form must scroll.
require(solution, (
    "fvSolutionGraphicalScrollArea", "setWidgetResizable(true)",
    "setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded)",
    "graphicalScroll->setWidget(graphicalPage)", "availableGeometry()",
    "fvSolutionNativeEditor",
), "responsive FV Solution editor")

require(project_settings, (
    "src/backends/openfoam/case_generation_workflow.cpp",
    "src/backends/openfoam/case_generation_workflow.h",
), "build integration")
require(cmake, (
    "add_test(NAME case_flow_architecture_structure",
    "tests/case_flow_architecture_structure_test.py",
), "regression-test integration")

print("PASS: mesh-source adapters, project-first configuration, common physics dispatch, native case authority, CAD workspace separation and responsive FV Solution UI")
