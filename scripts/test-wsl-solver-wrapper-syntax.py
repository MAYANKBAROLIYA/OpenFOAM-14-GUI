#!/usr/bin/env python3
"""Extract the production WSL foamRun wrapper and check it with Bash's parser."""
from __future__ import annotations

import ast
import re
import shutil
import subprocess
from pathlib import Path

root = Path(__file__).resolve().parents[1]
source = (root / "src/backends/openfoam/wsl_utils.cpp").read_text(encoding="utf-8")
start = source.find("static const std::string wrapper =", source.find("buildWslSolverLaunchArguments"))
if start < 0:
    raise SystemExit("FAIL: production solver wrapper declaration was not found")
end = source.find("std::vector<std::string> result", start)
if end < 0:
    raise SystemExit("FAIL: production solver wrapper declaration is unterminated")
expression = source[start:end]
raw_match = re.search(r'R"CFDW\((.*?)\)CFDW";', expression, re.DOTALL)
if raw_match:
    wrapper = raw_match.group(1)
else:
    literals = re.findall(r'"(?:\\.|[^"\\])*"', expression)
    if not literals:
        raise SystemExit("FAIL: no C++ string literals found for production solver wrapper")
    try:
        wrapper = "".join(ast.literal_eval(literal) for literal in literals)
    except (SyntaxError, ValueError) as error:
        raise SystemExit(f"FAIL: cannot decode production wrapper string literals: {error}")

bash = shutil.which("bash")
if not bash:
    raise SystemExit("SKIP: bash is unavailable; production wrapper syntax could not be checked")
result = subprocess.run([bash, "-n"], input=wrapper, text=True, capture_output=True, check=False)
if result.returncode != 0:
    raise SystemExit("FAIL: production WSL solver wrapper has invalid Bash syntax:\n" + result.stderr)

required = (
    'stage_root=$(mktemp -d /tmp/cfdw-m6-run.XXXXXX)',
    'trap forward_solver_signal TERM INT HUP',
    'postProcessing VTK',
    'sync_live_solver_outputs',
    'stable_time_signatures',
    'cfdw-live-${BASHPID}.tmp',
    'exit "$status"',
    '.cfdworkbench/failed-runs',
    'fvSolution',
    'fvSchemes',
    'controlDict',
    'solver FAILED',
)
for token in required:
    if token not in wrapper:
        raise SystemExit(f"FAIL: extracted production wrapper is missing {token!r}")

print("PASS: extracted production WSL solver wrapper passes bash -n and retains its staging, signal, live-sync and final output-sync clauses.")
