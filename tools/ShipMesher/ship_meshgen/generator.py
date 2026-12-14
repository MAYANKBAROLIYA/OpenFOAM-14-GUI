from __future__ import annotations

import json
import shutil
import time
from pathlib import Path
from typing import Any, Callable

from .config import validate_config
from .dict_writer import (
    calculate_background_cells,
    compute_inside_point,
    write_block_mesh_dict,
    write_snappy_hex_mesh_dict,
)
from .geometry import prepare_hull_surface
from .runner import run_openfoam_pipeline

ProgressCallback = Callable[[str, dict[str, Any]], None]


def _emit(callback: ProgressCallback | None, event: str, **payload: Any) -> None:
    if callback:
        callback(event, payload)


def _validate_hull_in_domain(config: dict[str, Any], hull_bounds: dict[str, float]) -> None:
    b = config["domain"]["bounds_m"]
    tol = 1e-6
    for axis in "xyz":
        if hull_bounds[f"{axis}_min"] < float(b[f"{axis}_min"]) - tol:
            raise ValueError(f"Hull extends below the configured {axis.upper()}-min domain boundary.")
        if hull_bounds[f"{axis}_max"] > float(b[f"{axis}_max"]) + tol:
            raise ValueError(f"Hull extends beyond the configured {axis.upper()}-max domain boundary.")
    expected_plane = config["geometry"].get("expected_open_edge_plane")
    if expected_plane:
        axis = str(expected_plane["axis"]).lower()
        if axis == "y":
            if abs(float(expected_plane["value_m"]) - float(b["y_min"])) > 1e-6:
                raise ValueError("The current open hull edge must coincide with the domain Y-min symmetry plane.")
        elif axis == "x":
            if abs(float(expected_plane["value_m"]) - float(b["x_min"])) > 1e-6 and abs(float(expected_plane["value_m"]) - float(b["x_max"])) > 1e-6:
                raise ValueError("The configured open X-edge plane must coincide with an X-domain boundary.")
        elif axis == "z":
            if abs(float(expected_plane["value_m"]) - float(b["z_min"])) > 1e-6 and abs(float(expected_plane["value_m"]) - float(b["z_max"])) > 1e-6:
                raise ValueError("The configured open Z-edge plane must coincide with a Z-domain boundary.")



def _assess_domain_clearances(config: dict[str, Any], hull_bounds: dict[str, float]) -> dict[str, Any]:
    """Report hull-to-farfield distances against a one-ship-length reference.

    This is an advisory ITTC-style screening metric, not a pass/fail standard.
    The Y-min symmetry plane is intentionally excluded from lateral far-field
    clearance because it coincides with the half-hull centreplane.
    """
    domain = config["domain"]
    b = domain["bounds_m"]
    reference_length = float(hull_bounds["x_max"] - hull_bounds["x_min"])
    if reference_length <= 0:
        raise ValueError("Could not determine a positive ship reference length from the hull X bounds.")

    if domain["inlet_side"] == "max":
        upstream = float(b["x_max"]) - float(hull_bounds["x_max"])
        downstream = float(hull_bounds["x_min"]) - float(b["x_min"])
    else:
        upstream = float(hull_bounds["x_min"]) - float(b["x_min"])
        downstream = float(b["x_max"]) - float(hull_bounds["x_max"])

    clearances = {
        "upstream": upstream,
        "downstream": downstream,
        "lateral_farfield": float(b["y_max"]) - float(hull_bounds["y_max"]),
        "bottom": float(hull_bounds["z_min"]) - float(b["z_min"]),
        "top": float(b["z_max"]) - float(hull_bounds["z_max"]),
    }
    ratios = {name: distance / reference_length for name, distance in clearances.items()}
    below_one_length = [name for name, ratio in ratios.items() if ratio < 1.0]
    return {
        "reference_length_m": reference_length,
        "clearances_m": clearances,
        "clearance_over_reference_length": ratios,
        "below_one_reference_length": below_one_length,
        "guidance": (
            "Advisory screening only: ITTC Practical Guidelines for Ship Resistance CFD "
            "describe approximately one ship length as a typical far-field placement, "
            "with larger domains often needed for free-surface or other demanding cases. "
            "Confirm boundary independence by increasing the domain and comparing results."
        ),
    }

def generate_case(
    config: dict[str, Any],
    *,
    output_dir: str | Path | None = None,
    run_openfoam: bool | None = None,
    progress: ProgressCallback | None = None,
) -> dict[str, Any]:
    """Generate an OpenFOAM Foundation 14 ship-meshing case.

    This API is deliberately UI-independent. The CFDWorkbench GUI can pass a
    Python dict created from its parameter panel, or launch the CLI and watch
    JSON progress events from QProcess.
    """
    validate_config(config)
    started = time.perf_counter()
    case_dir = Path(output_dir or config["output_case_dir"]).expanduser().resolve()
    case_dir.mkdir(parents=True, exist_ok=True)
    (case_dir / "system").mkdir(parents=True, exist_ok=True)
    (case_dir / "constant" / "triSurface").mkdir(parents=True, exist_ok=True)

    _emit(progress, "stage", name="geometry_import_and_surface_export")
    geometry_report = prepare_hull_surface(config, case_dir)
    hull_bounds = geometry_report["hull_surface_bounds_m"]
    _validate_hull_in_domain(config, hull_bounds)

    _emit(progress, "stage", name="background_mesh_dictionary")
    cell_report = write_block_mesh_dict(config, case_dir / "system" / "blockMeshDict")
    h = float(cell_report["requested_background_cell_size_m"])
    inside_point = compute_inside_point(config, hull_bounds, h)

    _emit(progress, "stage", name="snappy_hex_mesh_dictionary")
    snappy_report = write_snappy_hex_mesh_dict(
        config,
        case_dir / "system" / "snappyHexMeshDict",
        hull_bounds,
        inside_point,
    )

    # A small, deterministic command script is convenient for Linux/WSL shells.
    allrun = """#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
blockMesh 2>&1 | tee log.blockMesh
surfaceCheck constant/triSurface/hull.stl 2>&1 | tee log.surfaceCheck || true
snappyHexMesh -overwrite 2>&1 | tee log.snappyHexMesh
checkMesh -allGeometry -allTopology 2>&1 | tee log.checkMesh
"""
    (case_dir / "Allrun").write_text(allrun, encoding="utf-8")

    config_snapshot = dict(config)
    config_snapshot["output_case_dir"] = str(case_dir)
    (case_dir / "meshgen_config.json").write_text(json.dumps(config_snapshot, indent=2), encoding="utf-8")

    report: dict[str, Any] = {
        "generator_version": "0.1.0",
        "openfoam_target": "OpenFOAM Foundation 14",
        "case_directory": str(case_dir),
        "preset": config["mesh"]["preset"],
        "geometry": geometry_report,
        "background_mesh": cell_report,
        "domain_assessment": _assess_domain_clearances(config, hull_bounds),
        "snappy": snappy_report,
        "patches": {
            "water_inlet": config["domain"]["patches"]["water_inlet"],
            "air_inlet": config["domain"]["patches"]["air_inlet"],
            "outlet": config["domain"]["patches"]["outlet"],
            "symmetry": config["domain"]["patches"]["symmetry"],
            "side": config["domain"]["patches"]["side"],
            "bottom": config["domain"]["patches"]["bottom"],
            "top": config["domain"]["patches"]["top"],
            "hull": config["domain"]["patches"]["hull"],
        },
        "runtime_openfoam_validation": "not_run",
        "generation_seconds": None,
    }

    should_run = config.get("run", {}).get("run_openfoam", False) if run_openfoam is None else run_openfoam
    if should_run:
        _emit(progress, "stage", name="openfoam_meshing")
        report["openfoam_run"] = run_openfoam_pipeline(
            case_dir,
            run_surface_check=bool(config.get("run", {}).get("run_surface_check", True)),
            run_check_mesh=bool(config.get("run", {}).get("run_check_mesh", True)),
        )
        report["runtime_openfoam_validation"] = "commands_completed"

    report["generation_seconds"] = time.perf_counter() - started
    (case_dir / "meshgen_report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    _emit(progress, "complete", case_directory=str(case_dir), generation_seconds=report["generation_seconds"])
    return report
