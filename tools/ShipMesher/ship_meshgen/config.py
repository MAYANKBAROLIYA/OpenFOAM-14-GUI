from __future__ import annotations

import json
from pathlib import Path
from typing import Any


PRESETS: dict[str, dict[str, int | float]] = {
    "coarse": {
        "background_cell_size_m": 2.5,
        "hull_refinement_level": 3,
        "bow_refinement_level": 3,
        "stern_refinement_level": 3,
        "waterline_refinement_level": 2,
        "wake_refinement_level": 2,
        "max_global_cells": 2_000_000,
    },
    "medium": {
        "background_cell_size_m": 1.5,
        "hull_refinement_level": 4,
        "bow_refinement_level": 4,
        "stern_refinement_level": 4,
        "waterline_refinement_level": 3,
        "wake_refinement_level": 3,
        "max_global_cells": 8_000_000,
    },
    "fine": {
        "background_cell_size_m": 1.0,
        "hull_refinement_level": 5,
        "bow_refinement_level": 5,
        "stern_refinement_level": 5,
        "waterline_refinement_level": 4,
        "wake_refinement_level": 4,
        "max_global_cells": 20_000_000,
    },
}


def default_config(project_root: Path | None = None) -> dict[str, Any]:
    root = project_root or Path(__file__).resolve().parents[1]
    return {
        "schema_version": "1.0",
        "openfoam": {
            "distribution": "OpenFOAM Foundation",
            "version": "14",
        },
        "geometry": {
            "step_file": str((root / "test_geometry" / "ship_cfd.stp").resolve()),
            "step_scale_to_m": 0.001,
            "solid_index": 0,
            "outer_face_tolerance_mm": 0.01,
            "stl_linear_tolerance_m": 0.001,
            "stl_angular_tolerance_rad": 0.1,
            "selection_mode": "inner_faces_from_fluid_domain",
            "expected_open_edge_plane": {"axis": "y", "value_m": 0.0},
        },
        "domain": {
            "bounds_m": {
                "x_min": -80.0,
                "x_max": 75.0,
                "y_min": 0.0,
                "y_max": 35.0,
                "z_min": -35.0,
                "z_max": 25.0,
            },
            "waterline_z_m": 4.0,
            "flow_axis": "x",
            "flow_direction": -1,
            "inlet_side": "max",
            "bow_at": "max",
            "patches": {
                "water_inlet": "waterInlet",
                "air_inlet": "airInlet",
                "outlet": "outlet",
                "symmetry": "symmetry",
                "side": "side",
                "bottom": "bottom",
                "top": "top",
                "hull": "hull",
            },
            "patch_types": {
                "symmetry": "symmetryPlane",
                # These are physical far-field/ground boundaries. Keep them as
                # OpenFOAM wall polyPatches so U can use slip/noSlip fields.
                "side": "wall",
                "bottom": "wall",
                "top": "wall",
            },
        },
        "mesh": {
            "preset": "medium",
            "presets": PRESETS,
            "max_local_cells": 250_000,
            "n_cells_between_levels": 2,
            "wake": {
                "length_m": 35.0,
                "side_extension_m": 12.0,
                "vertical_extension_m": 10.0,
            },
            "end_refinement": {
                "axial_length_m": 8.0,
                "side_padding_m": 5.0,
                "vertical_padding_m": 3.0,
            },
            "waterline_refinement": {
                "half_thickness_m": 2.0,
                "longitudinal_padding_m": 10.0,
            },
            "snapping": {
                "enabled": True,
                "n_smooth_patch": 3,
                "tolerance": 2.0,
                "n_solve_iter": 30,
                "n_relax_iter": 5,
                "n_feature_snap_iter": 10,
                "resolve_feature_angle_deg": 30.0,
            },
            "layers": {
                "enabled": False,
                "n_surface_layers": 5,
                "first_layer_thickness_m": 0.0005,
                "expansion_ratio": 1.2,
                "min_thickness_m": 0.0001,
                "n_grow": 1,
                "feature_angle_deg": 60.0,
                "n_layer_iter": 50,
            },
            "location_in_mesh": None,
        },
        "run": {
            "run_openfoam": False,
            "run_surface_check": True,
            "run_check_mesh": True,
        },
        "output_case_dir": str((root / "generated_case").resolve()),
    }


def load_config(path: str | Path) -> tuple[dict[str, Any], Path]:
    config_path = Path(path).expanduser().resolve()
    if not config_path.is_file():
        raise FileNotFoundError(f"Configuration file does not exist: {config_path}")
    with config_path.open("r", encoding="utf-8") as handle:
        config = json.load(handle)

    # Paths in JSON are resolved relative to the configuration file. Absolute
    # paths remain absolute, allowing the same configuration to be used by CLI
    # and GUI callers without changing the process working directory.
    for section, key in (("geometry", "step_file"),):
        value = Path(config[section][key]).expanduser()
        if not value.is_absolute():
            value = (config_path.parent / value).resolve()
        config[section][key] = str(value)

    output_dir = Path(config.get("output_case_dir", "generated_case")).expanduser()
    if not output_dir.is_absolute():
        output_dir = (config_path.parent / output_dir).resolve()
    config["output_case_dir"] = str(output_dir)
    return config, config_path


def validate_config(config: dict[str, Any]) -> None:
    errors: list[str] = []
    if config.get("schema_version") != "1.0":
        errors.append("schema_version must be '1.0'.")
    of = config.get("openfoam", {})
    if of.get("distribution") != "OpenFOAM Foundation" or str(of.get("version")) != "14":
        errors.append("This generator currently targets OpenFOAM Foundation 14 only.")

    geometry = config.get("geometry", {})
    if not Path(geometry.get("step_file", "")).is_file():
        errors.append(f"STEP file not found: {geometry.get('step_file')}")
    if geometry.get("selection_mode") != "inner_faces_from_fluid_domain":
        errors.append("Version 0.1 supports selection_mode='inner_faces_from_fluid_domain' only.")
    if float(geometry.get("step_scale_to_m", 0)) <= 0:
        errors.append("geometry.step_scale_to_m must be positive.")

    domain = config.get("domain", {})
    bounds = domain.get("bounds_m", {})
    for axis in "xyz":
        low = bounds.get(f"{axis}_min")
        high = bounds.get(f"{axis}_max")
        if low is None or high is None or float(high) <= float(low):
            errors.append(f"Invalid domain bounds for {axis.upper()}.")
    if domain.get("flow_axis") != "x":
        errors.append("Version 0.1 supports the ship longitudinal flow axis X only.")
    if domain.get("flow_direction") not in (-1, 1):
        errors.append("domain.flow_direction must be -1 or +1.")
    if domain.get("inlet_side") not in ("min", "max"):
        errors.append("domain.inlet_side must be 'min' or 'max'.")
    expected_flow = -1 if domain.get("inlet_side") == "max" else 1
    if domain.get("flow_direction") != expected_flow:
        errors.append("flow_direction must point from inlet_side toward the opposite X boundary.")
    if domain.get("bow_at") not in ("min", "max"):
        errors.append("domain.bow_at must be 'min' or 'max'.")
    if domain.get("bow_at") != domain.get("inlet_side"):
        errors.append("For the current resistance setup, bow_at should match inlet_side (the upstream end).")
    if domain.get("patch_types", {}).get("symmetry") != "symmetryPlane":
        errors.append("The current half-domain STEP surface terminates at Y-min; use a symmetryPlane patch there.")

    waterline = float(domain.get("waterline_z_m", 0))
    if bounds and not (float(bounds["z_min"]) < waterline < float(bounds["z_max"])):
        errors.append("waterline_z_m must lie strictly inside the domain Z bounds.")

    mesh = config.get("mesh", {})
    if mesh.get("preset") not in (mesh.get("presets") or PRESETS):
        errors.append("mesh.preset must be coarse, medium, or fine.")
    if int(mesh.get("n_cells_between_levels", 0)) < 1:
        errors.append("mesh.n_cells_between_levels must be >= 1.")
    for group in ("wake", "end_refinement", "waterline_refinement"):
        for key, value in mesh.get(group, {}).items():
            if float(value) <= 0:
                errors.append(f"mesh.{group}.{key} must be positive.")
    layers = mesh.get("layers", {})
    if layers.get("enabled"):
        if int(layers.get("n_surface_layers", 0)) < 1:
            errors.append("At least one prism layer is required when layers are enabled.")
        if float(layers.get("first_layer_thickness_m", 0)) <= 0:
            errors.append("first_layer_thickness_m must be positive.")
        if float(layers.get("expansion_ratio", 0)) < 1:
            errors.append("expansion_ratio must be >= 1.")
        if float(layers.get("min_thickness_m", 0)) <= 0:
            errors.append("layers.min_thickness_m must be positive.")
        else:
            final_layer = float(layers.get("first_layer_thickness_m", 0)) * float(
                layers.get("expansion_ratio", 1)
            ) ** (int(layers.get("n_surface_layers", 1)) - 1)
            if float(layers["min_thickness_m"]) > final_layer:
                errors.append("layers.min_thickness_m cannot exceed the calculated final layer thickness.")
        if int(layers.get("n_grow", -1)) < 0:
            errors.append("layers.n_grow must be >= 0.")
        if int(layers.get("n_layer_iter", 0)) < 1:
            errors.append("layers.n_layer_iter must be >= 1.")

    if errors:
        raise ValueError("Invalid meshing configuration:\n - " + "\n - ".join(errors))


def preset_values(config: dict[str, Any]) -> dict[str, Any]:
    mesh = config["mesh"]
    preset_name = mesh["preset"]
    presets = mesh.get("presets", PRESETS)
    if preset_name not in presets:
        raise ValueError(f"Unknown mesh preset: {preset_name}")
    return dict(presets[preset_name])
