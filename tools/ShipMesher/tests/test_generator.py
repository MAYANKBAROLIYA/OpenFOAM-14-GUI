from __future__ import annotations

import json
import re
from pathlib import Path

import numpy as np
import trimesh

from ship_meshgen.config import load_config, validate_config
from ship_meshgen.dict_writer import calculate_background_cells, compute_inside_point
from ship_meshgen.generator import generate_case

ROOT = Path(__file__).resolve().parents[1]
CONFIG = ROOT / "configs" / "current_ship.json"


def get_config():
    config, _ = load_config(CONFIG)
    return config


def _strip_comments_and_strings(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//.*", "", text)
    text = re.sub(r'"(?:\\.|[^"\\])*"', '""', text)
    return text


def test_config_validates():
    config = get_config()
    validate_config(config)


def test_preset_background_counts_are_monotonic():
    config = get_config()
    expected = {"coarse": 21_700, "medium": 99_840, "fine": 325_500}
    for preset, cells in expected.items():
        config["mesh"]["preset"] = preset
        assert calculate_background_cells(config)["base_cell_count_estimate"] == cells


def test_generate_case_extracts_current_step_and_writes_dictionaries(tmp_path):
    config = get_config()
    config["mesh"]["preset"] = "medium"
    report = generate_case(config, output_dir=tmp_path / "case")

    case = Path(report["case_directory"])
    assert (case / "system" / "blockMeshDict").is_file()
    assert (case / "system" / "snappyHexMeshDict").is_file()
    assert (case / "constant" / "triSurface" / "hull.stl").is_file()
    assert (case / "meshgen_report.json").is_file()

    geometry = report["geometry"]
    assert geometry["solids_found"] == 2
    assert geometry["solid_index_used"] == 0
    assert geometry["coincident_duplicate_solids_not_processed"] == 1
    assert geometry["hull_face_count"] == 4
    assert geometry["triangle_count"] > 100
    assert geometry["surface_watertight"] is False
    assert geometry["open_boundary_edge_count"] == 4
    assert geometry["open_edges_confined_to_expected_plane"] is True
    assert np.allclose(
        [geometry["hull_surface_bounds_m"][k] for k in ("x_min", "x_max", "y_min", "y_max", "z_min", "z_max")],
        [0.0, 40.0, 0.0, 5.0, 0.0, 8.0],
        atol=0.002,
    )

    block = (case / "system" / "blockMeshDict").read_text(encoding="utf-8")
    snappy = (case / "system" / "snappyHexMeshDict").read_text(encoding="utf-8")
    assert "waterInlet" in block and "airInlet" in block and "outlet" in block
    assert "type symmetryPlane;" in block
    for patch_name in ("side", "bottom", "top"):
        patch_block = re.search(rf"\b{patch_name}\s*\{{(.*?)\}}", block, re.S)
        assert patch_block and re.search(r"\btype\s+wall\s*;", patch_block.group(1)), \
            f"ShipMesher {patch_name} boundary should be a wall polyPatch by default"
    assert "(75 0 4)" in block and "(75 35 4)" in block
    assert "insidePoint" in snappy and "locationInMesh" not in snappy
    assert "type triSurface;" in snappy
    assert "wakeRefinementBox" in snappy and "waterlineRefinementBox" in snappy
    assert "addLayers       false;" in snappy

    for text in (block, snappy):
        stripped = _strip_comments_and_strings(text)
        for left, right in (("{", "}"), ("(", ")")):
            assert stripped.count(left) == stripped.count(right)


def test_inside_point_is_not_inside_hull_aabb():
    config = get_config()
    h = 1.5
    hull = {"x_min": 0, "x_max": 40, "y_min": 0, "y_max": 5, "z_min": 0, "z_max": 8}
    point = compute_inside_point(config, hull, h)
    assert point[0] < 0 or point[0] > 40 or point[1] < 0 or point[1] > 5 or point[2] < 0 or point[2] > 8


def test_stl_is_readable_and_metre_scaled(tmp_path):
    config = get_config()
    report = generate_case(config, output_dir=tmp_path / "case")
    stl = Path(report["geometry"]["stl_path"])
    mesh = trimesh.load_mesh(str(stl), process=True)
    assert len(mesh.faces) > 100
    assert np.allclose(mesh.bounds[0], [0, 0, 0], atol=1e-6)
    assert np.allclose(mesh.bounds[1], [40, 5, 8], atol=0.002)


def test_config_snapshot_is_json_serializable(tmp_path):
    config = get_config()
    report = generate_case(config, output_dir=tmp_path / "case")
    snapshot = json.loads((Path(report["case_directory"]) / "meshgen_config.json").read_text())
    assert snapshot["openfoam"]["version"] == "14"


def test_optional_prism_layer_controls_are_written(tmp_path):
    config = get_config()
    config["mesh"]["layers"]["enabled"] = True
    report = generate_case(config, output_dir=tmp_path / "case_layers")
    snappy = (Path(report["case_directory"]) / "system" / "snappyHexMeshDict").read_text(encoding="utf-8")
    assert "addLayers       true;" in snappy
    assert "nSurfaceLayers 5;" in snappy
    # Foundation v14 uses finalLayerThickness; convert the requested first layer
    # (0.5 mm) through four 1.2 growth steps for five total layers.
    assert "finalLayerThickness 0.0010368;" in snappy
    assert "firstLayerThickness" not in snappy


def test_two_block_mesh_has_ten_external_faces_and_no_waterline_patch(tmp_path):
    config = get_config()
    report = generate_case(config, output_dir=tmp_path / "case_blocks")
    block = (Path(report["case_directory"]) / "system" / "blockMeshDict").read_text(encoding="utf-8")
    assert block.count("hex (") == 2
    assert "waterInlet" in block and "airInlet" in block
    assert not re.search(r"^\s*waterline\s*$", block, re.MULTILINE)
    # Two inlet faces + two outlet faces + two symmetry + two side + bottom + top.
    boundary_faces = re.findall(r"^\s+\(\d+ \d+ \d+ \d+\)\s*$", block, re.MULTILINE)
    assert len(boundary_faces) == 10


def test_domain_clearance_report_flags_tight_farfield_boundaries(tmp_path):
    config = get_config()
    report = generate_case(config, output_dir=tmp_path / "case_domain")
    assessment = report["domain_assessment"]
    assert assessment["reference_length_m"] == 40.0
    assert assessment["clearances_m"]["upstream"] == 35.0
    assert assessment["clearances_m"]["downstream"] == 80.0
    assert assessment["clearance_over_reference_length"]["upstream"] == 0.875
    assert "upstream" in assessment["below_one_reference_length"]
    assert "downstream" not in assessment["below_one_reference_length"]
