#!/usr/bin/env python3
"""Structural regression checks for the M11 integration extension.

These checks verify source wiring only. They do not replace Windows GUI or
OpenFOAM Foundation 14 runtime validation.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def read(relative: str) -> str:
    return (ROOT / relative).read_text(encoding="utf-8")

main = read("src/app/main_window.cpp")
main_h = read("src/app/main_window.h")
foam_panel = read("src/ui/openfoam_panel.cpp")
physics_ui = read("src/ui/physics_setup_dialog.cpp")
physics = read("src/backends/openfoam/physics_configuration.cpp")
mesh_io = read("src/mesh/mesh_io.cpp")
mesh_io_h = read("src/mesh/mesh_io.h")
three_d = read("src/backends/openfoam/three_d_case_generator.cpp")
three_d_ui = read("src/ui/three_d_case_generator_dialog.cpp")
cavity = read("src/backends/openfoam/lid_driven_cavity_case_generator.cpp")
cavity_ui = read("src/ui/lid_driven_cavity_dialog.cpp")
viewport = read("src/ui/viewport_placeholder.cpp")

checks = []
def require(condition: bool, message: str) -> None:
    checks.append((condition, message))

# Primary button must select the WSL graphical route, not the Windows gmsh.exe batch route.
require('connect(generateMesh, &QAction::triggered, this, [this]() { this->generateGmshMesh(); });' in main,
        "primary Generate Gmsh Mesh action launches interactive workflow")
require('launch.program = "/usr/bin/gmsh";' in main and 'launch.bashrc_path = "/opt/openfoam14/etc/bashrc";' in main,
        "interactive Gmsh launches the installed Ubuntu executable in the OpenFOAM environment")
require('m_gmshSavePollTimer->start();' in main and 'pollInteractiveGmshSave();' in main,
        "interactive Gmsh save watcher is started and polled")
require('QTimer::singleShot(6000, this' in main,
        "save watcher drains final Gmsh writes after the GUI process exits")
require('cfdworkbench_interactive.msh' in main
        and 'Validating interactive Gmsh mesh in background' in main
        and 'loadMeshResult(std::move(*loaded)' in main,
        "stable saved MSH is validated and imported asynchronously into the active viewport")
require('generateGmshMeshBatch()' in main and 'Generate Gmsh Mesh (Batch)' in main,
        "existing batch mesher remains separately available")

# Physical groups and Gmsh 4.1 entity membership are retained in parsed mesh data.
require('physical_groups' in mesh_io_h and 'entity_tags' in mesh_io_h,
        "mesh model stores physical groups and CAD entity association")
require('physical_tags' in mesh_io and 'entity_tag' in mesh_io,
        "MSH parser associates element physical tags with geometric entities")

# Foundation mesh tools use existing OpenFOAM runner with explicit allow-list.
for utility in ("blockMesh", "surfaceFeatureExtract", "snappyHexMesh", "extrudeMesh",
                "topoSet", "createPatch", "renumberMesh", "checkMesh", "transformPoints"):
    require(f'QStringLiteral("{utility}")' in foam_panel or f'QStringLiteral("{utility}")' in main,
            f"{utility} is exposed through the existing WSL utility workflow")

# Independent U and p conditions; actual installed runtime catalogue is queried via foamToC.
require('velocityCondition' in physics_ui and 'pressureCondition' in physics_ui,
        "boundary editor configures U and p independently")
require('velocityAdditionalEntries' in physics and 'pressureAdditionalEntries' in physics,
        "custom Foundation boundary dictionaries can be written per field")
require('inspectBoundaryConditionCatalogue(true)' in main and 'inspectBoundaryConditionCatalogue(false)' in main
        and 'QStringLiteral("foamToC")' in main,
        "GUI can query Foundation 14 incompressibleFluid U and p boundary-condition registries")
require('inspectNumericalSchemeCatalogue()' in main and 'QStringLiteral("-all")' in main,
        "GUI can inspect the installed incompressibleFluid runtime selection tables for scheme availability")

# Time and spatial schemes in both 2D and 3D.
for scheme in ("backward", "CrankNicolson", "Gauss MUSCL", "Gauss LUST grad(U)", "Gauss vanLeer",
               "leastSquares", "cubic", "limited corrected"):
    require(scheme in three_d or scheme in three_d_ui or scheme in physics,
            f"Foundation 14 high-order scheme option exists: {scheme}")
require('PIMPLE' in cavity and 'CrankNicolson' in cavity_ui and 'frontAndBack' in cavity,
        "2D cavity supports transient PIMPLE and retains true empty front/back patches")
require('steadyState' in cavity and 'SIMPLE' in cavity,
        "2D cavity retains steady SIMPLE mode")

# Retain the MSH 4.1 -> MSH 2.2 converter's nested patch update, not the old malformed dotted key.
require('patch_type_entry="entry0/${patch_name}/type"' in three_d
        and 'patch_physical_type_entry="entry0/${patch_name}/physicalType"' in three_d,
        "Foundation 14 polyBoundaryMesh update uses nested entry0 patch paths")
require('actual_poly_type' in three_d and 'actual_physical_type' in three_d,
        "converted patch types are read back and verified before committing the mesh")

# Visible coordinate labels; theme source remains unchanged by the feature patch.
for axis in ("X", "Y", "Z"):
    require(f'QStringLiteral("{axis}")' in viewport, f"CAD viewport triad visibly labels {axis} axis")

failed = [message for ok, message in checks if not ok]
for message in failed:
    print(f"FAIL: {message}")
print(f"{len(checks)} structural checks, {len(failed)} failures")
raise SystemExit(1 if failed else 0)
