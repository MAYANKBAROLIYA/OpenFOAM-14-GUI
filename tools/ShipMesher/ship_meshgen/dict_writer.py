from __future__ import annotations

import math
from pathlib import Path
from typing import Any


def _f(value: float) -> str:
    return f"{float(value):.9g}"


def _vec(values: tuple[float, float, float] | list[float]) -> str:
    return f"({_f(values[0])} {_f(values[1])} {_f(values[2])})"


def _clamp(value: float, low: float, high: float) -> float:
    return max(low, min(high, value))


def calculate_background_cells(config: dict[str, Any]) -> dict[str, Any]:
    bounds = config["domain"]["bounds_m"]
    mesh = config["mesh"]
    preset = mesh["presets"][mesh["preset"]]
    h = float(preset["background_cell_size_m"])
    lengths = {
        "x": float(bounds["x_max"]) - float(bounds["x_min"]),
        "y": float(bounds["y_max"]) - float(bounds["y_min"]),
        "z_lower": float(config["domain"]["waterline_z_m"]) - float(bounds["z_min"]),
        "z_upper": float(bounds["z_max"]) - float(config["domain"]["waterline_z_m"]),
    }
    counts = {
        "nx": max(1, math.ceil(lengths["x"] / h)),
        "ny": max(1, math.ceil(lengths["y"] / h)),
        "nz_lower": max(1, math.ceil(lengths["z_lower"] / h)),
        "nz_upper": max(1, math.ceil(lengths["z_upper"] / h)),
    }
    base_cells = counts["nx"] * counts["ny"] * (counts["nz_lower"] + counts["nz_upper"])
    return {
        "requested_background_cell_size_m": h,
        "counts": counts,
        "base_cell_count_estimate": int(base_cells),
        "actual_nominal_spacing_m": {
            "dx": lengths["x"] / counts["nx"],
            "dy": lengths["y"] / counts["ny"],
            "dz_lower": lengths["z_lower"] / counts["nz_lower"],
            "dz_upper": lengths["z_upper"] / counts["nz_upper"],
        },
    }


def compute_inside_point(
    config: dict[str, Any], hull_bounds: dict[str, float],
    base_cell_size: float,
) -> tuple[float, float, float]:
    supplied = config["mesh"].get("location_in_mesh")
    if supplied is not None:
        point = tuple(float(v) for v in supplied)
        if len(point) != 3:
            raise ValueError("mesh.location_in_mesh must contain exactly three coordinates.")
    else:
        b = config["domain"]["bounds_m"]
        axes = [
            (float(b["x_min"]), float(b["x_max"])),
            (float(b["y_min"]), float(b["y_max"])),
            (float(b["z_min"]), float(b["z_max"])),
        ]
        # Search interior candidate points and select the point farthest from the
        # hull AABB. It must be a pure background cell, not on a boundary or hull.
        fractions = (0.15, 0.30, 0.50, 0.70, 0.85)
        hbox = [
            (hull_bounds["x_min"], hull_bounds["x_max"]),
            (hull_bounds["y_min"], hull_bounds["y_max"]),
            (hull_bounds["z_min"], hull_bounds["z_max"]),
        ]
        candidates: list[tuple[float, tuple[float, float, float]]] = []
        margin = max(0.6 * base_cell_size, 1.0e-3)
        for fx in fractions:
            for fy in fractions:
                for fz in fractions:
                    p = tuple(lo + frac * (hi - lo) for (lo, hi), frac in zip(axes, (fx, fy, fz)))
                    if any(p[i] <= axes[i][0] + margin or p[i] >= axes[i][1] - margin for i in range(3)):
                        continue
                    distance_sq = 0.0
                    for i, (lo, hi) in enumerate(hbox):
                        if p[i] < lo:
                            distance_sq += (lo - p[i]) ** 2
                        elif p[i] > hi:
                            distance_sq += (p[i] - hi) ** 2
                    candidates.append((distance_sq, p))
        if not candidates:
            raise ValueError("Could not find an interior mesh point away from the hull. Set mesh.location_in_mesh manually.")
        point = max(candidates, key=lambda item: item[0])[1]

    b = config["domain"]["bounds_m"]
    if not (
        float(b["x_min"]) < point[0] < float(b["x_max"])
        and float(b["y_min"]) < point[1] < float(b["y_max"])
        and float(b["z_min"]) < point[2] < float(b["z_max"])
    ):
        raise ValueError(f"insidePoint {point} is not strictly inside the background domain.")
    inside_hull_aabb = all(
        hull_bounds[f"{axis}_min"] <= point["xyz".index(axis)] <= hull_bounds[f"{axis}_max"]
        for axis in "xyz"
    )
    if inside_hull_aabb:
        raise ValueError(f"insidePoint {point} lies inside the hull bounding box.")
    return point


def write_block_mesh_dict(config: dict[str, Any], output_file: Path) -> dict[str, Any]:
    domain = config["domain"]
    b = domain["bounds_m"]
    z_wl = float(domain["waterline_z_m"])
    cells = calculate_background_cells(config)
    c = cells["counts"]

    xmin, xmax = float(b["x_min"]), float(b["x_max"])
    ymin, ymax = float(b["y_min"]), float(b["y_max"])
    zmin, zmax = float(b["z_min"]), float(b["z_max"])

    vertices = [
        (xmin, ymin, zmin),  # 0
        (xmax, ymin, zmin),  # 1
        (xmax, ymax, zmin),  # 2
        (xmin, ymax, zmin),  # 3
        (xmin, ymin, z_wl),  # 4
        (xmax, ymin, z_wl),  # 5
        (xmax, ymax, z_wl),  # 6
        (xmin, ymax, z_wl),  # 7
        (xmin, ymin, zmax),  # 8
        (xmax, ymin, zmax),  # 9
        (xmax, ymax, zmax),  # 10
        (xmin, ymax, zmax),  # 11
    ]
    fmt_vertices = "\n".join(f"    {_vec(v)}" for v in vertices)

    patches = domain["patches"]
    patch_types = domain["patch_types"]
    water_faces = "(1 2 6 5)" if domain["inlet_side"] == "max" else "(0 4 7 3)"
    air_faces = "(5 6 10 9)" if domain["inlet_side"] == "max" else "(4 8 11 7)"
    outlet_water = "(0 4 7 3)" if domain["inlet_side"] == "max" else "(1 2 6 5)"
    outlet_air = "(4 8 11 7)" if domain["inlet_side"] == "max" else "(5 6 10 9)"

    boundary = f"""boundary
(
    {patches['water_inlet']}
    {{
        type patch;
        faces
        (
            {water_faces}
        );
    }}
    {patches['air_inlet']}
    {{
        type patch;
        faces
        (
            {air_faces}
        );
    }}
    {patches['outlet']}
    {{
        type patch;
        faces
        (
            {outlet_water}
            {outlet_air}
        );
    }}
    {patches['symmetry']}
    {{
        type {patch_types['symmetry']};
        faces
        (
            (0 1 5 4)
            (4 5 9 8)
        );
    }}
    {patches['side']}
    {{
        type {patch_types['side']};
        faces
        (
            (3 7 6 2)
            (7 11 10 6)
        );
    }}
    {patches['bottom']}
    {{
        type {patch_types['bottom']};
        faces
        (
            (0 3 2 1)
        );
    }}
    {patches['top']}
    {{
        type {patch_types['top']};
        faces
        (
            (8 9 10 11)
        );
    }}
);
"""
    text = f"""/*--------------------------------*- C++ -*----------------------------------*\\
| =========                 |                                                 |
| \\      /  F ield         | OpenFOAM: The Open Source CFD Toolbox           |
|  \\    /   O peration     | Version: 14 (Foundation)                        |
|   \\  /    A nd           |                                                 |
|    \\/     M anipulation  |                                                 |
\\*---------------------------------------------------------------------------*/
FoamFile
{{
    format      ascii;
    class       dictionary;
    location    "system";
    object      blockMeshDict;
}}

convertToMeters 1;

vertices
(
{fmt_vertices}
);

blocks
(
    hex (0 1 2 3 4 5 6 7) ({c['nx']} {c['ny']} {c['nz_lower']}) simpleGrading (1 1 1)
    hex (4 5 6 7 8 9 10 11) ({c['nx']} {c['ny']} {c['nz_upper']}) simpleGrading (1 1 1)
);

{boundary}
// The two blocks share the Z=waterline face. It is internal, not a boundary patch.

// ************************************************************************* //
"""
    output_file.parent.mkdir(parents=True, exist_ok=True)
    output_file.write_text(text, encoding="utf-8")
    cells["domain_bounds_m"] = dict(b)
    cells["waterline_z_m"] = z_wl
    cells["base_cell_count_estimate"] = int(cells["base_cell_count_estimate"])
    return cells


def _region_box_from_bounds(name: str, minimum: tuple[float, float, float], maximum: tuple[float, float, float]) -> str:
    return f"""    {name}
    {{
        type searchableBox;
        min {_vec(minimum)};
        max {_vec(maximum)};
    }}
"""


def _region_refinement(name: str, level: int) -> str:
    return f"""    {name}
    {{
        mode inside;
        level {int(level)};
    }}
"""


def build_refinement_boxes(config: dict[str, Any], hull_bounds: dict[str, float]) -> dict[str, dict[str, tuple[float, float, float]]]:
    domain = config["domain"]
    d = domain["bounds_m"]
    mesh = config["mesh"]
    wake = mesh["wake"]
    end = mesh["end_refinement"]
    wl = mesh["waterline_refinement"]
    clamp = lambda v, axis: _clamp(v, float(d[f"{axis}_min"]), float(d[f"{axis}_max"]))

    x_hmin, x_hmax = hull_bounds["x_min"], hull_bounds["x_max"]
    y_hmin, y_hmax = hull_bounds["y_min"], hull_bounds["y_max"]
    z_hmin, z_hmax = hull_bounds["z_min"], hull_bounds["z_max"]
    flow_dir = int(domain["flow_direction"])
    bow_at = domain["bow_at"]
    stern_at = "min" if bow_at == "max" else "max"

    # The wake extends from the stern-side hull end in the downstream flow direction.
    stern_x = x_hmin if stern_at == "min" else x_hmax
    wake_end = stern_x + flow_dir * float(wake["length_m"])
    wake_min_x, wake_max_x = sorted((stern_x, wake_end))
    wake_min = (
        clamp(wake_min_x, "x"),
        clamp(y_hmin - float(wake["side_extension_m"]), "y"),
        clamp(z_hmin - float(wake["vertical_extension_m"]), "z"),
    )
    wake_max = (
        clamp(wake_max_x, "x"),
        clamp(y_hmax + float(wake["side_extension_m"]), "y"),
        clamp(z_hmax + float(wake["vertical_extension_m"]), "z"),
    )

    ax = float(end["axial_length_m"])
    sy = float(end["side_padding_m"])
    sz = float(end["vertical_padding_m"])
    if bow_at == "max":
        bow_x = (x_hmax - ax, x_hmax + sy)
        stern_x_range = (x_hmin - sy, x_hmin + ax)
    else:
        bow_x = (x_hmin - sy, x_hmin + ax)
        stern_x_range = (x_hmax - ax, x_hmax + sy)

    def end_box(x_range: tuple[float, float]) -> tuple[tuple[float, float, float], tuple[float, float, float]]:
        return (
            (clamp(x_range[0], "x"), clamp(y_hmin - sy, "y"), clamp(z_hmin - sz, "z")),
            (clamp(x_range[1], "x"), clamp(y_hmax + sy, "y"), clamp(z_hmax + sz, "z")),
        )

    bow_min, bow_max = end_box(bow_x)
    stern_min, stern_max = end_box(stern_x_range)
    waterline_half = float(wl["half_thickness_m"])
    longitudinal_pad = float(wl["longitudinal_padding_m"])
    waterline_min = (
        clamp(x_hmin - float(wake["length_m"]) - longitudinal_pad, "x"),
        float(d["y_min"]),
        clamp(float(domain["waterline_z_m"]) - waterline_half, "z"),
    )
    waterline_max = (
        clamp(x_hmax + longitudinal_pad, "x"),
        float(d["y_max"]),
        clamp(float(domain["waterline_z_m"]) + waterline_half, "z"),
    )

    boxes = {
        "bowRefinementBox": {"min": bow_min, "max": bow_max},
        "sternRefinementBox": {"min": stern_min, "max": stern_max},
        "wakeRefinementBox": {"min": wake_min, "max": wake_max},
        "waterlineRefinementBox": {"min": waterline_min, "max": waterline_max},
    }
    for name, box in boxes.items():
        if any(box["max"][i] <= box["min"][i] for i in range(3)):
            raise ValueError(f"Calculated refinement region {name} has zero or negative extent: {box}")
    return boxes


def write_snappy_hex_mesh_dict(
    config: dict[str, Any], output_file: Path,
    hull_bounds: dict[str, float], inside_point: tuple[float, float, float],
) -> dict[str, Any]:
    mesh = config["mesh"]
    preset = mesh["presets"][mesh["preset"]]
    patches = config["domain"]["patches"]
    boxes = build_refinement_boxes(config, hull_bounds)

    geometry_entries = "".join(
        _region_box_from_bounds(name, box["min"], box["max"])
        for name, box in boxes.items()
    )
    geometry_section = f"""geometry
{{
    hull
    {{
        type triSurface;
        file "hull.stl";
    }}
{geometry_entries}}};
"""

    refinement_surface = int(preset["hull_refinement_level"])
    surface_min = max(0, refinement_surface - 1)
    region_levels = {
        "bowRefinementBox": int(preset["bow_refinement_level"]),
        "sternRefinementBox": int(preset["stern_refinement_level"]),
        "wakeRefinementBox": int(preset["wake_refinement_level"]),
        "waterlineRefinementBox": int(preset["waterline_refinement_level"]),
    }
    region_section = "\n".join(_region_refinement(name, level) for name, level in region_levels.items())

    snapping = mesh["snapping"]
    layers = mesh["layers"]
    add_layers = "true" if layers.get("enabled", False) else "false"
    calculated_final_layer_thickness = None
    if layers.get("enabled", False):
        layer_count = int(layers["n_surface_layers"])
        first_layer_thickness = float(layers["first_layer_thickness_m"])
        expansion_ratio = float(layers["expansion_ratio"])
        # Foundation v14 takes the thickness of the outermost (final) layer.
        # Convert the user's wall-adjacent first-layer target using geometric growth.
        calculated_final_layer_thickness = first_layer_thickness * expansion_ratio ** (layer_count - 1)
        layer_block = f"""    relativeSizes false;
    layers
    {{
        {patches['hull']}
        {{
            nSurfaceLayers {layer_count};
        }}
    }}
    expansionRatio {_f(expansion_ratio)};
    finalLayerThickness {_f(calculated_final_layer_thickness)};
    minThickness {_f(layers['min_thickness_m'])};
    nGrow {int(layers['n_grow'])};
    featureAngle {_f(layers['feature_angle_deg'])};
    nRelaxIter 3;
    nSmoothSurfaceNormals 1;
    nSmoothNormals 3;
    nSmoothThickness 10;
    nLayerIter {int(layers['n_layer_iter'])};"""
    else:
        layer_block = f"""    relativeSizes false;
    layers
    {{
        {patches['hull']} {{ nSurfaceLayers 0; }}
    }}
    expansionRatio 1.2;
    finalLayerThickness 0.0005;
    minThickness 0.0001;
    nGrow 1;
    featureAngle 60;
    nRelaxIter 3;
    nSmoothSurfaceNormals 1;
    nSmoothNormals 3;
    nSmoothThickness 10;
    nLayerIter 50;"""

    snap_flag = "true" if snapping.get("enabled", True) else "false"
    # Implicit feature snapping avoids a separate eMesh extraction dependency in v0.1.
    text = f"""/*--------------------------------*- C++ -*----------------------------------*\\
| =========                 |                                                 |
| \\      /  F ield         | OpenFOAM: The Open Source CFD Toolbox           |
|  \\    /   O peration     | Version: 14 (Foundation)                        |
|   \\  /    A nd           |                                                 |
|    \\/     M anipulation  |                                                 |
\\*---------------------------------------------------------------------------*/
FoamFile
{{
    format      ascii;
    class       dictionary;
    location    "system";
    object      snappyHexMeshDict;
}}

castellatedMesh true;
snap            {snap_flag};
addLayers       {add_layers};

{geometry_section}
castellatedMeshControls
{{
    maxLocalCells {int(mesh['max_local_cells'])};
    maxGlobalCells {int(preset['max_global_cells'])};
    minRefinementCells 0;
    nCellsBetweenLevels {int(mesh['n_cells_between_levels'])};
    features ();

    refinementSurfaces
    {{
        {patches['hull']}
        {{
            level ({surface_min} {refinement_surface});
            patchInfo
            {{
                type wall;
            }}
        }}
    }}

    resolveFeatureAngle {_f(snapping['resolve_feature_angle_deg'])};

    refinementRegions
    {{
{region_section}
    }}

    // Keep the fluid region. The point is generated outside the hull AABB.
    insidePoint {_vec(inside_point)};
    allowFreeStandingZoneFaces false;
}}

snapControls
{{
    nSmoothPatch {int(snapping['n_smooth_patch'])};
    tolerance {_f(snapping['tolerance'])};
    nSolveIter {int(snapping['n_solve_iter'])};
    nRelaxIter {int(snapping['n_relax_iter'])};
    nFeatureSnapIter {int(snapping['n_feature_snap_iter'])};
    implicitFeatureSnap true;
    explicitFeatureSnap false;
    multiRegionFeatureSnap false;
}}

addLayersControls
{{
{layer_block}
}}

meshQualityControls
{{
    maxNonOrtho 65;
    maxBoundarySkewness 20;
    maxInternalSkewness 4;
    maxConcave 80;
    minVol -1e30;
    minTetQuality -1;
    minTwist 0.01;
    minDeterminant 0.001;
    minFaceWeight 0.05;
    minVolRatio 0.01;
    nSmoothScale 4;
    errorReduction 0.75;
    relaxed
    {{
        maxNonOrtho 75;
    }}
}}

mergeTolerance 1e-6;

// ************************************************************************* //
"""
    output_file.parent.mkdir(parents=True, exist_ok=True)
    output_file.write_text(text, encoding="utf-8")
    return {
        "surface_refinement_min_max": [surface_min, refinement_surface],
        "region_levels": region_levels,
        "refinement_boxes_m": {
            key: {"min": list(value["min"]), "max": list(value["max"])}
            for key, value in boxes.items()
        },
        "inside_point_m": list(inside_point),
        "layers_enabled": bool(layers.get("enabled", False)),
        "first_layer_thickness_requested_m": (
            float(layers["first_layer_thickness_m"]) if layers.get("enabled", False) else None
        ),
        "final_layer_thickness_written_m": calculated_final_layer_thickness,
    }
