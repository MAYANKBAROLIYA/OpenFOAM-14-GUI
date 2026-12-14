#!/usr/bin/env python3
"""Regression contract for safe native editing of additional Foundation 14 dictionaries."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")

main = read("src/app/main_window.cpp")
tree = read("src/ui/simulation_tree_widget.cpp")
header = read("src/ui/openfoam_dictionary_dialog.h")
source = read("src/ui/openfoam_dictionary_dialog.cpp")
cmake = read("CMakeLists.txt")

for token in (
    "dictionary:", "openNativeOpenFoamDictionary", "Edit Native OpenFOAM Dictionary",
    "relativeDictionaryPath", "m_physicsConfigurationCase"
):
    if token not in main:
        raise AssertionError(f"MainWindow native dictionary routing missing: {token}")
for relative in (
    "constant/g", "system/fvModels", "system/fvConstraints",
    "system/blockMeshDict", "system/snappyHexMeshDict", "system/surfaceFeatureExtractDict", "system/meshQualityDict"
):
    if relative not in tree:
        raise AssertionError(f"Simulation Tree does not expose {relative}")
if 'Parallel Processing (decomposeParDict)' not in tree or 'parallelProcessing' not in tree or 'openNativeOpenFoamDictionary(QStringLiteral("system/decomposeParDict"))' not in main:
    raise AssertionError("decomposeParDict must be exposed as its own Parallel Processing Solution task")
if 'Browse / Create Native Case Files' not in tree or 'OpenFoamCaseBrowserDialog' not in main:
    raise AssertionError("Full native case-file browser is not exposed from the Simulation Tree")
browser = read("src/ui/openfoam_case_browser_dialog.cpp")
for token in ('createFile()', 'createDirectory()', 'editSelected()', 'directory_iterator', 'safeRelative', 'OpenFoamDictionaryDialog'):
    if token not in browser:
        raise AssertionError(f"Native case browser lacks {token}")
for token in (
    "validateDictionary", "State::LineComment", "State::BlockComment", "State::Quoted",
    "Mismatched delimiters", "Unclosed delimiter", "isSafeRelativePath", "..",
    "changed outside CFD Workbench", "QSaveFile", "backups", "currentDateTimeUtc", "Only this dictionary",
    "isWorkbenchManagedDictionary", "regenerating the case may replace it with the saved graphical settings"
):
    if token not in source and token not in header:
        raise AssertionError(f"Native dictionary safety behavior missing: {token}")
if "src/ui/openfoam_dictionary_dialog.cpp" not in cmake or "src/ui/openfoam_dictionary_dialog.h" not in cmake:
    raise AssertionError("Native dictionary editor is not part of the Qt target")
print("PASS: additional dictionary tree nodes, isolated action routing, path containment, balanced-delimiter validation, external-change conflict guard, backup and atomic save are wired")

# Existing Foundation 14 material, model and field dictionaries must be
# independently addressable in native mode as well as through their forms.
for native_path in (
    "constant/physicalProperties", "constant/momentumTransport",
    "0/U", "0/p", "0/k", "0/epsilon", "0/omega", "0/nut",
):
    if f'dictionary:{native_path}' not in tree:
        raise AssertionError(f"Native OpenFOAM tree is missing {native_path}")

# Multiphase inputs must be visible as model-aware directory groups. This is
# directory-based so arbitrary user phase names/counts are never hard-coded.
for token in (
    'Multiphase Simulation Inputs (VOF / Eulerian)',
    'Initial Fields and Boundary Conditions — 0/',
    'Phase Materials and Physical Models — constant/',
    'Interphase Models — constant/',
    'Time, Numerics and Solver Controls — system/',
    'dictionary:0/p_rgh',
    'dictionary:constant/phaseProperties',
    'dictionary:constant/momentumTransfer',
    'dictionary:constant/heatTransfer',
    'dictionary:constant/g',
    'dictionary:system/controlDict',
    'dictionary:system/fvSchemes',
    'dictionary:system/fvSolution',
):
    if token not in tree:
        raise AssertionError(f"Multiphase GUI access is missing {token}")

# Phase-indexed files are resolved from the actual case directory rather than
# forcing the default phase names 'water' and 'air'.
for token in (
    'All phase fields — alpha.<phase>, U.<phase>, e.<phase> (open 0/)',
    'physicalProperties.<phase> / momentumTransport.<phase>',
):
    if token not in tree:
        raise AssertionError(f"Dynamic phase-file access missing: {token}")
for token in (
    'm_filter', 'applyFilter', 'Search names or paths',
    'alpha.<phase>', 'U.<phase>', 'e.<phase>',
    'physicalProperties.<phase>', 'momentumTransfer', 'heatTransfer',
    'fvSchemes', 'fvSolution', 'controlDict',
):
    if token not in browser:
        raise AssertionError(f"Native browser does not support searchable multiphase input editing: {token}")

# Check that the input map corresponds to files actually emitted by both case
# generators; it does not claim unsupported physical closures are implemented.
vof = read("src/backends/openfoam/vof_case_generator.cpp")
eulerian = read("src/backends/openfoam/eulerian_case_generator.cpp")
for token in (
    '"0/p_rgh"', '"0/alpha."', '"constant/phaseProperties"',
    '"constant/physicalProperties."', '"constant/g"',
    '"system/fvSchemes"', '"system/fvSolution"',
):
    if token not in vof:
        raise AssertionError(f"VOF generator input coverage missing {token}")
for token in (
    '"0/p_rgh"', '"0/alpha."', '"0/U."', '"0/e."',
    '"constant/phaseProperties"', '"constant/momentumTransfer"',
    '"constant/heatTransfer"', '"constant/physicalProperties."',
    '"constant/momentumTransport."', '"system/fvSchemes"', '"system/fvSolution"',
):
    if token not in eulerian:
        raise AssertionError(f"Eulerian generator input coverage missing {token}")
print("PASS: VOF/Eulerian native input directories, common p_rgh access, searchable dynamic phase dictionaries, safe text editing and generator-file coverage are wired")
