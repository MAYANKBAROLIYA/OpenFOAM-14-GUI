#!/usr/bin/env python3
"""Compare a square-duct mid-span velocity profile to the exact-series solution.

For fully developed incompressible laminar flow in a rectangular duct, the
pressure-driven velocity is represented by a Fourier series. Pressure is the
OpenFOAM kinematic pressure p [m^2/s^2], so the equation uses kinematic
viscosity nu [m^2/s], not dynamic viscosity.
"""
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
            required = {"y_m", "Ux_m_per_s"}
            if reader.fieldnames is None or not required.issubset(reader.fieldnames):
                raise ValueError("CSV must contain y_m,Ux_m_per_s columns")
            result = [(float(row["y_m"]), float(row["Ux_m_per_s"])) for row in reader]
    except (OSError, ValueError) as exc:
        raise ValueError(f"{path}: {exc}") from exc
    if len(result) < 3 or any(not math.isfinite(y) or not math.isfinite(u) for y, u in result):
        raise ValueError("profile requires at least three finite samples")
    result.sort()
    if any(result[i][0] >= result[i + 1][0] for i in range(len(result) - 1)):
        raise ValueError("profile coordinates must be unique")
    return result


def cosh_ratio(a: float, normalized_offset: float) -> float:
    """Stable cosh(a*r)/cosh(a), for 0<=r<=1, without cosh overflow."""
    r = min(1.0, max(0.0, abs(normalized_offset)))
    return (math.exp(-a * (1.0 - r)) + math.exp(-a * (1.0 + r))) / (1.0 + math.exp(-2.0 * a))


def exact_velocity(y: float, z: float, height: float, width: float,
                   nu: float, delta_p: float, length: float,
                   terms: int = 401) -> float:
    gradient = delta_p / length
    r = abs(2.0 * z / width - 1.0)
    series = 0.0
    for n in range(1, terms + 1, 2):
        a = n * math.pi * width / (2.0 * height)
        factor = 1.0 - cosh_ratio(a, r)
        series += factor * math.sin(n * math.pi * y / height) / (n ** 3)
    return 4.0 * gradient * height * height / (nu * math.pi ** 3) * series


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("--height", type=float, default=0.02)
    parser.add_argument("--width", type=float, default=0.02)
    parser.add_argument("--nu", type=float, default=1e-5)
    parser.add_argument("--delta-pressure", type=float, default=0.06,
                        help="kinematic pressure drop [m^2/s^2]")
    parser.add_argument("--length", type=float, default=2.0)
    parser.add_argument("--sample-z", type=float, default=0.01)
    parser.add_argument("--max-relative-l2", type=float, default=0.10)
    parser.add_argument("--json", type=Path, default=None)
    args = parser.parse_args()
    for name in ("height", "width", "nu", "delta_pressure", "length", "max_relative_l2"):
        value = getattr(args, name)
        if not math.isfinite(value) or value <= 0:
            parser.error(f"--{name.replace('_', '-')} must be finite and positive")
    if not 0.0 <= args.sample_z <= args.width:
        parser.error("--sample-z must lie inside the duct width")
    try:
        profile = read_profile(args.profile)
    except ValueError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2
    if profile[0][0] > 0.02 * args.height or profile[-1][0] < 0.98 * args.height:
        print("ERROR: sample profile must span the duct cross-section", file=sys.stderr)
        return 2
    measured: list[float] = []
    expected: list[float] = []
    for y, value in profile:
        measured.append(value)
        expected.append(exact_velocity(y, args.sample_z, args.height, args.width,
                                       args.nu, args.delta_pressure, args.length))
    # Known no-slip wall values close a cell-centre profile before integration/error norms.
    if profile[0][0] > 1e-12:
        measured.insert(0, 0.0)
        expected.insert(0, 0.0)
    if profile[-1][0] < args.height - 1e-12:
        measured.append(0.0)
        expected.append(0.0)
    denominator = math.sqrt(sum(value * value for value in expected))
    relative_l2 = math.sqrt(sum((a - e) ** 2 for a, e in zip(measured, expected))) / max(denominator, 1e-30)
    peak_error = abs(max(measured) - max(expected)) / max(abs(max(expected)), 1e-30)
    result = {"benchmark": "3D square duct, fully developed mid-span profile",
              "sample_count": len(profile), "relative_profile_l2_error": relative_l2,
              "relative_peak_velocity_error": peak_error,
              "analytic_peak_velocity_m_s": max(expected),
              "measured_peak_velocity_m_s": max(measured),
              "threshold_relative_l2": args.max_relative_l2}
    print(json.dumps(result, indent=2))
    ok = relative_l2 <= args.max_relative_l2
    print(f"{'PASS' if ok else 'FAIL'}: relative profile L2 error {relative_l2:.6%} "
          f"({'<=' if ok else '>'} {args.max_relative_l2:.6%})")
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
