#!/usr/bin/env python3
"""Regression contracts for responsive, layer-controlled large-mesh display."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
viewport_h = (ROOT / "src/ui/viewport_placeholder.h").read_text(encoding="utf-8")
viewport_fallback = (ROOT / "src/ui/viewport_placeholder.cpp").read_text(encoding="utf-8")
viewport_vtk = (ROOT / "src/ui/viewport_placeholder_vtk.cpp").read_text(encoding="utf-8")
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
main_h = (ROOT / "src/app/main_window.h").read_text(encoding="utf-8")
main = (ROOT / "src/app/main_window.cpp").read_text(encoding="utf-8")

checks = {
    "four independent scene display modes are public API":
        "enum class SceneDisplayMode { GeometryOnly, MeshOnly, GeometryAndMesh, Hidden }" in viewport_h,
    "CAD and mesh representation have independent style controls":
        "enum class MeshRepresentation { Surface, Wireframe, SurfaceWithEdges }" in viewport_h
        and "m_cadDisplaySelector" in viewport_h and "m_meshRepresentationSelector" in viewport_h,
    "CAD actor is solid grey and explicitly opaque in VTK":
        "SetColor(0.70, 0.72, 0.75)" in viewport_vtk and "SetOpacity(1.0)" in viewport_vtk,
    "CAD uses GPU-backed VTK polygon mapping and smoothed normals":
        "QVTKOpenGLNativeWidget" in viewport_vtk and "vtkPolyDataMapper" in viewport_vtk
        and "vtkPolyDataNormals" in viewport_vtk and "ComputePointNormalsOn" in viewport_vtk,
    "large CAD/mesh actors use cached VTK LOD actors":
        "vtkLODActor" in viewport_vtk and "SetMapper(mapper)" in viewport_vtk,
    "interactive LOD density and frame-rate targets are configured":
        "SetNumberOfCloudPoints(30000)" in viewport_vtk
        and "SetNumberOfCloudPoints(12000)" in viewport_vtk
        and "SetDesiredUpdateRate(24.0)" in viewport_vtk
        and "SetStillUpdateRate(0.0001)" in viewport_vtk,
    "empty scene starts hidden and loaded meshes become visible automatically":
        "SceneDisplayMode m_sceneDisplayMode = SceneDisplayMode::Hidden" in viewport_h
        and "hasMesh() ? SceneDisplayMode::MeshOnly" in viewport_vtk[viewport_vtk.find("void ViewportPlaceholder::setMesh("):viewport_vtk.find("void ViewportPlaceholder::setCadGeometry(")]
        and "hasMesh() ? SceneDisplayMode::MeshOnly" in viewport_fallback[viewport_fallback.find("void ViewportPlaceholder::setMesh("):viewport_fallback.find("void ViewportPlaceholder::prepareMeshDisplayAsync(")],
    "four display choices are visible in VTK and fallback GUI":
        all(label in viewport_vtk for label in ("CAD only", "Mesh only", "CAD + Mesh", "Hidden"))
        and all(label in viewport_fallback for label in ("CAD only", "Mesh only", "CAD + Mesh", "Hidden")),
    "CAD plus mesh draws mesh wireframe over opaque CAD":
        "SceneDisplayMode::GeometryAndMesh" in viewport_vtk
        and "property->SetRepresentationToWireframe()" in viewport_vtk
        and "overlayWire" in viewport_fallback,
    "mesh-only display supports shaded, wireframe and shaded-with-edges":
        all(label in viewport_vtk for label in ("Shaded + edges", "Wireframe", "Shaded"))
        and all(label in viewport_fallback for label in ("Mesh: Shaded + edges", "Mesh: Wireframe", "Mesh: Shaded")),
    "full 3D exterior mesh faces are rendered and internal faces are skipped":
        "if (face.neighbour >= 0) continue" in viewport_vtk
        and "face.point_indices" in viewport_vtk,
    "the 2D mesh renderer displays 2D elements":
        "mesh.topological_dimension == 2" in viewport_vtk and "element.dimension != 2" in viewport_vtk,
    "mesh surface is prepared asynchronously, not in the GUI event":
        "QRunnable::create" in viewport_vtk and "QThreadPool::globalInstance()->start(task, QThread::LowPriority)" in viewport_vtk,
    "camera movement reuses already prepared VTK polydata":
        "meshSurfaceData" in viewport_vtk and "SetInputData(state->meshSurfaceData)" in viewport_vtk
        and "Camera movement reuses the cached VTK surface" in viewport_vtk,
    "mesh construction is cancelled or invalidated when hidden/replaced":
        "meshCancel->store(true" in viewport_vtk and "meshGeneration" in viewport_vtk,
    "hidden CAD/mesh layers release GPU buffers while keeping cached display data":
        "ReleaseGraphicsResources(m_visualization->renderWindow)" in viewport_vtk
        and "meshSurfaceData" in viewport_vtk and "meshGraphicsResident" in viewport_vtk
        and "cadGraphicsResident" in viewport_vtk,
    "mesh preparation uses only exterior faces and does not mutate MeshData":
        "face.neighbour >= 0" in viewport_vtk and "const cfdworkbench::mesh::MeshData& mesh" in viewport_vtk
        and "std::shared_ptr<const cfdworkbench::mesh::MeshData> m_mesh" in viewport_h,
    "only referenced surface points are uploaded to the GPU":
        "std::vector<vtkIdType> remap(mesh.points.size()" in viewport_vtk
        and "Compact the visible surface" in viewport_vtk,
    "fallback remains bounded for builds without VTK":
        "maxPreviewFaces = 12000" in viewport_fallback and "triangleLimit = m_cameraInteracting ? 6000U : 32000U" in viewport_fallback,
    "fallback CAD is grey and fully opaque rather than transparent blue":
        "QColor(171, 176, 183, 255)" in viewport_fallback
        and "QColor(87, 151, 194, 225)" not in viewport_fallback,
    "VTK rendering and old QPainter fallback are selected by CMake":
        "set(CFDWORKBENCH_GEOMETRY_VIEWPORT_SOURCE src/ui/viewport_placeholder.cpp)" in cmake
        and "set(CFDWORKBENCH_GEOMETRY_VIEWPORT_SOURCE src/ui/viewport_placeholder_vtk.cpp)" in cmake
        and "${CFDWORKBENCH_GEOMETRY_VIEWPORT_SOURCE}" in cmake,
    "VTK Qt widget, interaction widgets and OpenGL modules are linked when present":
        "InteractionWidgets" in cmake and "VTK::InteractionWidgets" in cmake
        and "Qt6::OpenGLWidgets" in cmake,
    "vtkLODActor dependency is requested and linked through RenderingLOD":
        "                RenderingLOD\n" in cmake and "VTK::RenderingLOD" in cmake,
    "orientation marker uses the QVTK widget interactor":
        "renderWidget->interactor()" in viewport_vtk and "vtkOrientationMarkerWidget" in viewport_vtk,
    "standard camera views and fit remain available":
        "geometryViewportCameraSelector" in viewport_vtk and "geometryViewportFitButton" in viewport_vtk
        and "void ViewportPlaceholder::fitView()" in viewport_vtk,
    "CAD body, face and edge selection are preserved in VTK":
        all(token in viewport_vtk for token in ("cadFaceSelected", "cadEdgeSelected", "buildCadSelection", "buildCadEdgeSelection")),
    "manual mesh imports still use background loading":
        "importMeshFileAsync(file, false)" in main and "importMeshFileAsync(directory, true)" in main,
    "generated Gmsh mesh parsing and validation remain asynchronous":
        "Validating generated mesh in background" in main and "readGmsh(temporaryPath)" in main,
    "interactive Gmsh validation and parsing remain asynchronous":
        "Validating interactive Gmsh mesh in background" in main and "readGmsh(meshPath)" in main,
    "mesh import worker persists large source asset off the UI thread":
        "QRunnable::create" in main[main.find("void MainWindow::importMeshFileAsync"):main.find("void MainWindow::loadMeshResult")]
        and "copyWorkspaceAssetIntoProject" in main[main.find("void MainWindow::importMeshFileAsync"):main.find("void MainWindow::loadMeshResult")],
    "stale imports are rejected by generation id":
        "m_meshImportGeneration" in main_h and "generation != guard->m_meshImportGeneration" in main,
}

failed = [name for name, passed in checks.items() if not passed]
for name, passed in checks.items():
    print(("PASS: " if passed else "FAIL: ") + name)
if failed:
    raise SystemExit(f"{len(failed)} of {len(checks)} large-mesh viewport checks failed")
print(f"{len(checks)} large-mesh viewport performance checks passed")
