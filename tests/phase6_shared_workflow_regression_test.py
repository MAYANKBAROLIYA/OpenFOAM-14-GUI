#!/usr/bin/env python3
"""Phase 6 regression guards for shared single-phase/VOF/Eulerian workflows.

These checks are source contracts. They do not replace MSVC/Qt/VTK compilation
or execution of Foundation 14 cases on the user's Windows/WSL installation.
"""
from __future__ import annotations

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(relative: str) -> str:
    path = ROOT / relative
    assert path.is_file(), f"missing source file: {relative}"
    return path.read_text(encoding="utf-8")


def require(source: str, fragment: str, description: str) -> None:
    assert fragment in source, f"{description}: missing {fragment!r}"


main = read("src/app/main_window.cpp")
workflow = read("src/backends/openfoam/case_generation_workflow.cpp")
three_d = read("src/backends/openfoam/three_d_case_generator.cpp")
solver = read("src/backends/openfoam/solver_execution.cpp")
viewport = read("src/ui/results_viewport_vtk.cpp")
stub_viewport = read("src/ui/results_viewport_stub.cpp")
physics = read("src/physics/multiphase_model.cpp")
windows_script = read("scripts/build-test-windows.ps1")

# A planar XY mesh must be routed through its saved extrusion to the selected
# VOF/Eulerian generator, while legacy single-phase still uses ThreeDCaseGenerator.
method_start = main.index("void MainWindow::generateOpenFoamCase()")
two_d_start = main.index(
    "if (m_currentMesh && m_currentMesh->topological_dimension == 2)", method_start
)
three_d_start = main.index(
    "if (m_currentMesh && m_currentMesh->topological_dimension == 3)", two_d_start
)
two_d = main[two_d_start:three_d_start]
for fragment, description in (
    (".openfoam_2d_extrusion.ini", "saved extrusion metadata"),
    ("OpenFOAM_2D_Extruded.msh", "saved extrusion mesh"),
    ("CaseGenerationWorkflow::prepare(", "2D prepared-mesh preflight"),
    ("CaseGenerationWorkflow{}.generate(", "2D case generation through shared service"),
    ('generationRequest.projectSetup = projectSetup', "2D project monitoring settings passed to the backend"),
    ('result.postProcessingWarning', "2D optional monitoring failure reporting"),
):
    require(two_d, fragment, description)
assert "saved extrusion" in two_d.lower() or "extrudedmeshload.mesh" in two_d.lower()
for token in ("ThreeDCaseGenerator{}.generate", "VofCaseGenerator{}.generate", "EulerianCaseGenerator{}.generate"):
    require(workflow, token, "shared service dispatch for 2D/3D generated cases")
assert "metadata.active_case" in two_d, "2D generated case must be saved as the active project case"
require(two_d, "CaseGenerationWorkflow::prepare(", "validate and synchronize 2D project settings")
require(two_d, "generationRequest.projectSetup = projectSetup", "pass synchronized settings into the common generator")
require(two_d, 'projectRoot / "case" / "OpenFOAM14"', "2D Gmsh cases use the unified project case root")
assert "configureForceMonitorForPhysics" not in main, "monitor field generation should not remain in MainWindow"
require(workflow, 'monitor.force_pressure_field = "p"', "model-aware force monitoring uses static pressure")
require(workflow, '"alphaRhoPhi." + multiphase.phases.front().name', "Eulerian mass flux is selected in shared backend")

# Both imported VOF and Eulerian cases must be recognized by the shared
# conversion/checkMesh/run helper lifecycle.
for source, name in ((three_d, "conversion helper refresh"), (main, "Workbench case management")):
    require(source, ".cfdworkbench-eulerian-generated", f"{name}: Eulerian generated marker")
require(three_d, "template=importedMesh3DEulerian", "Eulerian helper marker template validation")
require(main, "EulerianCaseGenerator::validateGeneratedCase", "Eulerian checkMesh preflight")
require(main, "generatedM5Case", "shared run preflight")
require(solver, 'result.solver != "multiphaseEuler"', "solver dispatcher must reject non-Eulerian solver selection")

# Native case output and restoration: generated OpenFOAM dictionaries and
# numeric time folders stay together in the project's case root.
for directory in (
    "case/OpenFOAM14_2D_VOF", "case/OpenFOAM14_2D_Eulerian",
    "case/OpenFOAM14_VOF", "case/OpenFOAM14_Eulerian",
):
    require(main, directory, f"project case discovery for {directory}")
require(main, "m_activeProject->metadata.active_case = caseReference",
        "persist active OpenFOAM case reference")
require(main, "m_activeProject->metadata.physics_case = caseReference",
        "persist the same OpenFOAM case as the Physics configuration target")
require(main, "OpenFOAM time directories", "document native time-directory placement")

# 2D coordinate UI: all XY fields must be in the form; Z is hidden for planar
# meshes and the extrusion direction is filled from the actual mesh bounds.
for fragment, description in (
    ('"Box minimum X [m]:"', "minimum X input"),
    ('"Box minimum Y [m]:"', "minimum Y input"),
    ('"Box maximum X [m]:"', "maximum X input"),
    ('"Box maximum Y [m]:"', "maximum Y input"),
    ('"Box minimum Z [m] (3D only):"', "3D minimum Z input"),
    ('"Box maximum Z [m] (3D only):"', "3D maximum Z input"),
    ("planarTwoDimensionalMesh ? 0.0 : gz->value()", "2D gravity is in-plane"),
    ("bounds.bounds_min.z", "automatic 2D extrusion lower Z bound"),
    ("bounds.bounds_max.z", "automatic 2D extrusion upper Z bound"),
):
    require(main, fragment, description)

# Phase-fraction presentation and Eulerian velocity vector arrays.
require(viewport, '"paraview-bwr"', "blue-white-red phase-fraction colour map")
require(viewport, "Blue → White → Red (ParaView)", "phase-fraction colour-map option")
require(viewport, "dataRange[0] = 0.0", "fixed lower volume-fraction colour range")
require(viewport, "dataRange[1] = 1.0", "fixed upper volume-fraction colour range")
require(viewport, 'field.startsWith(QStringLiteral("U."))', "phase-specific velocity vector recognition")
require(viewport, "velocityField ? 3 : 1", "phase-specific velocity component validation")
require(viewport, "const bool vectorWorkspace", "vector workspace routing")
require(viewport, "GetArray(vectorName.constData())", "selected phase vector is resolved")
require(viewport, "streamTracer->SetInputArrayToProcess(0, 0, 0", "streamline field follows phase selection")

# Every public ResultsViewport overload must be link-complete in both backend
# variants. The no-VTK build is used when an optional VTK SDK is unavailable.
require(stub_viewport, "const cfdworkbench::openfoam::VisualizationCaseInfo&",
        "no-VTK overload used by asynchronous live-result attachment")

# Phase 7: the Windows validation helper must build *all* targets before CTest,
# avoiding CTest's prior Not Run/missing-executable issue.
require(windows_script, "cmake --build --preset windows-release", "Windows all-target build command")
require(windows_script, "ctest --test-dir", "Windows CTest command")
require(windows_script, "[switch]$Launch", "optional Windows GUI launch switch")
assert "--target CFDWorkbench" not in windows_script, "test targets must not be skipped by a GUI-only build"

print("Phase 6 shared-workflow regression guards: PASS")
print("Phase 7 Windows all-target validation workflow: PASS")
print("Note: source checks are not a Windows Qt/VTK build or Foundation 14 CFD runtime test.")
