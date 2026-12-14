#!/usr/bin/env python3
"""Structural regression checks for the M5 Check Mesh GUI workflow.

These checks do not replace a native Qt/Windows/WSL GUI acceptance run.
"""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "src/app/main_window.cpp").read_text(encoding="utf-8")
PANEL = (ROOT / "src/ui/openfoam_panel.cpp").read_text(encoding="utf-8")
PANEL_H = (ROOT / "src/ui/openfoam_panel.h").read_text(encoding="utf-8")
SCRIPT_SOURCE = (ROOT / "src/backends/openfoam/three_d_case_generator.cpp").read_text(encoding="utf-8")
EXECUTION_H = (ROOT / "src/backends/openfoam/solver_execution.h").read_text(encoding="utf-8")
EXECUTION_CPP = (ROOT / "src/backends/openfoam/solver_execution.cpp").read_text(encoding="utf-8")

checks = 0


def require(condition: bool, message: str) -> None:
    global checks
    checks += 1
    if not condition:
        raise SystemExit(f"M5 Check Mesh structure test failed: {message}")


def function_body(source: str, signature: str) -> str:
    start = source.find(signature)
    if start < 0:
        raise SystemExit(f"M5 Check Mesh structure test failed: missing function {signature}")
    brace = source.find("{", start)
    depth = 0
    for index in range(brace, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[brace + 1:index]
    raise SystemExit(f"M5 Check Mesh structure test failed: unterminated function {signature}")


check_workflow = function_body(MAIN, "void MainWindow::checkOpenFoamMesh()")
require('system/controlDict' in check_workflow,
        "the selected folder must be verified as an OpenFOAM case root")
require('constant/geometry/source.msh' in check_workflow
        and 'cfdw-convert-gmsh-to-foam.sh' in check_workflow,
        "the M5 case is identified from its saved source mesh and conversion helper")
require('ThreeDCaseGenerator::validateGeneratedCase' in check_workflow,
        "M5 generated-case contracts are checked before a WSL command starts")
for name in ('points', 'faces', 'owner', 'neighbour', 'boundary', 'cellZones'):
    require(f'QStringLiteral("{name}")' in check_workflow,
            f"the case preflight accounts for polyMesh/{name}")
require('if (!completePolyMesh)' in check_workflow
        and 'm_openFoamPanel->convertGmshMesh(QString(), caseDirectory, true)' in check_workflow,
        "an unconverted M5 case is converted before checkMesh is attempted")
require('m_openFoamPanel->checkMesh(caseDirectory)' in check_workflow,
        "checkMesh is only dispatched after complete polyMesh preflight")
require('foamRun' not in check_workflow,
        "Check Mesh must not launch foamRun")

panel_check = function_body(PANEL, "void OpenFoamPanel::checkMesh(const QString& caseDirectory)")
require('QStringLiteral("-allTopology")' in panel_check
        and 'QStringLiteral("-allGeometry")' in panel_check,
        "legacy direct checkMesh retains full topology and geometry diagnostics")
require('system/cfdw-check-mesh.sh' in panel_check
        and 'generated /tmp staging helper' in panel_check
        and 'QStringLiteral("bash")' in panel_check,
        "M5 already-converted cases use their space-free WSL staging helper")
require('assessCheckMeshOutput' in PANEL
        and 'CompletedWithWarnings' in PANEL,
        "the GUI classifies checkMesh output rather than trusting exit code alone")
require('meshConversionFinished' in PANEL_H
        and 'checkMeshStatus' in PANEL_H,
        "the conversion completion callback carries the checkMesh assessment")
require('__CFDW_CHECKMESH_BEGIN__' in SCRIPT_SOURCE
        and '__CFDW_CHECKMESH_END__' in SCRIPT_SOURCE,
        "the conversion helper delimits the checkMesh portion of its output")
require('renderStandaloneCheckMeshScript' in SCRIPT_SOURCE
        and 'cfdw-check-mesh.sh' in SCRIPT_SOURCE
        and 'mktemp -d /tmp/cfdw-m5-checkmesh.XXXXXX' in SCRIPT_SOURCE,
        "generated direct checkMesh helper stages converted M5 cases outside Windows paths with spaces")
require('mktemp -d /tmp/cfdw-m5-convert.XXXXXX' in SCRIPT_SOURCE
        and 'deployment_started=1' in SCRIPT_SOURCE,
        "M5 conversion runs in a space-free WSL staging directory and commits polyMesh transactionally")
require('checkMesh -allTopology -allGeometry' in SCRIPT_SOURCE,
        "the M5 conversion helper runs comprehensive checkMesh checks")
require('CheckMeshOutcome' in EXECUTION_H
        and 'Inconclusive' in EXECUTION_H,
        "the result model has an inconclusive state")
require('Mesh OK.' in EXECUTION_CPP
        and 'failed\\s+' in EXECUTION_CPP
        and 'foam fatal' in EXECUTION_CPP,
        "the parser distinguishes explicit success, quality warnings and fatal errors")

print(f"M5 Check Mesh workflow structure: {checks}/{checks} checks passed")
