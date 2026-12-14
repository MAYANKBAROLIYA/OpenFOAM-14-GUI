#!/usr/bin/env python3
"""M10 source-case and real-run acceptance audit for CFD Workbench.

This tool does not run CFD and never equates a process exit code with physical
validity. It checks the benchmark inputs, records actual OpenFOAM logs/fields,
and reports whether mesh checks and sampled data are available for comparison.
"""
from __future__ import annotations

import argparse
import json
import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
REQUIRED_COMMON = (
    "system/controlDict", "system/blockMeshDict", "system/fvSchemes",
    "system/fvSolution", "constant/physicalProperties",
    "constant/momentumTransport", "0/U", "0/p",
)


def read(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except OSError as exc:
        raise ValueError(f"cannot read {path}: {exc}") from exc


def parse_nu(text: str) -> float:
    match = re.search(r"(?m)^\s*nu\s+(?:\[[^\]]+\]\s*)?([+\-0-9.eE]+)\s*;", text)
    if not match:
        raise ValueError("constant/physicalProperties has no scalar nu entry")
    value = float(match.group(1))
    if not math.isfinite(value) or value <= 0:
        raise ValueError("constant/physicalProperties nu must be finite and positive")
    return value


def case_spec(name: str, root: Path) -> tuple[Path, str]:
    specs = {
        "poiseuille": (root / "examples/PoiseuilleChannel", "2D"),
        "cavity": (root / "benchmarks/M10/2D/LidDrivenCavity", "2D"),
        "duct": (root / "benchmarks/M10/3D/SquareDuct", "3D"),
    }
    return specs[name]


def audit_source_case(name: str, case: Path) -> dict[str, object]:
    missing = [relative for relative in REQUIRED_COMMON if not (case / relative).is_file()]
    if missing:
        raise ValueError(f"{name}: required case file(s) missing: {', '.join(missing)}")
    control = read(case / "system/controlDict")
    velocity = read(case / "0/U")
    pressure = read(case / "0/p")
    mesh = read(case / "system/blockMeshDict")
    schemes = read(case / "system/fvSchemes")
    solution = read(case / "system/fvSolution")
    physical = read(case / "constant/physicalProperties")
    transport = read(case / "constant/momentumTransport")
    samples_path = case / "system/cfdworkbenchPostProcessingDict"
    if not samples_path.is_file() and name == "poiseuille":
        samples_path = ROOT / "benchmarks/M10/config/poiseuillePostProcessingDict"
    if not samples_path.is_file():
        raise ValueError(f"{name}: M10 sampledSets dictionary is missing")
    samples = read(samples_path)
    if not re.search(r"(?m)^\s*solver\s+incompressibleFluid\s*;", control):
        raise ValueError(f"{name}: controlDict must select Foundation 14 incompressibleFluid")
    if not re.search(r"(?m)^\s*simulationType\s+laminar\s*;", transport):
        raise ValueError(f"{name}: benchmark must use laminar momentumTransport")
    if "steadyState" not in schemes:
        raise ValueError(f"{name}: benchmark must use steadyState time discretisation")
    if name != "poiseuille" and "SIMPLE" not in solution:
        raise ValueError(f"{name}: benchmark must use steadyState + SIMPLE controls")
    if name == "poiseuille" and not any(token in solution for token in ("SIMPLE", "PIMPLE")):
        raise ValueError("poiseuille: pressure-velocity correction controls are missing")
    if "type sets;" not in samples or "fields (U p);" not in samples:
        raise ValueError(f"{name}: sampledSets must request actual U and p fields")

    nu = parse_nu(physical)
    if name == "poiseuille":
        if "frontAndBack" not in mesh or not re.search(r"frontAndBack\s*\{\s*type\s+empty", mesh):
            raise ValueError("poiseuille: blockMeshDict must define a frontAndBack empty patch")
        for patch in ("bottomWall", "topWall"):
            if patch not in mesh or patch not in velocity:
                raise ValueError(f"poiseuille: expected wall patch '{patch}' is missing from mesh or U")
        if "frontAndBack" not in velocity or not re.search(r"frontAndBack\s*\{\s*type\s+empty", velocity):
            raise ValueError("poiseuille: U must define frontAndBack as empty")
        if "fixedValue" not in pressure or "0.06" not in pressure:
            raise ValueError("poiseuille: expected fixed kinematic pressure drop was not found")
        cells = (400, 40, 1)
    elif name == "cavity":
        if "frontAndBack" not in mesh or "type empty;" not in mesh:
            raise ValueError("cavity: mesh must be one-cell-thick 2D with frontAndBack empty")
        if "movingLid" not in velocity or "fixedValue" not in velocity or "(1 0 0)" not in velocity:
            raise ValueError("cavity: explicit 1 m/s movingLid velocity boundary is missing")
        if "stationaryWalls" not in velocity or "noSlip" not in velocity:
            raise ValueError("cavity: stationary no-slip walls are missing")
        if "nPoints 129" not in samples or "uCentreline" not in samples or "vCentreline" not in samples:
            raise ValueError("cavity: both 129-point centreline samples are required")
        cells = (128, 128, 1)
        re_value = 1.0 * 1.0 / nu
        if abs(re_value - 100.0) > 1e-9:
            raise ValueError(f"cavity: expected Re=100 but computed Re={re_value:g}")
    else:
        if "frontAndBack" in mesh or "empty" in mesh:
            raise ValueError("duct: 3D mesh must not contain an empty extrusion patch")
        for token in ("inlet", "outlet", "walls"):
            if token not in mesh or token not in velocity or token not in pressure:
                raise ValueError(f"duct: boundary patch/field entry '{token}' is missing")
        if "(120 24 24)" not in mesh:
            raise ValueError("duct: expected 120 x 24 x 24 volume mesh")
        if "midDuct" not in samples:
            raise ValueError("duct: mid-span centreline sampling is missing")
        cells = (120, 24, 24)

    algorithm = "PIMPLE" if re.search(r"(?m)^\s*PIMPLE\s*\{", solution) else "SIMPLE"
    if not re.search(rf"(?m)^\s*{algorithm}\s*\{{", solution):
        raise ValueError(f"{name}: expected pressure-velocity algorithm dictionary was not found")

    return {"name": name, "case": str(case), "dimension": 2 if name != "duct" else 3,
            "mesh_cells": list(cells), "expected_cells": math.prod(cells),
            "kinematic_viscosity_m2_s": nu,
            "control_solver": "incompressibleFluid", "time_scheme": "steadyState",
            "algorithm": algorithm, "sampling_dictionary": str(samples_path)}


def find_numeric_time_dirs(case: Path) -> list[Path]:
    found = []
    for child in case.iterdir():
        if not child.is_dir() or child.is_symlink():
            continue
        try:
            value = float(child.name)
        except ValueError:
            continue
        if math.isfinite(value) and value > 0:
            found.append((value, child))
    return [path for _, path in sorted(found)]


def audit_run(name: str, run_dir: Path) -> dict[str, object]:
    logs = {key: run_dir / filename for key, filename in {
        "blockMesh": "log.blockMesh", "checkMesh": "log.checkMesh",
        "foamRun": "log.foamRun", "foamPostProcess": "log.foamPostProcess"}.items()}
    missing = [str(path.name) for path in logs.values() if not path.is_file()]
    if missing:
        raise ValueError(f"{name}: missing actual run log(s): {', '.join(missing)}")
    block_log = read(logs["blockMesh"])
    mesh_log = read(logs["checkMesh"])
    solver_log = read(logs["foamRun"])
    post_log = read(logs["foamPostProcess"])
    if "Create mesh" not in block_log and "Creating mesh" not in block_log and "blockMesh" not in block_log:
        raise ValueError(f"{name}: blockMesh log does not appear to contain a mesh-generation run")
    cell_match = re.search(r"(?m)^\s*cells:\s*(\d+)", mesh_log)
    if not cell_match:
        cell_match = re.search(r"(?m)^\s*Cells:\s*(\d+)", mesh_log)
    if not cell_match:
        raise ValueError(f"{name}: checkMesh log has no cell-count record")
    cells = int(cell_match.group(1))
    if cells <= 0:
        raise ValueError(f"{name}: checkMesh reports a non-positive cell count")
    mesh_ok = "Mesh OK." in mesh_log or re.search(r"Failed\s+0\s+mesh checks", mesh_log, re.I) is not None
    failed_check_match = re.search(r"Failed\s+(\d+)\s+mesh checks", mesh_log, re.I)
    failed_checks = int(failed_check_match.group(1)) if failed_check_match else None
    if failed_checks is not None and failed_checks > 0:
        mesh_ok = False
    if "End" not in solver_log:
        raise ValueError(f"{name}: foamRun log has no normal 'End' marker; inspect the captured log")
    if not re.search(r"(?m)^\s*Time\s*=", solver_log):
        raise ValueError(f"{name}: foamRun log has no time/iteration records")
    if "FOAM FATAL" in solver_log or "FOAM FATAL" in post_log:
        raise ValueError(f"{name}: OpenFOAM emitted a fatal error")
    times = find_numeric_time_dirs(run_dir)
    if not times:
        raise ValueError(f"{name}: no non-zero time directory was written; a zero-flow/no-output run is not accepted")
    line_root = run_dir / "postProcessing/cfdwLineSamples"
    if not line_root.is_dir():
        raise ValueError(f"{name}: sampled line results were not written to postProcessing/cfdwLineSamples")
    sample_dirs = []
    for child in line_root.iterdir():
        if child.is_dir():
            try:
                sample_dirs.append((float(child.name), child))
            except ValueError:
                continue
    if not sample_dirs:
        raise ValueError(f"{name}: no sampled time directory was written")
    sample_dir = sorted(sample_dirs)[-1][1]
    samples = sorted(sample_dir.glob("*_U.xy"))
    if not samples:
        raise ValueError(f"{name}: no sampled velocity profile file was written")
    comparison_path = run_dir / "benchmark-comparison.txt"
    if not comparison_path.is_file():
        raise ValueError(f"{name}: benchmark-comparison.txt is missing; profile comparison was not run")
    comparison = read(comparison_path)
    comparison_ok = "PASS:" in comparison and "FAIL:" not in comparison
    if not comparison_ok:
        raise ValueError(f"{name}: numerical profile comparison did not pass; inspect {comparison_path}")
    return {"name": name, "run_directory": str(run_dir), "cell_count": cells,
            "checkMesh_clean": mesh_ok, "checkMesh_failed_checks": failed_checks,
            "solver_normal_end_marker": True, "written_nonzero_times": [p.name for p in times],
            "sample_directory": str(sample_dir), "velocity_sample_files": [p.name for p in samples],
            "profile_comparison_passed": comparison_ok,
            "engineering_validation": "PROFILE_SCREENING_PASSED" if mesh_ok else "REVIEW_CHECKMESH_WARNINGS"}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    preflight = sub.add_parser("preflight", help="audit benchmark case files without running CFD")
    preflight.add_argument("--source-root", type=Path, default=ROOT)
    preflight.add_argument("--include-cylinder", action="store_true",
                           help="also audit the optional Gmsh/DFG Re=20 cylinder case")
    preflight.add_argument("--json", type=Path, default=None)
    run = sub.add_parser("audit-run", help="audit captured Foundation 14 logs and sampled outputs")
    run.add_argument("--run-root", required=True, type=Path)
    run.add_argument("--json", type=Path, default=None)
    args = parser.parse_args()
    try:
        if args.command == "preflight":
            root = args.source_root.resolve()
            # The canonical Poiseuille case is part of the inherited examples tree.
            results = [audit_source_case(name, case_spec(name, root)[0]) for name in ("poiseuille", "cavity", "duct")]
            if args.include_cylinder:
                cylinder = root / "benchmarks/M10/2D/DFGCylinderRe20"
                required = (
                    "geometry/dfg_cylinder_re20.geo", "system/controlDict", "system/fvSchemes",
                    "system/fvSolution", "system/cfdworkbenchPostProcessingDict",
                    "system/cfdw-patch-types.tsv", "constant/physicalProperties",
                    "constant/momentumTransport", "0/U", "0/p",
                )
                missing = [name for name in required if not (cylinder / name).is_file()]
                if missing:
                    raise ValueError("optional DFG cylinder: missing " + ", ".join(missing))
                geo = read(cylinder / "geometry/dfg_cylinder_re20.geo")
                velocity = read(cylinder / "0/U")
                patches = read(cylinder / "system/cfdw-patch-types.tsv")
                if not all(token in geo for token in ("L = 2.2", "H = 0.41", "xc = 0.2", "yc = 0.2", "R = 0.05", "Mesh.MshFileVersion = 2.2")):
                    raise ValueError("optional DFG cylinder: geometry does not match the prescribed 2D-1 domain")
                if "codedFixedValue" not in velocity or "meanVelocity = 0.2" not in velocity or "channelHeight = 0.41" not in velocity:
                    raise ValueError("optional DFG cylinder: parabolic Re=20 inlet is missing")
                if not all(f"\n{name}\t" in patches for name in ("inlet", "outlet", "walls", "cylinder", "frontAndBack")):
                    raise ValueError("optional DFG cylinder: physical patch type manifest is incomplete")
                nu = parse_nu(read(cylinder / "constant/physicalProperties"))
                if abs(0.2 * 0.1 / nu - 20.0) > 1e-9:
                    raise ValueError("optional DFG cylinder: Re is not 20")
                results.append({"name": "dfg_cylinder_re20", "case": str(cylinder), "dimension": 2,
                                "mesh_source": "Gmsh ASCII MSH 2.2", "kinematic_viscosity_m2_s": nu,
                                "reynolds_number": 20.0, "status": "OPTIONAL_TARGET_MACHINE_RUN_REQUIRED"})
            payload: dict[str, object] = {"milestone": 10, "stage": "source_preflight", "cases": results,
                                          "status": "PASS"}
        else:
            root = args.run_root.resolve()
            results = [audit_run(name, root / name) for name in ("poiseuille", "cavity", "duct")
                       if (root / name).is_dir()]
            if not results:
                raise ValueError(f"no case run directories found under {root}")
            required_names = {"poiseuille", "cavity", "duct"}
            present = {str(item["name"]) for item in results}
            missing = sorted(required_names - present)
            payload = {"milestone": 10, "stage": "actual_openfoam_run_audit", "cases": results,
                       "missing_cases": missing,
                       "status": "PASS" if not missing and all(item["checkMesh_clean"] for item in results) else "REVIEW_REQUIRED"}
        rendered = json.dumps(payload, indent=2) + "\n"
        print(rendered, end="")
        output = getattr(args, "json", None)
        if output:
            output.parent.mkdir(parents=True, exist_ok=True)
            output.write_text(rendered, encoding="utf-8")
        return 0 if payload["status"] == "PASS" else 1
    except (OSError, ValueError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
