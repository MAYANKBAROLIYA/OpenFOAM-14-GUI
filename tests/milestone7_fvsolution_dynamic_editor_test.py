#!/usr/bin/env python3
"""Regression contract for dynamic Foundation 14 per-field fvSolution controls."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "src/ui/solution_controls_dialog.cpp").read_text(encoding="utf-8")
header = (ROOT / "src/ui/solution_controls_dialog.h").read_text(encoding="utf-8")
fixture = (ROOT / "tests/fixtures/fvSolution_foundation14_multifield").read_text(encoding="utf-8")

required_tokens = [
    "fvSolutionPerFieldSolverTable", "Field / regex", "tolerance", "relTol", "maxIter",
    "preconditioner", "smoother", "nSweeps", "agglomerator", "cacheAgglomeration",
    "nCellsInCoarsestLevel", "mergeLevels", "nPreSweeps", "nPostSweeps",
    "nFinestSweeps", "maxPreSweeps", "maxPostSweeps", "setScalarAtPath",
    "fvSolutionRelaxationFactorsTable", "Sub-dictionary", '{QStringLiteral("solvers"), fieldName}', '{QStringLiteral("relaxationFactors"), groupName}',
    "Native Dictionary", "QSaveFile", "backups", "fvSolutionResidualControlEditor",
    "directSolveCoarsest", "preSweepsLevelMultiplier", "postSweepsLevelMultiplier",
    "interpolateCorrection", "scaleCorrection", "Each explicit solvers/%1 dictionary must define",
    "m_momentumPredictor != nullptr",
    "addFieldSolverEntryButton", "Add field solver entry", "addRelaxationFactorButton",
    "Add relaxation factor", "replaceNamedBlockAtPath", "insertNamedBlockAtPath"
]
for token in required_tokens:
    if token not in source:
        raise AssertionError(f"fvSolution dynamic editor missing: {token}")
if "QTableWidget* m_fieldSolverTable" not in header or "QTableWidget* m_relaxationTable" not in header:
    raise AssertionError("dynamic per-field solver and relaxation tables are not owned by the dialog")
# The visible per-field solver columns and serialization keys must be one-to-one.
column_block = re.search(r"const QStringList solverColumns = \{(.*?)\n    \};", source, re.S)
save_block = re.search(r"const QStringList solverKeys = \{(.*?)\n        \};", source, re.S)
if not column_block or not save_block:
    raise AssertionError("solver table columns or matching save-key mapping is missing")
column_names = re.findall(r'QStringLiteral\(\"([^\"]+)\"\)', column_block.group(1))[1:]
save_keys = re.findall(r'QStringLiteral\(\"([^\"]+)\"\)', save_block.group(1))
if column_names != save_keys:
    raise AssertionError(f"solver table/save mapping mismatch: columns={column_names!r}, save={save_keys!r}")

if "QPlainTextEdit* m_residualControlEditor" not in header:
    raise AssertionError("residualControl editor is not part of the graphical dialog")
if "m_pSolver" in source or "m_uSolver" in source:
    raise AssertionError("legacy fixed p/U solver controls should not remain as a duplicate editor")

# Exercise the exact dictionary-entry pattern authored in the C++ UI against a
# Foundation 14-style example: explicit fields, Final overrides and regex keys.
solvers = re.search(r"(?ms)^solvers\s*\{(.*?)^\}", fixture)
if not solvers:
    raise AssertionError("fixture has no solvers dictionary")
pattern = re.compile(r'(?:^|\n)\s*("[^"\n]+"|[A-Za-z0-9_.*|()$-]+)\s*\{([^{}]*)\}')
entries = [m.group(1) for m in pattern.finditer(solvers.group(1))]
expected = {"p", "pFinal", '"(U|k|epsilon)"', '"(U|k|epsilon)Final"', "omega"}
if set(entries) != expected:
    raise AssertionError(f"solver block discovery mismatch: got {entries!r}")

relaxation = re.search(r"(?ms)^relaxationFactors\s*\{(.*?)^\}", fixture)
if not relaxation:
    raise AssertionError("fixture has no relaxationFactors dictionary")
for group in ("fields", "equations"):
    block = re.search(rf"(?ms)^\s*{group}\s*\{{(.*?)^\s*\}}", relaxation.group(1))
    if not block:
        raise AssertionError(f"missing relaxationFactors/{group}")
    items = re.findall(r'(?:^|\n)\s*("[^"\n]+"|[A-Za-z0-9_.*|()$-]+)\s+([^;{}]+);', block.group(1))
    if not items:
        raise AssertionError(f"no {group} relaxation factors discovered")
print("PASS: dynamic field solver entries (including Final/regex groups) and field/equation relaxation controls are represented and regression fixture is parseable")
