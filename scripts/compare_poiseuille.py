#!/usr/bin/env python3
"""Compare an exported channel centre-plane velocity CSV with Poiseuille flow."""
from __future__ import annotations

import argparse
import csv
import math
import sys
from pathlib import Path


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv_file", type=Path, help="CSV with y_m and Ux_m_per_s columns")
    parser.add_argument("--height", type=float, required=True, help="Channel height [m]")
    parser.add_argument("--nu", type=float, required=True, help="Kinematic viscosity [m^2/s]")
    parser.add_argument("--delta-pressure", type=float, required=True,
                        help="Inlet-to-outlet kinematic pressure drop [m^2/s^2]")
    parser.add_argument("--length", type=float, required=True, help="Channel length [m]")
    parser.add_argument("--max-relative-l2", type=float, default=None,
                        help="Optional pass/fail threshold for relative profile L2 error")
    parser.add_argument("--max-relative-bulk-error", type=float, default=None,
                        help="Optional pass/fail threshold for relative bulk-velocity error")
    parser.add_argument("--max-relative-peak-error", type=float, default=None,
                        help="Optional pass/fail threshold for relative peak-velocity error")
    args = parser.parse_args()

    for name in ("height", "nu", "delta_pressure", "length"):
        value = getattr(args, name)
        if not math.isfinite(value) or value <= 0:
            parser.error(f"--{name.replace('_', '-')} must be finite and positive")

    try:
        with args.csv_file.open("r", newline="", encoding="utf-8-sig") as stream:
            reader = csv.DictReader(stream)
            if reader.fieldnames is None:
                raise ValueError("CSV has no header row")
            required = {"y_m", "Ux_m_per_s"}
            missing = required.difference(reader.fieldnames)
            if missing:
                raise ValueError("CSV is missing required column(s): " + ", ".join(sorted(missing)))
            samples = []
            for row_number, row in enumerate(reader, start=2):
                try:
                    y = float(row["y_m"])
                    ux = float(row["Ux_m_per_s"])
                except (TypeError, ValueError) as exc:
                    raise ValueError(f"Invalid numeric value on CSV line {row_number}") from exc
                if not math.isfinite(y) or not math.isfinite(ux):
                    raise ValueError(f"Non-finite value on CSV line {row_number}")
                if y < -1e-10 or y > args.height + 1e-10:
                    raise ValueError(f"y={y:g} m on line {row_number} lies outside [0, H]")
                samples.append((min(max(y, 0.0), args.height), ux))
    except (OSError, ValueError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2

    samples.sort(key=lambda item: item[0])
    if len(samples) < 3:
        print("ERROR: at least three profile samples are required", file=sys.stderr)
        return 2
    if any(samples[i][0] >= samples[i + 1][0] for i in range(len(samples) - 1)):
        print("ERROR: y coordinates must be unique", file=sys.stderr)
        return 2

    if samples[0][0] > 0.05 * args.height or samples[-1][0] < 0.95 * args.height:
        print("ERROR: profile must span the channel, including samples near both walls", file=sys.stderr)
        return 2

    factor = args.delta_pressure / (2.0 * args.nu * args.length)
    expected = [factor * y * (args.height - y) for y, _ in samples]
    measured = [ux for _, ux in samples]
    denominator = math.sqrt(sum(value * value for value in expected))
    relative_l2 = math.sqrt(sum((actual - exact) ** 2
                                for actual, exact in zip(measured, expected))) / denominator

    # A cell-centre export normally excludes wall faces. The benchmark has
    # no-slip walls, so include those known zero-velocity endpoints for the
    # trapezoidal bulk-flow integral.
    integration_samples = list(samples)
    if integration_samples[0][0] > 1e-12:
        integration_samples.insert(0, (0.0, 0.0))
    else:
        integration_samples[0] = (0.0, integration_samples[0][1])
    if integration_samples[-1][0] < args.height - 1e-12:
        integration_samples.append((args.height, 0.0))
    else:
        integration_samples[-1] = (args.height, integration_samples[-1][1])

    def trapezoidal_mean(values: list[float]) -> float:
        integral = sum((integration_samples[i + 1][0] - integration_samples[i][0])
                       * (values[i + 1] + values[i]) * 0.5
                       for i in range(len(integration_samples) - 1))
        return integral / args.height

    expected_mean = args.delta_pressure * args.height ** 2 / (12.0 * args.nu * args.length)
    expected_max = 1.5 * expected_mean
    measured_mean = trapezoidal_mean([value for _, value in integration_samples])
    measured_peak = max(measured)
    bulk_error = abs(measured_mean - expected_mean) / expected_mean
    peak_error = abs(measured_peak - expected_max) / expected_max

    print(f"Samples: {len(samples)}")
    print(f"Analytical bulk velocity: {expected_mean:.9g} m/s")
    print(f"Measured bulk velocity:   {measured_mean:.9g} m/s")
    print(f"Relative bulk error:      {bulk_error:.6%}")
    print(f"Analytical peak velocity: {expected_max:.9g} m/s")
    print(f"Measured peak velocity:   {measured_peak:.9g} m/s")
    print(f"Relative peak error:      {peak_error:.6%}")
    print(f"Relative profile L2 error:{relative_l2:.6%}")

    checks = (
        ("max_relative_l2", relative_l2, "profile L2"),
        ("max_relative_bulk_error", bulk_error, "bulk-velocity"),
        ("max_relative_peak_error", peak_error, "peak-velocity"),
    )
    for option, measured_error, description in checks:
        threshold = getattr(args, option)
        if threshold is None:
            continue
        if not math.isfinite(threshold) or threshold <= 0:
            parser.error(f"--{option.replace('_', '-')} must be finite and positive")
        if measured_error > threshold:
            print(f"FAIL: {description} error {measured_error:.6%} exceeds {threshold:.6%}")
            return 1
        print(f"PASS: {description} error is within {threshold:.6%}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
