#!/usr/bin/env python3
"""Source integration checks for Milestone 5's imported-mesh 3D case workflow."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(f"Milestone 5 source check failed: {message}")


core_h = read("src/backends/openfoam/three_d_case_generator.h")
core_cpp = read("src/backends/openfoam/three_d_case_generator.cpp")
dialog_h = read("src/ui/three_d_case_generator_dialog.h")
dialog_cpp = read("src/ui/three_d_case_generator_dialog.cpp")
main_cpp = read("src/app/main_window.cpp")
panel_h = read("src/ui/openfoam_panel.h")
panel_cpp = read("src/ui/openfoam_panel.cpp")
settings = read("cmake/ProjectSettings.cmake")
cmake = read("CMakeLists.txt")

for token in (
    "ThreeDCaseConfiguration", "validateConfiguration", "generate(",
    "validateGeneratedCase", "validateConvertedMesh", "CaseTimeMode",
):
    require(token in core_h and token in core_cpp, f"portable 3D case API {token} is implemented")

for token in (
    'solver          incompressibleFluid;',
    'viscosityModel  constant;', 'nu              ', 'density_kg_m3=', 'dynamic_viscosity_pa_s=',
    'simulationType  laminar;', 'simulationType  RAS;',
    'steadyState', 'Euler', 'SIMPLE', 'PIMPLE',
    'cfdw-patch-types.tsv', 'cfdw-cell-zones.tsv',
    'cfdw-convert-gmsh-to-foam.sh', 'cfdw-check-mesh.sh',
):
    require(token in core_cpp, f"generated 3D case contains/handles {token}")

momentum_renderer = core_cpp.split('std::string renderMomentumTransport', 1)[1].split('std::string renderControlDict', 1)[0]
control_renderer = core_cpp.split('std::string renderControlDict', 1)[1].split('std::string renderFvSchemes', 1)[0]
require('simulationType  LES;' in core_cpp and 'Smagorinsky' in core_cpp and 'WALE' in core_cpp and 'cubeRootVol' in core_cpp,
        "Foundation 14 LES models write required native model/turbulence/delta entries")
require('model           ' in core_cpp and 'kEpsilon' in core_cpp and 'kOmegaSST' in core_cpp
        and 'viscosityModel  Newtonian;' in momentum_renderer
        and 'solver          incompressibleFluid;' in control_renderer
        and 'application' not in control_renderer,
        "laminar/RAS models and Foundation 14 modular solver dictionary format are generated")
physical_renderer = core_cpp.split('std::string renderPhysicalProperties', 1)[1].split('std::string renderMomentumTransport', 1)[0]
require('nu              ' in physical_renderer and 'rho             ' in physical_renderer
        and 'system/cfdw-model.properties' in core_cpp,
        "physicalProperties writes Foundation 14 kinematic nu and rho; mu is retained as Workbench input metadata")
require(' -format msh2 -setnumber Mesh.Binary 0 -o ' in core_cpp
        and 'source_openfoam_msh22.msh2' in core_cpp,
        "Gmsh exports a separate ASCII MSH 2.2 conversion without modifying the source asset")
require('gmshToFoam "$converted_mesh"' in core_cpp
        and 'foamDictionary' in core_cpp and 'checkMesh' in core_cpp,
        "the conversion helper runs Foundation gmshToFoam, patch-type mapping and checkMesh")
require('deployment_started=1' in core_cpp and 'constant/polyMesh.cfdw-backup' in core_cpp
        and 'mktemp -d /tmp/cfdw-m5-convert.XXXXXX' in core_cpp,
        "M5 conversion stages outside whitespace-containing paths and restores previous polyMesh on failed deployment")
require('mktemp -d /tmp/cfdw-m5-checkmesh.XXXXXX' in core_cpp
        and 'system/cfdw-check-mesh.sh' in core_cpp,
        "already-converted M5 cases have a staged checkMesh helper")
require('generationState=complete' in core_cpp and 'cfdw-stage-' in core_cpp,
        "case generation is staged, validated and committed without overwriting an unmanaged directory")
require('gmsh_type != 4' in core_cpp and 'gmsh_type != 5' in core_cpp
        and 'gmsh_type != 6' in core_cpp and 'gmsh_type != 7' in core_cpp,
        "unsupported high-order or unsupported volume element types are rejected before conversion")

require('ThreeDCaseGeneratorDialog' in dialog_h and 'configuration() const' in dialog_h,
        "the integrated dialog exposes a typed 3D generation configuration")
for token in (
    'threeDCaseNameEdit', 'threeDCaseDirectoryEdit',
    'saved Physics configuration', 'result.timeMode', 'result.convectionScheme',
    'does not edit fvSchemes', 'Generate Case',
):
    require(token.lower() in dialog_cpp.lower(), f"the output-only case dialog consumes saved settings or presents {token}")
require('threeDTimeModeCombo' not in dialog_cpp and 'threeDIncompressibleSchemeProfileCombo' not in dialog_cpp,
        "the case generator dialog no longer duplicates controlDict/fvSolution/fvSchemes controls")
require('convertPlanarMeshTo3D' in main_cpp and 'actionConvertPlanarMeshTo3D' in main_cpp
        and 'openfoam_2d_extrusion.ini' in main_cpp and 'OpenFOAM_2D_Extruded.msh' in main_cpp,
        "planar extrusion is a saved Mesh-stage operation consumed by case generation")

require('m_currentMesh->topological_dimension == 3' in main_cpp
        and 'ThreeDCaseGeneratorDialog dialog' in main_cpp
        and 'CaseGenerationWorkflow{}.generate' in main_cpp,
        "MainWindow routes prepared 3D meshes through the common case workflow")
workflow_cpp = read("src/backends/openfoam/case_generation_workflow.cpp")
require('ThreeDCaseGenerator{}.generate' in workflow_cpp
        and 'VofCaseGenerator{}.generate' in workflow_cpp
        and 'EulerianCaseGenerator{}.generate' in workflow_cpp,
        "all physics serializers remain available behind the common workflow")
require('OpenFoamCaseGenerator' in read("src/backends/openfoam/case_generator.cpp")
        and 'CaseGeneratorDialog' in read("src/ui/case_generator_dialog.cpp"),
        "legacy standalone/reference-case implementation remains available without being selected by Generate OpenFOAM Case")
case_generation_body = main_cpp.split('void MainWindow::generateOpenFoamCase()', 1)[1].split(
    'void MainWindow::generateLidDrivenCavityCase()', 1)[0]
import re
require(re.search(r'(?<!ThreeD)CaseGeneratorDialog\s+dialog', case_generation_body) is None
        and 'OpenFoamCaseGenerator generator;' not in case_generation_body,
        "the primary Generate OpenFOAM Case path no longer bypasses the common workflow")
require('validateConvertedMesh' in main_cpp and 'meshConversionFinished' in main_cpp,
        "the WSL conversion completion is checked against the saved M4 patch/zone assignments")
require('useThreeDGeneratorScript' in panel_h and 'cfdw-convert-gmsh-to-foam.sh' in panel_cpp,
        "OpenFOAM Integration launches the generated M5 conversion helper through WSL")
require('runOpenFoamCommand(QStringLiteral("bash")' in panel_cpp,
        "the conversion helper is invoked with a separate bash argument through the WSL runner")

require('three_d_case_generator.cpp' in settings and 'three_d_case_generator.h' in settings,
        "the M5 generator is part of the portable core")
require('three_d_case_generator_dialog.cpp' in cmake and 'three_d_case_generator_dialog.h' in cmake,
        "the M5 dialog is part of the Windows Qt target")
require('three_d_case_generator_contract' in cmake and 'milestone5_3d_case_generation_structure' in cmake,
        "dedicated M5 contract and source-structure tests are registered")

print("Milestone 5 3D case-generation source checks passed")
