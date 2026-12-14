from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def read(path: str) -> str:
    target = ROOT / path
    if not target.is_file():
        raise SystemExit(f"FAIL: missing {path}")
    return target.read_text(encoding="utf-8")

main = read("src/app/main_window.cpp")
main_h = read("src/app/main_window.h")
generator = read("src/ui/three_d_case_generator_dialog.cpp")
generator_h = read("src/ui/three_d_case_generator_dialog.h")
browser = read("src/ui/openfoam_case_browser_dialog.cpp")
browser_h = read("src/ui/openfoam_case_browser_dialog.h")
dictionary_editor = read("src/ui/openfoam_dictionary_dialog.cpp")
tree = read("src/ui/simulation_tree_widget.cpp")
cmake = read("CMakeLists.txt")

# 2D extrusion is a Mesh operation and is persisted before case generation.
assert "void MainWindow::convertPlanarMeshTo3D()" in main
assert "TwoDMeshExtruder::extrude" in main
assert ".openfoam_2d_extrusion.ini" in main
assert "OpenFOAM_2D_Extruded.msh" in main
assert "The planar mesh must first be converted in the Mesh workflow" in main
case_generation = main[main.index("void MainWindow::generateOpenFoamCase()"):
                       main.index("void MainWindow::runSimulation()") if "void MainWindow::runSimulation()" in main[main.index("void MainWindow::generateOpenFoamCase()"):] else len(main)]
assert "TwoDMeshExtruder::extrude" not in case_generation
assert "QInputDialog::getDouble" not in case_generation

# Case generation dialog only chooses case output and displays persisted summaries.
for token in ("threeDCaseNameEdit", "threeDCaseDirectoryEdit", "Saved Physics configuration (read-only)",
              "saved Solution editors", "m_projectSetup.ddt_scheme", "m_projectSetup.convection_scheme"):
    assert token in generator, f"missing saved-project configuration binding: {token}"
for forbidden in ("threeDTimeModeCombo", "threeDDdtSchemeCombo", "threeDConvectionSchemeCombo",
                  "threeDNCorrSpin", "threeDDeltaTSpin", "threeDWriteIntervalSpin"):
    assert forbidden not in generator + generator_h, f"duplicate generation-dialog control remains: {forbidden}"

# Independent native case browser supports browse/edit/create, with relative-path safety.
for token in ("directory_iterator", "safeRelative", "editSelected", "createFile", "createDirectory",
              "OpenFoamDictionaryDialog", "mkpath", "16U * 1024U * 1024U"):
    assert token in browser, f"native case browser capability missing: {token}"
assert ".." in browser and "is_absolute" in browser
assert "openNativeOpenFoamCaseBrowser" in main and "nativeDictionaryBrowser" in tree
assert 'QStringLiteral("system/decomposeParDict")' in dictionary_editor, \
    "native edits to project-managed decomposeParDict must warn before regeneration can replace them"
assert "src/ui/openfoam_case_browser_dialog.cpp" in cmake

# Regenerating a managed case must explicitly preserve non-colliding user files,
# optional system/functions include fragments and compatible results. New
# generated dictionaries own colliding managed paths.
case_generator_core = read("src/backends/openfoam/three_d_case_generator.cpp")
for token in ("mergePreservedCaseEntries", "sameFileContents", "system/functions",
              "isNumericTimeDirectory", "isProcessorDirectory"):
    assert token in case_generator_core, f"missing managed-case preservation contract: {token}"

# Run Simulation must never pass a Gmsh-only case to foamRun. It first detects
# the incomplete native polyMesh, invokes the staged conversion/checkMesh,
# and resumes only the pending run after conversion and model-contract checks.
run_start = main.index("void MainWindow::runSimulation()")
run_end = main.index("void MainWindow::startSimulationForCase(", run_start)
run_source = main[run_start:run_end]
for token in ("constant/polyMesh", "points", "faces", "owner", "neighbour", "boundary",
              "convertGmshMesh(QString(), caseDirectory, true)", "m_pendingSolverRunCase",
              "m_pendingSolverRunMode"):
    assert token in run_source, f"missing safe mesh-preflight/auto-convert behaviour in Run Simulation: {token}"
conversion_callback = main[main.index("meshConversionFinished"):main.index("void MainWindow::raiseDock")]
for token in ("validateConvertedMesh", "checkMeshStatus", "resumeRequestedRun",
              "startSimulationForCase(caseDirectory, requestedMode)"):
    assert token in conversion_callback, f"missing conversion completion validation/resume: {token}"

# The optional include directory is made available in generated cases and in
# older cases when the user opens its native browser entry. Function objects
# themselves remain in controlDict/functions, as in OpenFOAM.
assert '"system/functions"' in case_generator_core
assert 'initialRelativeDirectory == QStringLiteral("system/functions")' in main
assert 'QStringLiteral("Function Objects — system/controlDict/functions")' in tree
assert 'QStringLiteral("Optional Function Include Files — system/functions/")' in tree

# Parallel decomposition is a distinct Solution concern and writes decomposeParDict.
assert 'QStringLiteral("Parallel Processing (decomposeParDict)")' in tree
assert 'QStringLiteral("parallelProcessing")' in tree
assert 'openNativeOpenFoamDictionary(QStringLiteral("system/decomposeParDict"))' in main

# The action is only enabled when a planar mesh is loaded.
assert 'action->setEnabled(hasProject && m_currentMesh != nullptr && m_currentMesh->topological_dimension == 2)' in main

# Retain the prior live workflow code paths in the cumulative source.
for path in ("src/ui/solver_monitoring_widgets.cpp", "src/ui/post_processing_widgets.cpp",
             "src/backends/openfoam/solver_execution.cpp"):
    assert (ROOT / path).is_file(), f"retained M17.1.1 component missing: {path}"
playback = read("src/ui/post_processing_widgets.cpp")
for token in ("postProcessingPreviousTime", "postProcessingPlayTime", "postProcessingPauseTime",
              "postProcessingNextTime", "stepTransientPlayback", "startTransientPlayback",
              "stopTransientPlayback"):
    assert token in playback, f"retained animation transport source missing: {token}"

print("PASS: M17.2 configuration ownership, Mesh-stage 2D extrusion, output-only case generation, native case browser and parallel Solution entry verified.")
