#!/usr/bin/env python3
"""Validate the bundled CAD fixtures with the independent Python OCP runtime.

This checks the source fixture files with the Open CASCADE runtime packaged by
CadQuery/OCP. It is complementary evidence only: it does not compile or invoke
CFD Workbench's C++ OCCT adapter.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

try:
    from OCP.BRep import BRep_Builder, BRep_Tool
    from OCP.BRepCheck import BRepCheck_Analyzer
    from OCP.BRepMesh import BRepMesh_IncrementalMesh
    from OCP.BRepTools import BRepTools
    from OCP.IGESControl import IGESControl_Reader
    from OCP.STEPControl import STEPControl_Reader
    from OCP.StlAPI import StlAPI_Reader
    from OCP.TopAbs import TopAbs_EDGE, TopAbs_FACE, TopAbs_SHELL, TopAbs_SOLID
    from OCP.TopExp import TopExp, TopExp_Explorer
    from OCP.TopLoc import TopLoc_Location
    from OCP.TopTools import TopTools_IndexedDataMapOfShapeListOfShape, TopTools_IndexedMapOfShape
    from OCP.TopoDS import TopoDS, TopoDS_Shape
except ImportError as error:  # pragma: no cover - depends on host environment
    print(f"OCP CAD validation unavailable: {error}", file=sys.stderr)
    raise SystemExit(2)

ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / "tests" / "fixtures"
EXPECTED_TOPOLOGY = {
    "cad_unit_box.step": {"bodies": 1, "solids": 1, "faces": 6, "edges": 12},
    "cad_unit_box.iges": {"bodies": 6, "solids": 0, "faces": 6, "edges": 24},
    "cad_unit_box.brep": {"bodies": 1, "solids": 1, "faces": 6, "edges": 12},
    "cad_unit_box.stl": {"bodies": 1, "solids": 0, "faces": 12, "edges": 18},
    "cad_two_solids.brep": {"bodies": 2, "solids": 2, "faces": 12, "edges": 24},
}


def require(condition: bool, message: str) -> None:
    if not condition:
        raise RuntimeError(message)


def read_shape(path: Path) -> TopoDS_Shape:
    suffix = path.suffix.lower()
    if suffix in {".step", ".stp"}:
        reader = STEPControl_Reader()
        require(reader.ReadFile(str(path)).name == "IFSelect_RetDone", f"STEP read failed: {path.name}")
        require(reader.TransferRoots() > 0, f"STEP has no transferable roots: {path.name}")
        shape = reader.OneShape()
    elif suffix in {".iges", ".igs"}:
        reader = IGESControl_Reader()
        require(reader.ReadFile(str(path)).name == "IFSelect_RetDone", f"IGES read failed: {path.name}")
        require(reader.TransferRoots() > 0, f"IGES has no transferable roots: {path.name}")
        shape = reader.OneShape()
    elif suffix == ".brep":
        shape = TopoDS_Shape()
        require(BRepTools.Read_s(shape, str(path), BRep_Builder()), f"BREP read failed: {path.name}")
    elif suffix == ".stl":
        shape = TopoDS_Shape()
        require(StlAPI_Reader().Read(shape, str(path)), f"STL read failed: {path.name}")
    else:
        raise RuntimeError(f"Unsupported fixture extension: {path.suffix}")
    require(not shape.IsNull(), f"Reader returned a null shape: {path.name}")
    return shape


def mapped_count(shape: TopoDS_Shape, topology_type: object) -> int:
    indexed = TopTools_IndexedMapOfShape()
    TopExp.MapShapes_s(shape, topology_type, indexed)
    return indexed.Extent()


def connected_surface_body_count(shape: TopoDS_Shape) -> int:
    """Count connected face components using shared topological edges."""
    face_map = TopTools_IndexedMapOfShape()
    TopExp.MapShapes_s(shape, TopAbs_FACE, face_map)
    if face_map.Extent() == 0:
        return 0

    edge_faces = TopTools_IndexedDataMapOfShapeListOfShape()
    TopExp.MapShapesAndAncestors_s(shape, TopAbs_EDGE, TopAbs_FACE, edge_faces)
    visited: set[int] = set()
    components = 0
    for seed in range(1, face_map.Extent() + 1):
        if seed in visited:
            continue
        components += 1
        pending = [seed]
        visited.add(seed)
        while pending:
            current = pending.pop()
            face = TopoDS.Face_s(face_map.FindKey(current))
            explorer = TopExp_Explorer(face, TopAbs_EDGE)
            while explorer.More():
                adjacency_index = edge_faces.FindIndex(explorer.Current())
                if adjacency_index > 0:
                    for adjacent_face in edge_faces.FindFromIndex(adjacency_index):
                        neighbour = face_map.FindIndex(adjacent_face)
                        if neighbour > 0 and neighbour not in visited:
                            visited.add(neighbour)
                            pending.append(neighbour)
                explorer.Next()
    return components


def validate(path: Path) -> dict[str, int | bool]:
    require(path.is_file() and path.stat().st_size > 0, f"Fixture missing or empty: {path.name}")
    shape = read_shape(path)
    require(BRepCheck_Analyzer(shape, True).IsValid(), f"BREP topology is invalid: {path.name}")

    solids = mapped_count(shape, TopAbs_SOLID)
    shells = mapped_count(shape, TopAbs_SHELL)
    faces = mapped_count(shape, TopAbs_FACE)
    edges = mapped_count(shape, TopAbs_EDGE)
    # The C++ importer uses solids first, then shells, then connected
    # components of residual standalone faces. The fixtures exercise all
    # three cases, including disconnected IGES surface entities.
    bodies = solids if solids else shells if shells else connected_surface_body_count(shape)
    require(faces > 0 and edges > 0 and bodies > 0, f"No displayable topology in {path.name}")

    mesher = BRepMesh_IncrementalMesh(shape, 0.001, True, 0.35, True)
    require(mesher.IsDone(), f"Open CASCADE tessellation failed: {path.name}")
    face_map = TopTools_IndexedMapOfShape()
    TopExp.MapShapes_s(shape, TopAbs_FACE, face_map)
    triangle_count = 0
    node_count = 0
    for index in range(1, face_map.Extent() + 1):
        face = TopoDS.Face_s(face_map.FindKey(index))
        location = TopLoc_Location()
        triangulation = BRep_Tool.Triangulation_s(face, location)
        require(triangulation is not None, f"Face {index} has no display triangulation in {path.name}")
        triangle_count += triangulation.NbTriangles()
        node_count += triangulation.NbNodes()
        for node_index in range(1, triangulation.NbNodes() + 1):
            point = triangulation.Node(node_index)
            require(all(math.isfinite(value) for value in (point.X(), point.Y(), point.Z())),
                    f"Non-finite tessellation node in {path.name}")
    require(triangle_count > 0 and node_count > 0, f"No display triangles generated: {path.name}")

    # Every edge needs either a native curve or a native 3D polygon for the C++
    # display-polyline adapter to produce a pickable/renderable edge.
    curve_or_polygon_count = 0
    edge_map = TopTools_IndexedMapOfShape()
    TopExp.MapShapes_s(shape, TopAbs_EDGE, edge_map)
    for edge_index in range(1, edge_map.Extent() + 1):
        edge = TopoDS.Edge_s(edge_map.FindKey(edge_index))
        first = 0.0
        last = 0.0
        location = TopLoc_Location()
        curve = BRep_Tool.Curve_s(edge, location, first, last)
        polygon_location = TopLoc_Location()
        polygon = BRep_Tool.Polygon3D_s(edge, polygon_location)
        if curve is not None or polygon is not None:
            curve_or_polygon_count += 1
    require(curve_or_polygon_count > 0, f"No displayable native edge curves/polygons: {path.name}")

    return {
        "bodies": bodies,
        "solids": solids,
        "shells": shells,
        "faces": faces,
        "edges": edges,
        "triangles": triangle_count,
        "nodes": node_count,
        "display_edges": curve_or_polygon_count,
        "valid": True,
    }


def main() -> int:
    total = 0
    fixtures = (
        FIXTURES / "cad_unit_box.step",
        FIXTURES / "cad_unit_box.iges",
        FIXTURES / "cad_unit_box.brep",
        FIXTURES / "cad_unit_box.stl",
        FIXTURES / "cad_two_solids.brep",
    )
    for path in fixtures:
        info = validate(path)
        expected = EXPECTED_TOPOLOGY[path.name]
        for key, expected_value in expected.items():
            require(info[key] == expected_value,
                    f"Unexpected {key} for {path.name}: expected {expected_value}, got {info[key]}")
        print(
            f"PASS {path.name}: valid={info['valid']} bodies={info['bodies']} "
            f"solids={info['solids']} shells={info['shells']} faces={info['faces']} "
            f"edges={info['edges']} display_edges={info['display_edges']} "
            f"triangles={info['triangles']} nodes={info['nodes']}"
        )
        total += 1
    print(f"{total}/{len(fixtures)} CAD fixtures passed Open CASCADE {__import__('OCP').__version__} validation")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as error:
        print(f"CAD fixture validation failed: {error}", file=sys.stderr)
        raise SystemExit(1)
