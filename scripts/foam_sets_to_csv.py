#!/usr/bin/env python3
"""Convert one OpenFOAM sampledSets text file to a two-column profile CSV.

The converter accepts Foundation/OpenFOAM raw sampled-set output. Numeric tokens
may be whitespace-separated, comma-separated, or grouped in vector parentheses.
It deliberately requires explicit coordinate/value column indexes so a vector
component is never guessed incorrectly from a different OpenFOAM release.
"""
from __future__ import annotations

import argparse
import csv
import math
import re
import sys
from pathlib import Path

_NUMBER = re.compile(r"[-+]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][-+]?\d+)?")


def read_profile(path: Path, coordinate_index: int, value_index: int) -> list[tuple[float, float]]:
    samples: list[tuple[float, float]] = []
    try:
        lines = path.read_text(encoding="utf-8-sig").splitlines()
    except OSError as exc:
        raise ValueError(f"cannot read input sample file: {exc}") from exc
    for line_number, line in enumerate(lines, 1):
        stripped = line.strip()
        if not stripped or stripped.startswith(("#", "//")):
            continue
        tokens = [float(token) for token in _NUMBER.findall(stripped)]
        required = max(coordinate_index, value_index)
        if len(tokens) <= required:
            # Header and non-data lines are ignored, but malformed numeric-looking
            # rows are not silently accepted.
            if any(ch.isdigit() for ch in stripped):
                raise ValueError(f"line {line_number} has {len(tokens)} numeric column(s); need index {required}")
            continue
        coordinate = tokens[coordinate_index]
        value = tokens[value_index]
        if not math.isfinite(coordinate) or not math.isfinite(value):
            raise ValueError(f"line {line_number} contains a non-finite value")
        samples.append((coordinate, value))
    if len(samples) < 3:
        raise ValueError("at least three numeric samples are required")
    samples.sort(key=lambda sample: sample[0])
    if any(samples[i][0] >= samples[i + 1][0] for i in range(len(samples) - 1)):
        raise ValueError("sample coordinates must be unique")
    return samples


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--coordinate-index", type=int, default=0,
                        help="zero-based coordinate column index (default: 0)")
    parser.add_argument("--value-index", type=int, default=1,
                        help="zero-based value/component index (default: 1)")
    parser.add_argument("--coordinate-scale", type=float, default=1.0)
    parser.add_argument("--value-scale", type=float, default=1.0)
    parser.add_argument("--profile", choices=("generic", "poiseuille"), default="generic",
                        help="poiseuille writes the y_m/Ux_m_per_s headers expected by compare_poiseuille.py")
    args = parser.parse_args()
    if args.coordinate_index < 0 or args.value_index < 0:
        parser.error("column indexes must be non-negative")
    if not math.isfinite(args.coordinate_scale) or not math.isfinite(args.value_scale):
        parser.error("coordinate/value scales must be finite")
    try:
        samples = read_profile(args.input, args.coordinate_index, args.value_index)
        args.output.parent.mkdir(parents=True, exist_ok=True)
        with args.output.open("w", newline="", encoding="utf-8") as stream:
            writer = csv.writer(stream)
            writer.writerow(("y_m", "Ux_m_per_s") if args.profile == "poiseuille" else ("coordinate", "velocity"))
            for coordinate, value in samples:
                writer.writerow((f"{coordinate * args.coordinate_scale:.12g}",
                                 f"{value * args.value_scale:.12g}"))
    except (OSError, ValueError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2
    print(f"Wrote {len(samples)} profile samples: {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
