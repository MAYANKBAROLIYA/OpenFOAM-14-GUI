#!/usr/bin/env python3
"""Compare DFG 2D-1 Re=20 OpenFOAM force/probe output with FeatFlow references."""
from __future__ import annotations

import argparse
import json
import math
import re
import sys
from pathlib import Path

REFERENCE = {
    "Cd": 5.57953523384,
    "Cl": 0.010618948146,
    "delta_p": 0.11752016697,
}


def finite_data_rows(path: Path) -> list[list[float]]:
    rows: list[list[float]] = []
    try:
        for line_number, line in enumerate(path.read_text(encoding="utf-8-sig", errors="replace").splitlines(), 1):
            stripped = line.strip()
            if not stripped or stripped.startswith(("#", "//")):
                continue
            values = [float(token) for token in re.findall(r"[-+]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][-+]?\d+)?", stripped)]
            if values:
                if any(not math.isfinite(value) for value in values):
                    raise ValueError(f"{path}:{line_number}: non-finite value")
                rows.append(values)
    except OSError as exc:
        raise ValueError(f"cannot read {path}: {exc}") from exc
    return rows


def read_coefficients(path: Path) -> dict[str, float]:
    headers: list[str] | None = None
    try:
        lines = path.read_text(encoding="utf-8-sig", errors="replace").splitlines()
    except OSError as exc:
        raise ValueError(f"cannot read forceCoeffs file {path}: {exc}") from exc
    rows: list[list[float]] = []
    for line_number, line in enumerate(lines, 1):
        stripped = line.strip()
        if not stripped:
            continue
        if stripped.startswith("#"):
            tokens = stripped.lstrip("# ").split()
            lowered = {token.lower() for token in tokens}
            if {"time", "cd", "cl"}.issubset(lowered):
                headers = tokens
            continue
        values = [float(token) for token in re.findall(r"[-+]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][-+]?\d+)?", stripped)]
        if values:
            if any(not math.isfinite(value) for value in values):
                raise ValueError(f"{path}:{line_number}: non-finite coefficient")
            rows.append(values)
    if not headers or not rows:
        raise ValueError(f"{path}: no named Time/Cd/Cl header and coefficient data were found")
    row = rows[-1]
    if len(row) < len(headers):
        raise ValueError(f"{path}: last coefficient row has {len(row)} entries but header has {len(headers)}")
    lookup = {name.lower(): row[index] for index, name in enumerate(headers) if index < len(row)}
    return {key: lookup[key.lower()] for key in ("Cd", "Cl")}


def read_pressure_difference(path: Path) -> float:
    rows = finite_data_rows(path)
    if not rows or len(rows[-1]) < 3:
        raise ValueError(f"{path}: expected time and at least two pressure-probe values")
    return rows[-1][1] - rows[-1][2]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("coefficient_file", type=Path)
    parser.add_argument("pressure_probe_file", type=Path)
    parser.add_argument("--max-relative-cd-error", type=float, default=0.05)
    parser.add_argument("--max-relative-pressure-error", type=float, default=0.05)
    parser.add_argument("--max-absolute-cl-error", type=float, default=0.005)
    parser.add_argument("--json", type=Path, default=None)
    args = parser.parse_args()
    for key in ("max_relative_cd_error", "max_relative_pressure_error", "max_absolute_cl_error"):
        value = getattr(args, key)
        if not math.isfinite(value) or value <= 0:
            parser.error(f"--{key.replace('_', '-')} must be finite and positive")
    try:
        coefficients = read_coefficients(args.coefficient_file)
        delta_p = read_pressure_difference(args.pressure_probe_file)
    except (OSError, ValueError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2

    cd_error = abs(coefficients["Cd"] - REFERENCE["Cd"]) / REFERENCE["Cd"]
    cl_error = abs(coefficients["Cl"] - REFERENCE["Cl"])
    pressure_error = abs(delta_p - REFERENCE["delta_p"]) / REFERENCE["delta_p"]
    checks = {
        "Cd": cd_error <= args.max_relative_cd_error,
        "Cl": cl_error <= args.max_absolute_cl_error,
        "pressure_difference": pressure_error <= args.max_relative_pressure_error,
    }
    result = {
        "benchmark": "Schäfer-Turek / FeatFlow DFG 2D-1 Re=20",
        "measured": {"Cd": coefficients["Cd"], "Cl": coefficients["Cl"], "delta_p": delta_p},
        "reference": REFERENCE,
        "errors": {"Cd_relative": cd_error, "Cl_absolute": cl_error,
                  "pressure_difference_relative": pressure_error},
        "thresholds": {"Cd_relative": args.max_relative_cd_error,
                       "Cl_absolute": args.max_absolute_cl_error,
                       "pressure_difference_relative": args.max_relative_pressure_error},
        "checks": checks,
    }
    rendered = json.dumps(result, indent=2)
    print(rendered)
    failed = False
    for name, passed in checks.items():
        print(f"{'PASS' if passed else 'FAIL'}: {name}")
        failed = failed or not passed
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(rendered + "\n", encoding="utf-8")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
