from pathlib import Path
import csv
import math

root = Path(__file__).resolve().parents[1]
case = root / "examples" / "PoiseuilleChannel"
required = [
    "0/U", "0/p", "constant/physicalProperties", "constant/momentumTransport",
    "system/blockMeshDict", "system/controlDict", "system/fvSchemes", "system/fvSolution",
    ".cfdworkbench-generated", "Allrun", "Allclean", "README.md", "reference_profile.csv",
]
errors = []
for relative in required:
    if not (case / relative).is_file():
        errors.append(f"Missing reference case deliverable: {relative}")

if not errors:
    marker = (case / ".cfdworkbench-generated").read_text(encoding="utf-8")
    for token in ("generator=CFDWorkbench", "openfoamVersion=14", "generationState=complete"):
        if token not in marker:
            errors.append(f"Reference case marker missing: {token}")

    expectations = {
        "system/controlDict": ["solver          incompressibleFluid;", "endTime         2000;", "writeInterval   100;"],
        "system/fvSchemes": ["default         steadyState;", "div(phi,U)"],
        "system/fvSolution": ["PIMPLE", "GAMG", "smoothSolver"],
        "constant/physicalProperties": ["viscosityModel  constant;", "nu              1e-05;"],
        "constant/momentumTransport": ["simulationType  laminar;"],
        "0/U": ["bottomWall", "topWall", "frontAndBack", "type            noSlip;"],
        "0/p": ["value           uniform 0.06;", "value           uniform 0;"],
        "system/blockMeshDict": ["hex (0 1 2 3 4 5 6 7) (400 40 1)", "type empty;"],
    }
    for relative, tokens in expectations.items():
        content = (case / relative).read_text(encoding="utf-8")
        for token in tokens:
            if token not in content:
                errors.append(f"{relative} missing expected Foundation 14 case entry: {token}")

    with (case / "reference_profile.csv").open(newline="", encoding="utf-8") as stream:
        rows = list(csv.DictReader(stream))
    if len(rows) != 201:
        errors.append(f"Expected 201 analytical profile samples, found {len(rows)}")
    if len(rows) < 3:
        errors.append("Analytical reference profile needs at least three samples")
    else:
        values = [(float(row["y_m"]), float(row["Ux_m_per_s"])) for row in rows]
        if not all(math.isfinite(y) and math.isfinite(u) for y, u in values):
            errors.append("Analytical reference profile contains non-finite values")
        if abs(values[0][1]) > 1e-12 or abs(values[-1][1]) > 1e-12:
            errors.append("No-slip analytical profile must be zero at both walls")
        peak = max(u for _, u in values)
        if abs(peak - 0.15) > 1e-8:
            errors.append(f"Expected analytical peak 0.15 m/s, found {peak}")

        height = 0.02
        factor = 0.06 / (2.0 * 1.0e-5 * 2.0)
        exact = [factor * y * (height-y) for y, _ in values]
        actual = [u for _, u in values]
        denominator = math.sqrt(sum(value * value for value in exact))
        relative_l2 = math.sqrt(sum((a-e) ** 2 for a, e in zip(actual, exact))) / denominator
        if relative_l2 > 1e-7:
            errors.append(f"Analytical reference profile L2 error too large: {relative_l2}")

        area = sum((values[i+1][0]-values[i][0]) * (values[i+1][1]+values[i][1]) * 0.5
                   for i in range(len(values)-1))
        mean_velocity = area / height
        if abs(mean_velocity-0.1) / 0.1 > 5e-5:
            errors.append(f"Analytical reference bulk velocity integration is inaccurate: {mean_velocity}")

if errors:
    for error in errors:
        print(f"FAIL: {error}")
    raise SystemExit(1)
print("PASS: Foundation 14 Poiseuille reference-case files and analytical profile verified (not CFD-run validation).")
