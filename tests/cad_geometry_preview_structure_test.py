
#!/usr/bin/env python3
"""Source-contract checks for the independent OpenCASCADE CAD subsystem."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

main = (ROOT / "src/app/main_window.cpp").read_text(encoding="utf-8")
main_h = (ROOT / "src/app/main_window.h").read_text(encoding="utf-8")
viewport = (ROOT / "src/ui/viewport_placeholder.cpp").read_text(encoding="utf-8")
viewport_vtk = (ROOT / "src/ui/viewport_placeholder_vtk.cpp").read_text(encoding="utf-8")
viewport_h = (ROOT / "src/ui/viewport_placeholder.h").read_text(encoding="utf-8")
core = (ROOT / "src/geometry/cad_geometry.cpp").read_text(encoding="utf-8")
core_h = (ROOT / "src/geometry/cad_geometry.h").read_text(encoding="utf-8")
tree = (ROOT / "src/ui/simulation_tree_widget.cpp").read_text(encoding="utf-8")
cmake = (ROOT / "cmake/ProjectSettings.cmake").read_text(encoding="utf-8")

import_block = (
    main.split("void MainWindow::importGeometry()", 1)[1]
    .split("void MainWindow::generateGmshMesh()", 1)[0]
)

mesh_block = (
    main.split("void MainWindow::generateGmshMesh()", 1)[1]
    .split("void MainWindow::importGmshMesh()", 1)[0]
)

cad_tests = (
    ROOT / "tests/cad_geometry_tests.cpp"
).read_text(encoding="utf-8")

fixture_validation = (
    ROOT / "scripts/validate-cad-fixtures.py"
).read_text(encoding="utf-8")


# ------------------------------------------------------------
# OpenCASCADE CMake configuration contract
# ------------------------------------------------------------

cmake_lower = cmake.lower()

occt_package_detection = (
    "find_package(OpenCASCADE CONFIG QUIET COMPONENTS" in cmake
)

occt_required_components = all(
    component in cmake
    for component in (
        "FoundationClasses",
        "ModelingData",
        "ModelingAlgorithms",
    )
)

occt_optional_configuration = (
    "CFDWORKBENCH_WITH_OCCT=1" in cmake
)

occt_direct_toolkit_linking = all(
    toolkit in cmake
    for toolkit in (
        "TKernel",
        "TKMath",
        "TKG2d",
        "TKG3d",
        "TKGeomBase",
        "TKBRep",
        "TKGeomAlgo",
        "TKTopAlgo",
        "TKPrim",
        "TKMesh",
        "TKXSBase",
        "TKDE",
        "TKDESTEP",
        "TKDEIGES",
        "TKDESTL",
    )
)

occt_runtime_detection = (
    "OpenCASCADE_BINARY_DIR" in cmake
)


checks = {
    "CAD import uses the independent OCCT service":
        "importCadGeometry(sourcePath, options)" in import_block,

    "CAD import does not locate or launch Gmsh":
        all(
            token not in import_block.lower()
            for token in (
                "gmsh.exe",
                "qprocess",
                "process->start",
                "readgmsh",
            )
        ),

    "CAD kernel import service contains no mesher process dependency":
        all(
            token not in core.lower()
            for token in (
                "qprocess",
                "gmsh.exe",
                "readgmsh",
            )
        ),

    "Gmsh preview process and temporary MSH bridge are removed":
        "startGeometryPreview" not in main
        and "m_geometryPreviewProcess" not in main_h
        and "QTemporaryDir" not in main_h,

    "STEP and IGES readers are provided by OCCT":
        "STEPControl_Reader" in core
        and "IGESControl_Reader" in core,

    "native BREP shape remains retained":
        "native_shape" in core_h
        and "TopoDS_Shape" in core,

    "CAD tessellation is created in the CAD kernel":
        "BRepMesh_IncrementalMesh" in core
        and "Poly_Triangulation" in core,

    "interactive Gmsh is launched through WSL using the selected distribution":
        'launch.program = "/usr/bin/gmsh"' in main
        and "buildWslLaunchArguments(launch)" in main,

    "Gmsh .geo is included as a geometry source rather than silently meshed during CAD import":
        "m_geometryIsGmshScript || geometrySuffix == QStringLiteral(\"geo\")" in main,

    "CAD and mesh are separate viewport objects":
        "m_cadGeometry" in main_h
        and "m_mesh" in viewport_h
        and "m_cadGeometry" in viewport_h,

    "fit view includes CAD geometry and cached bounds for visible mesh layers":
        "m_cadGeometry->bounds.minimum" in viewport
        and "m_meshDisplayCache->bounds" in viewport
        and "includeProjectedPoint({x, y, z})" in viewport
        and "m_meshDisplayMode != MeshDisplayMode::Hidden" in viewport
        and "ComputeVisiblePropBounds" in viewport_vtk,

    "selected edges remain visible in shaded mode":
        "m_displayStyle != DisplayStyle::Shaded || m_selectedCadEdge >= 0" in viewport
        and "m_displayStyle == DisplayStyle::Shaded && !selectedEdge" in viewport,

    "viewport supports shaded and wireframe modes":
        "DisplayStyle::Shaded" in viewport
        and "DisplayStyle::Wireframe" in viewport,

    "VTK geometry renderer provides opaque neutral CAD shading":
        "SetColor(0.70, 0.72, 0.75)" in viewport_vtk and "SetOpacity(1.0)" in viewport_vtk,

    "CAD and mesh are independently switchable without deleting either source":
        "SceneDisplayMode::GeometryAndMesh" in viewport_vtk
        and "m_cadGeometry = std::move(geometry)" in viewport_vtk
        and "m_mesh = std::move(mesh)" in viewport_vtk,

    "viewport supports camera orbit, pan and zoom":
        "m_yaw" in viewport
        and "m_pan" in viewport
        and "m_zoom" in viewport
        and "wheelEvent" in viewport,

    "viewport supports face picking and highlighting":
        "pickCadFace" in viewport
        and "cadFaceSelected" in viewport_h
        and "m_selectedCadFace" in viewport
        and "vtkCellPicker" in viewport_vtk
        and "GetCellId()" in viewport_vtk,

    "viewport supports edge picking and highlighting":
        "pickCadEdge" in viewport
        and "cadEdgeSelected" in viewport_h
        and "m_selectedCadEdge" in viewport
        and "buildCadEdgeSelection" in viewport_vtk,

    "viewport edge pick uses Shift-click and resolves tree selection":
        "Qt::ShiftModifier" in viewport
        and "findCadEdgeItem(edgeId)" in main,

    "body selection highlights all faces belonging to that BREP body":
        "triangle.body_id == m_selectedCadBody" in viewport
        and "setSelectedCadTopology" in viewport
        and "triangle.body_id != bodyId" in viewport_vtk,

    "BRep model records actual body-to-face membership":
        "std::vector<int> face_ids" in core_h
        and "faceBody" in core
        and "body.face_ids.push_back" in core,

    "standalone surfaces are grouped by shared-edge connectivity":
        "MapShapesAndAncestors" in core
        and "pendingFaces" in core
        and "faceMap.FindIndex(iterator.Value())" in core,

    "body count is derived from populated body records":
        "model.body_count = model.bodies.size()" in core,

    "each face and display triangle retains its owning body ID":
        "faceInfo.body_id = faceBody" in core
        and "faceInfo.body_id});" in core,

    "tree exposes actual body, face and edge topology":
        "cadBody:%1" in tree
        and "cadFace:%1" in tree
        and "cadEdge:%1" in tree,

    "CAD source topology is validated before tessellation":
        "BRepCheck_Analyzer" in core
        and "!validity.IsValid()" in core
        and core.index("!validity.IsValid()")
        < core.index("BRepMesh_IncrementalMesh mesher"),

    "faceted edge polygons are handled when curves are unavailable":
        "BRep_Tool::Polygon3D" in core
        and "Poly_Polygon3D" in core,

    # Updated OCCT configuration checks.
    "OCCT package detection uses component-aware optional configuration":
        occt_package_detection,

    "OCCT configuration requests the required modeling components":
        occt_required_components,

    "OCCT support is enabled through the optional compile definition":
        occt_optional_configuration,

    "OCCT required toolkits are linked directly":
        occt_direct_toolkit_linking,

    "native CAD test covers all four interchange formats":
        all(
            name in cad_tests
            for name in (
                "stepModel",
                "igesModel",
                "brepModel",
                "stlModel",
            )
        ),

    "native CAD test covers independent multiple-solid compounds":
        "twoSolidsModel" in cad_tests
        and "cad_two_solids.brep" in fixture_validation,

    "OCCT runtime DLL directory is auto-detected from package config":
        occt_runtime_detection,

    "CAD tessellation uses relative source-scale deflection":
        "relative_linear_deflection" in core_h
        and "options.relative_linear_deflection" in core,
}


# ------------------------------------------------------------
# Report
# ------------------------------------------------------------

for label, passed in checks.items():
    print(f"{'PASS' if passed else 'FAIL'}: {label}")

passed_count = sum(checks.values())
total_count = len(checks)

print(
    f"{passed_count}/{total_count} "
    "independent CAD architecture checks passed"
)

raise SystemExit(0 if all(checks.values()) else 1)
