from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(relative: str) -> str:
    path = ROOT / relative
    if not path.is_file():
        raise SystemExit(f"FAIL: missing source file {relative}")
    return path.read_text(encoding="utf-8")


main = read("src/app/main_window.cpp")
workflow = read("src/backends/openfoam/case_generation_workflow.cpp")
solution_cpp = read("src/ui/solution_controls_dialog.cpp")
solution_h = read("src/ui/solution_controls_dialog.h")
setup_cpp = read("src/core/project_simulation_setup.cpp")
three_d_dialog = read("src/ui/three_d_case_generator_dialog.cpp")
scaffold = read("src/backends/openfoam/case_scaffold_generator.cpp")

case_start = main.index("void MainWindow::generateOpenFoamCase()")
case_end = main.find("\nvoid MainWindow::generateLidDrivenCavityCase()", case_start)
case_body = main[case_start:case_end]
for obsolete in ("Create Blank Case Scaffold", "Generate Case From Loaded Gmsh Mesh",
                 "OpenFoamCaseScaffoldGenerator{}.generate(scaffoldConfiguration)"):
    assert obsolete not in case_body, f"obsolete case-generation branch remains: {obsolete}"
for token in ("Project Simulation Setup Required", "configureProjectSimulationSetup(-1, true)",
              "Unsupported Physics Model", "selectedPhysicsModel != \"singlePhase\"",
              "projectRoot / \"case\" / \"OpenFOAM14\"",
              "m_activeProject->directory / \"case\" / \"OpenFOAM14\"",
              "Convert 2D Mesh to 3D Extruded Mesh", "OpenFOAM_2D_Extruded.msh",
              "configuration.extrudedTwoDimensional = true", "CaseGenerationWorkflow::prepare(",
              "CaseGenerationWorkflow{}.generate(", "Mesh Required Before Case Generation"):
    assert token in case_body, f"unified project-first workflow lacks {token}"

# The backend owns the single physics dispatch; MainWindow is not allowed to
# call the individual model generators directly.
for token in ("ThreeDCaseGenerator{}.generate", "VofCaseGenerator{}.generate", "EulerianCaseGenerator{}.generate"):
    assert token in workflow, f"backend workflow is missing {token}"
assert "writeOpenFoamPostProcessingSetup" in workflow, "shared workflow must install optional function objects"
for token in ("ThreeDCaseGenerator{}.generate", "VofCaseGenerator{}.generate", "EulerianCaseGenerator{}.generate"):
    assert token not in case_body, f"MainWindow bypasses the unified workflow: {token}"

# Gmsh conversion remains source-specific, and native polyMesh bypasses it.
assert "m_openFoamPanel->convertGmshMesh" in main, "Gmsh-to-OpenFOAM conversion route was removed"
assert "OpenFOAMPolyMesh" in workflow or "OpenFOAMPolyMesh" in read("src/backends/openfoam/three_d_case_generator.cpp")

# Physics remains project/mesh-bound before generation and native-file based after.
physics_start = main.index("void MainWindow::configurePhysics(const QString& initialPage)")
physics_end = main.find("\nvoid MainWindow::importGeometry()", physics_start)
physics = main[physics_start:physics_end]
assert "EngineeringModelSetupDialog dialog" in physics
assert "openNativeOpenFoamCaseBrowser(nativeDirectory)" in physics
assert "ensureStandardCaseWorkspace" not in physics

# Project setup persists metadata only, while generated case files become authoritative.
setup_start = main.index("void MainWindow::configureProjectSimulationSetup(int initialTab, bool forceProjectSettings)")
setup_end = main.find("\nvoid MainWindow::configureSolutionControls()", setup_start)
project_setup = main[setup_start:setup_end]
assert "metadata.simulation_setup = cfdworkbench::core::serializeProjectSimulationSetup(setup)" in project_setup
assert "native case files become authoritative" in project_setup
for forbidden in ("OpenFoamProjectSettingsService::readFromCase", "OpenFoamProjectSettingsService{}.apply",
                  "writeOpenFoamPostProcessingSetup"):
    assert forbidden not in project_setup, f"project setup touches native case files: {forbidden}"

# The case-name/output dialog consumes the saved common project setup.
for field in ("m_projectSetup.start_from", "m_projectSetup.pressure_velocity_coupling",
              "m_projectSetup.parallel_processing_enabled", "m_projectSetup.ddt_scheme"):
    assert field in three_d_dialog, f"case generator dialog does not consume {field}"

# The ShipMesher path creates only a mesh workspace. It does not pre-write solver settings.
ship_start = main.index("void MainWindow::generateShipMesherCase()")
ship_end = main.find("\nvoid MainWindow::generateOpenFoamCase()", ship_start)
ship = main[ship_start:ship_end]
assert "initializeMeshPreparationWorkspace" in ship
assert "metadata.mesh_workspace" in ship
assert "metadata.active_case.clear()" in ship and "metadata.physics_case.clear()" in ship
assert "configureProjectSimulationSetup(-1, true)" not in ship

# Mesh workspace initializer does not create simulation dictionaries/fields.
ws_start = scaffold.index("CaseScaffoldResult OpenFoamCaseScaffoldGenerator::initializeMeshPreparationWorkspace")
ws_end = scaffold.index("CaseScaffoldResult OpenFoamCaseScaffoldGenerator::initializeExistingMeshCase", ws_start)
for forbidden in ("system/fvSchemes", "system/fvSolution", "system/decomposeParDict", "0/U", "constant/physicalProperties"):
    assert forbidden not in scaffold[ws_start:ws_end], f"mesh workspace initializes solver settings: {forbidden}"

# fvSolution UI remains responsive, scrollable, and retains native dictionary access.
for token in ("fvSolutionGraphicalScrollArea", "setWidgetResizable(true)",
              "setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded)",
              "graphicalScroll->setWidget(graphicalPage)", "availableGeometry()", "fvSolutionNativeEditor"):
    assert token in solution_cpp, f"fvSolution layout fix missing {token}"
assert "m_fieldSolverTable" in solution_h
assert "serializeProjectSimulationSetup" in setup_cpp
assert "validateProjectSimulationSetup" in setup_cpp


# VOF and Eulerian retain separate project-level settings while the legacy
# multiphase_model_setup remains only a backwards-compatible active mirror.
for token in ("metadata.vof_model_setup", "metadata.eulerian_model_setup",
              "serializedMultiphaseSetupForModel", "storeMultiphaseSetupForModel"):
    assert token in main, f"model-specific project configuration cache missing {token}"
assert "selected != QStringLiteral(\"vof\") && selected != QStringLiteral(\"eulerian\")" in main
assert "multiphase_model_setup" in read("src/core/project_store.cpp")

print("PASS: project-first case lifecycle, source-specific Gmsh conversion, native polyMesh path, shared physics dispatch, CAD workspace separation and responsive fvSolution editor")
