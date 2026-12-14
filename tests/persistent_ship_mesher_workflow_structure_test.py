from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(path: str) -> str:
    file = ROOT / path
    if not file.is_file():
        raise SystemExit(f"FAIL: missing expected source {path}")
    return file.read_text(encoding="utf-8")


cmake = read("CMakeLists.txt")
main_h = read("src/app/main_window.h")
main_cpp = read("src/app/main_window.cpp")
settings_cpp = read("src/backends/openfoam/physics_configuration.cpp")
scaffold_cpp = read("src/backends/openfoam/case_scaffold_generator.cpp")
mesher_dialog_h = read("src/ui/ship_mesher_dialog.h")
mesher_dialog_cpp = read("src/ui/ship_mesher_dialog.cpp")
mesher_setup_script = read("tools/ShipMesher/setup_python.ps1")
mesher_requirements = read("tools/ShipMesher/requirements.txt")

for token in (
    "src/ui/ship_mesher_dialog.cpp",
    "src/ui/ship_mesher_dialog.h",
    '"${PROJECT_SOURCE_DIR}/tools/ShipMesher"',
    'DESTINATION tools/ShipMesher',
):
    if token not in cmake:
        raise SystemExit(f"FAIL: ShipMesher CMake integration missing {token}")

for token in (
    "generateShipMesherCase",
    "QProcess* m_shipMesherProcess",
    "QProgressDialog* m_shipMesherProgressDialog",
):
    if token not in main_h:
        raise SystemExit(f"FAIL: MainWindow ShipMesher declaration missing {token}")

for token in (
    'actionGenerateShipMesherCase',
    'Create CAD Mesh Workspace (ShipMesher — Beta)',
    'QProcess::readyReadStandardOutput',
    'QProcess::finished',
    'OpenFoamCaseScaffoldGenerator::initializeMeshPreparationWorkspace',
    'metadata.mesh_workspace',
    'metadata.active_case.clear()',
    'metadata.physics_case.clear()',
    'ShipMesher workspace is outside the project directory',
    'run.insert(QStringLiteral("run_openfoam"), false)',
    'm_activeProject->metadata.active_case.clear()',
    'm_activeProject->metadata.physics_case.clear()',
    'OpenFOAM Case Is Running',
    'discoverShipMesherPython',
    'validateShipMesherPython',
    'from pyparsing import DelimitedList',
    'CPython 3.10, 3.11, 3.12 or 3.13',
):
    if token not in main_cpp:
        raise SystemExit(f"FAIL: persistent case/ShipMesher workflow missing {token}")

# ShipMesher only prepares a mesh workspace. Its dictionaries and geometry are
# retained, but the workspace must not become an active solver case.
case_workflow_start = main_cpp.index("void MainWindow::generateOpenFoamCase()")
case_workflow_end = main_cpp.find("\nvoid MainWindow::", case_workflow_start + 10)
case_workflow = main_cpp[case_workflow_start:case_workflow_end]
for obsolete in ("Create Blank Case Scaffold", "Generate Case From Loaded Gmsh Mesh",
                 "OpenFoamCaseScaffoldGenerator{}.generate(scaffoldConfiguration)"):
    if obsolete in case_workflow:
        raise SystemExit(f"FAIL: obsolete blank-scaffold/Gmsh chooser remains: {obsolete}")
for token in (
    "const auto defaultDirectory = projectRoot / \"case\" / \"OpenFOAM14\";",
    "const auto defaultDirectory = m_activeProject->directory / \"case\" / \"OpenFOAM14\";",
    "Convert 2D Mesh to 3D Extruded Mesh",
    "CaseGenerationWorkflow::prepare(",
    "CaseGenerationWorkflow{}.generate(",
):
    if token not in case_workflow:
        raise SystemExit(f"FAIL: unified project-first case workflow missing {token}")

setup_start = main_cpp.index("void MainWindow::configureProjectSimulationSetup(int initialTab, bool forceProjectSettings)")
setup_end = main_cpp.find("\nvoid MainWindow::configureSolutionControls()", setup_start)
project_setup_workflow = main_cpp[setup_start:setup_end]
for forbidden in ("OpenFoamProjectSettingsService::readFromCase",
                  "OpenFoamProjectSettingsService{}.apply",
                  "writeOpenFoamPostProcessingSetup"):
    if forbidden in project_setup_workflow:
        raise SystemExit(f"FAIL: project setup modifies/reads native case files: {forbidden}")
if "metadata.simulation_setup = cfdworkbench::core::serializeProjectSimulationSetup(setup)" not in project_setup_workflow:
    raise SystemExit("FAIL: project Simulation settings are not persisted before case generation")
if "m_openFoamPanel->convertGmshMesh" not in main_cpp:
    raise SystemExit("FAIL: Gmsh-to-polyMesh conversion route was removed")

for token in (
    "ProjectSimulationSetupWriteResult",
    "readFromCase",
    "writeAtomically",
    ".cfdworkbench-backups",
    "system/controlDict",
    "system/fvSchemes",
    "system/fvSolution",
):
    if token not in settings_cpp:
        raise SystemExit(f"FAIL: active-case settings writer missing {token}")

for token in (
    '"constant/polyMesh"',
    '".cfdworkbench-external-mesh-case"',
):
    if token not in scaffold_cpp:
        raise SystemExit(f"FAIL: external mesh case initializer missing {token}")

for token in ("STEP file", "Computational domain", "Mesh refinement", "Enable hull prism layers"):
    if token not in mesher_dialog_cpp:
        raise SystemExit(f"FAIL: ShipMesher settings dialog missing {token}")
if "struct ShipMesherSettings" not in mesher_dialog_h:
    raise SystemExit("FAIL: ShipMesher settings contract is missing")
for token in ("3.10", "3.11", "3.12", "3.13", "-m venv", "cadquery", "DelimitedList"):
    if token not in mesher_setup_script:
        raise SystemExit(f"FAIL: managed ShipMesher Python setup is missing {token}")
if "cadquery==2.8.0; python_version >= \"3.11\"" not in mesher_requirements:
    raise SystemExit("FAIL: CadQuery 2.8.0 must be selected for Python 3.11+")
if "cadquery==2.6.1; python_version < \"3.11\"" not in mesher_requirements:
    raise SystemExit("FAIL: CadQuery 2.6.1 must remain available for Python 3.10")
if "pyparsing>=3.1.2,<4" not in mesher_requirements:
    raise SystemExit("FAIL: pyparsing version range is not pinned to the DelimitedList-compatible major release")
if "_CFDWORKBENCH_REQUIRE_VTK_DEFAULT ON" not in cmake:
    raise SystemExit("FAIL: fresh Windows GUI builds must require the original Qt-enabled VTK viewport frontend")

print("PASS: project-first case generation, preserved ShipMesher initialization, and asynchronous mesher GUI integration are structurally wired.")
