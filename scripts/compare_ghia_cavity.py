#!/usr/bin/env python3
"""Compare Re=100 cavity centreline profiles with Ghia et al. reference data."""
from __future__ import annotations

import argparse
import csv
import json
import math
import sys
from pathlib import Path


def read_profile(path: Path) -> list[tuple[float, float]]:
    try:
        with path.open("r", newline="", encoding="utf-8-sig") as stream:
            reader = csv.DictReader(stream)
            if reader.fieldnames is None or not {"coordinate", "velocity"}.issubset(reader.fieldnames):
                raise ValueError("CSV must contain coordinate,velocity columns")
            result = []
            for line, row in enumerate(reader, 2):
                x, u = float(row["coordinate"]), float(row["velocity"])
                if not math.isfinite(x) or not math.isfinite(u):
                    raise ValueError(f"non-finite value on line {line}")
                result.append((x, u))
    except (OSError, ValueError) as exc:
        raise ValueError(f"{path}: {exc}") from exc
    if len(result) < 3:
        raise ValueError(f"{path}: at least three profile rows are required")
    result.sort()
    if any(result[i][0] >= result[i + 1][0] for i in range(len(result) - 1)):
        raise ValueError(f"{path}: coordinates must be unique")
    if result[0][0] > 0.02 or result[-1][0] < 0.98:
        raise ValueError(f"{path}: profile must span the cavity from at least 0.02 to 0.98")
    return result


def read_reference(path: Path, coordinate_name: str, value_name: str) -> list[tuple[float, float]]:
    try:
        with path.open("r", newline="", encoding="utf-8-sig") as stream:
            reader = csv.DictReader(stream)
            if reader.fieldnames is None or not {coordinate_name, value_name}.issubset(reader.fieldnames):
                raise ValueError(f"reference CSV must contain {coordinate_name},{value_name}")
            result = [(float(row[coordinate_name]), float(row[value_name])) for row in reader]
    except (OSError, ValueError) as exc:
        raise ValueError(f"{path}: {exc}") from exc
    if len(result) < 3 or any(not math.isfinite(x) or not math.isfinite(y) for x, y in result):
        raise ValueError(f"{path}: invalid reference profile")
    result.sort()
    return result


def interpolate(profile: list[tuple[float, float]], x: float,
                lower_wall: float, upper_wall: float) -> float:
    if x < profile[0][0]:
        if x >= 0.0 and profile[0][0] <= 0.02:
            return lower_wall
        raise ValueError(f"reference coordinate {x} is below sampled range")
    if x > profile[-1][0]:
        if x <= 1.0 and profile[-1][0] >= 0.98:
            return upper_wall
        raise ValueError(f"reference coordinate {x} is above sampled range")
    for (x0, y0), (x1, y1) in zip(profile, profile[1:]):
        if x0 <= x <= x1:
            if x1 == x0:
                return y0
            fraction = (x - x0) / (x1 - x0)
            return y0 + fraction * (y1 - y0)
    return profile[-1][1]


def compare(actual_path: Path, reference_path: Path, coordinate_name: str,
            value_name: str, lower_wall: float, upper_wall: float) -> dict[str, float | int]:
    actual = read_profile(actual_path)
    reference = read_reference(reference_path, coordinate_name, value_name)
    errors = []
    for x, reference_value in reference:
        actual_value = interpolate(actual, x, lower_wall, upper_wall)
        errors.append(actual_value - reference_value)
    rms = math.sqrt(sum(error * error for error in errors) / len(errors))
    maximum = max(abs(error) for error in errors)
    relative_l2 = math.sqrt(sum(error * error for error in errors) /
                            max(sum(value * value for _, value in reference), 1e-30))
    return {"sample_count": len(actual), "reference_count": len(reference),
            "rms_error_over_lid_speed": rms, "max_abs_error_over_lid_speed": maximum,
            "relative_l2_error": relative_l2}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--u-profile", required=True, type=Path,
                        help="canonical CSV coordinate,velocity for u/U on x=0.5")
    parser.add_argument("--v-profile", required=True, type=Path,
                        help="canonical CSV coordinate,velocity for v/U on y=0.5")
    parser.add_argument("--reference-dir", type=Path,
                        default=Path(__file__).resolve().parent.parent / "benchmarks/M10/reference")
    parser.add_argument("--max-rms-error", type=float, default=0.10)
    parser.add_argument("--max-abs-error", type=float, default=0.20)
    parser.add_argument("--json", type=Path, default=None)
    args = parser.parse_args()
    if not all(math.isfinite(value) and value > 0 for value in
               (args.max_rms_error, args.max_abs_error)):
        parser.error("error thresholds must be finite and positive")
    try:
        u = compare(args.u_profile, args.reference_dir / "ghia_re100_u.csv",
                    "y_over_L", "u_over_Ulid", 0.0, 1.0)
        v = compare(args.v_profile, args.reference_dir / "ghia_re100_v.csv",
                    "x_over_L", "v_over_Ulid", 0.0, 0.0)
    except (OSError, ValueError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2
    result = {"benchmark": "Ghia Re=100 lid-driven cavity", "u_centerline": u,
              "v_centerline": v, "thresholds": {"rms": args.max_rms_error,
              "max_abs": args.max_abs_error}}
    print(json.dumps(result, indent=2))
    failed = False
    for name, metric in (("u centreline", u), ("v centreline", v)):
        ok = metric["rms_error_over_lid_speed"] <= args.max_rms_error and \
             metric["max_abs_error_over_lid_speed"] <= args.max_abs_error
        print(f"{'PASS' if ok else 'FAIL'}: {name}: RMS={metric['rms_error_over_lid_speed']:.6g}, "
              f"max={metric['max_abs_error_over_lid_speed']:.6g}")
        failed = failed or not ok
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
