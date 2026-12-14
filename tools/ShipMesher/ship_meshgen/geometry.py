from __future__ import annotations

import json
import math
import time
from pathlib import Path
from typing import Any

import cadquery as cq
import numpy as np
import trimesh


class GeometryError(RuntimeError):
    """Raised when the STEP geometry cannot be prepared safely for snappyHexMesh."""


def _bbox_dict(shape: cq.Shape, scale: float = 1.0) -> dict[str, float]:
    box = shape.BoundingBox()
    return {
        "x_min": box.xmin * scale,
        "x_max": box.xmax * scale,
        "y_min": box.ymin * scale,
        "y_max": box.ymax * scale,
        "z_min": box.zmin * scale,
        "z_max": box.zmax * scale,
    }


def _face_is_on_outer_box(face: cq.Face, outer: cq.BoundBox, tolerance: float) -> bool:
    """Return True only for a planar face lying on one of the STEP solid's outer planes."""
    if face.geomType() != "PLANE":
        return False
    box = face.BoundingBox()
    on_x_plane = abs(box.xmax - box.xmin) <= tolerance and (
        abs(box.xmin - outer.xmin) <= tolerance or abs(box.xmax - outer.xmax) <= tolerance
    )
    on_y_plane = abs(box.ymax - box.ymin) <= tolerance and (
        abs(box.ymin - outer.ymin) <= tolerance or abs(box.ymax - outer.ymax) <= tolerance
    )
    on_z_plane = abs(box.zmax - box.zmin) <= tolerance and (
        abs(box.zmin - outer.zmin) <= tolerance or abs(box.zmax - outer.zmax) <= tolerance
    )
    return on_x_plane or on_y_plane or on_z_plane


def _boundary_edge_count(mesh: trimesh.Trimesh) -> tuple[int, np.ndarray]:
    if len(mesh.edges_unique) == 0:
        return 0, np.empty((0, 2, 3), dtype=float)
    edges = mesh.edges_sorted
    unique_edges, counts = np.unique(edges, axis=0, return_counts=True)
    boundary = unique_edges[counts == 1]
    return int(len(boundary)), mesh.vertices[boundary] if len(boundary) else np.empty((0, 2, 3))


def prepare_hull_surface(config: dict[str, Any], case_dir: Path) -> dict[str, Any]:
    """Extract internal hull faces from a STEP fluid-domain solid and export a metre STL.

    The current STEP is a Boolean-subtracted fluid domain. Its six planar outer-box
    faces are excluded; the remaining inner faces form the ship surface. The current
    file contains two coincident solids, so the configured solid_index (default 0) is
    used once. No geometric healing or duplicate-solid removal is performed.
    """
    geometry = config["geometry"]
    step_path = Path(geometry["step_file"]).resolve()
    if not step_path.is_file():
        raise GeometryError(f"STEP file not found: {step_path}")

    started = time.perf_counter()
    try:
        imported = cq.importers.importStep(str(step_path)).val()
    except Exception as exc:  # pragma: no cover - exact exception depends on OCP
        raise GeometryError(f"CadQuery/OpenCascade could not read STEP file: {exc}") from exc

    solids = imported.Solids()
    solid_index = int(geometry.get("solid_index", 0))
    if not solids:
        raise GeometryError("STEP file did not contain a solid. Version 0.1 expects a Boolean-subtracted fluid-domain solid.")
    if solid_index < 0 or solid_index >= len(solids):
        raise GeometryError(f"solid_index={solid_index} is out of range; STEP contains {len(solids)} solids.")

    solid = solids[solid_index]
    if not solid.isValid():
        raise GeometryError(f"Selected STEP solid {solid_index} is not a valid OpenCascade solid.")

    scale_to_m = float(geometry["step_scale_to_m"])
    outer_box = solid.BoundingBox()
    tol_raw = float(geometry.get("outer_face_tolerance_mm", 0.01))

    selected_faces = [
        face for face in solid.Faces()
        if not _face_is_on_outer_box(face, outer_box, tol_raw)
    ]
    if not selected_faces:
        raise GeometryError(
            "No internal hull faces were identified. The STEP may be a hull-only solid; "
            "that input mode is not implemented in v0.1."
        )

    hull_compound = cq.Compound.makeCompound(selected_faces)
    if not hull_compound.isValid():
        raise GeometryError("The extracted hull-face compound failed OpenCascade validity checking.")

    # STEP geometry is converted to metres before STL export. No coordinates are
    # inferred from the file name or hard-coded into the mesher.
    hull_m = hull_compound.scale(scale_to_m)
    tri_surface_dir = case_dir / "constant" / "triSurface"
    tri_surface_dir.mkdir(parents=True, exist_ok=True)
    stl_path = tri_surface_dir / "hull.stl"
    cq.exporters.export(
        hull_m,
        str(stl_path),
        exportType="STL",
        tolerance=float(geometry.get("stl_linear_tolerance_m", 0.001)),
        angularTolerance=float(geometry.get("stl_angular_tolerance_rad", 0.1)),
    )
    if not stl_path.is_file() or stl_path.stat().st_size < 84:
        raise GeometryError("STL export failed or produced an empty surface file.")

    try:
        mesh = trimesh.load_mesh(str(stl_path), file_type="stl", process=True)
    except Exception as exc:
        raise GeometryError(f"Could not read back the generated STL for validation: {exc}") from exc
    if not isinstance(mesh, trimesh.Trimesh) or len(mesh.faces) == 0:
        raise GeometryError("Generated hull STL contains no triangles.")
    if not np.isfinite(mesh.vertices).all():
        raise GeometryError("Generated STL contains non-finite coordinates.")

    mesh_bounds = {
        "x_min": float(mesh.bounds[0, 0]), "x_max": float(mesh.bounds[1, 0]),
        "y_min": float(mesh.bounds[0, 1]), "y_max": float(mesh.bounds[1, 1]),
        "z_min": float(mesh.bounds[0, 2]), "z_max": float(mesh.bounds[1, 2]),
    }
    boundary_count, boundary_edges = _boundary_edge_count(mesh)
    expected_plane = geometry.get("expected_open_edge_plane")
    boundary_edges_on_expected_plane = False
    if boundary_count:
        if not expected_plane:
            raise GeometryError(
                f"Hull STL has {boundary_count} open boundary edges but no expected_open_edge_plane was configured."
            )
        axis = str(expected_plane.get("axis", "y")).lower()
        axis_index = {"x": 0, "y": 1, "z": 2}.get(axis)
        if axis_index is None:
            raise GeometryError("expected_open_edge_plane.axis must be x, y, or z.")
        expected_value = float(expected_plane["value_m"])
        edge_tolerance = max(1.0e-7, scale_to_m * tol_raw * 2.0)
        boundary_edges_on_expected_plane = bool(
            np.all(np.abs(boundary_edges[:, :, axis_index] - expected_value) <= edge_tolerance)
        )
        if not boundary_edges_on_expected_plane:
            raise GeometryError(
                f"Hull STL has {boundary_count} open edges not confined to {axis.upper()}={expected_value:g} m. "
                "The open surface is not the expected half-domain symmetry cut."
            )

    if not mesh.is_winding_consistent:
        trimesh.repair.fix_winding(mesh)
    if not mesh.is_winding_consistent:
        raise GeometryError("Hull STL triangle winding is inconsistent after repair.")

    # Validate geometry units/bounds against the B-rep result.
    brep_bounds = _bbox_dict(hull_compound, scale_to_m)
    bounds_delta = max(abs(mesh_bounds[key] - brep_bounds[key]) for key in brep_bounds)
    if bounds_delta > max(5.0e-3, float(geometry.get("stl_linear_tolerance_m", 0.001)) * 10):
        raise GeometryError(f"STL and STEP surface bounds disagree by {bounds_delta:g} m.")

    solid_volumes = [float(s.Volume()) for s in solids]
    duplicate_solid_count = 0
    for candidate_index, volume in enumerate(solid_volumes):
        if candidate_index != solid_index and math.isclose(volume, solid_volumes[solid_index], rel_tol=1e-10, abs_tol=1e-6):
            other = _bbox_dict(solids[candidate_index], 1.0)
            this = _bbox_dict(solid, 1.0)
            if all(math.isclose(other[k], this[k], rel_tol=1e-10, abs_tol=1e-6) for k in this):
                duplicate_solid_count += 1

    report: dict[str, Any] = {
        "step_file": str(step_path),
        "step_scale_to_m": scale_to_m,
        "solids_found": len(solids),
        "solid_index_used": solid_index,
        "coincident_duplicate_solids_not_processed": duplicate_solid_count,
        "selected_solid_valid": bool(solid.isValid()),
        "selected_solid_volume_m3": solid.Volume() * scale_to_m**3,
        "step_outer_bounds_m": _bbox_dict(solid, scale_to_m),
        "solid_face_count": len(solid.Faces()),
        "hull_face_count": len(selected_faces),
        "hull_face_types": [face.geomType() for face in selected_faces],
        "hull_surface_bounds_m": mesh_bounds,
        "stl_path": str(stl_path),
        "stl_size_bytes": stl_path.stat().st_size,
        "triangle_count": int(len(mesh.faces)),
        "vertex_count": int(len(mesh.vertices)),
        "surface_watertight": bool(mesh.is_watertight),
        "surface_winding_consistent": bool(mesh.is_winding_consistent),
        "open_boundary_edge_count": boundary_count,
        "open_edges_confined_to_expected_plane": boundary_edges_on_expected_plane if boundary_count else True,
        "expected_open_edge_plane": expected_plane,
        "step_to_stl_bounds_max_error_m": bounds_delta,
        "geometry_preparation_seconds": time.perf_counter() - started,
        "notes": [
            "The first configured STEP solid is used; coincident duplicate solids are not processed.",
            "Outer fluid-domain box faces are excluded from hull.stl.",
            "The current half-domain hull surface remains open at the Y-min symmetry cut; this is intentional for the configured symmetryPlane boundary.",
            "A non-watertight surface is not a complete validation of snappyHexMesh compatibility; run surfaceCheck and snappyHexMesh in OpenFOAM Foundation 14.",
        ],
    }
    report_path = case_dir / "geometry_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    return report
