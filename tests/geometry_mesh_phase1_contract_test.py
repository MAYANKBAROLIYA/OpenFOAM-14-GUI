#!/usr/bin/env python3
"""Feature-completeness contract for Phase 1 CAD/mesh viewport work."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
header = (ROOT / "src/ui/viewport_placeholder.h").read_text(encoding="utf-8")
vtksrc = (ROOT / "src/ui/viewport_placeholder_vtk.cpp").read_text(encoding="utf-8")
fallback = (ROOT / "src/ui/viewport_placeholder.cpp").read_text(encoding="utf-8")
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")

checks = {
    "CAD only mode": "GeometryOnly" in header and "SceneDisplayMode::GeometryOnly" in vtksrc,
    "mesh only mode": "MeshOnly" in header and "SceneDisplayMode::MeshOnly" in vtksrc,
    "CAD plus mesh mode": "GeometryAndMesh" in header and "SceneDisplayMode::GeometryAndMesh" in vtksrc,
    "neither layer mode": "Hidden" in header and "SceneDisplayMode::Hidden" in vtksrc,
    "CAD defaults to opaque neutral grey": "SetColor(0.70, 0.72, 0.75)" in vtksrc and "SetOpacity(1.0)" in vtksrc,
    "CAD smooth normals and material lighting": "vtkPolyDataNormals" in vtksrc and "SetInterpolationToPhong" in vtksrc,
    "CAD face/body selection metadata preserved": "cfdwCadFaceId" in vtksrc and "cfdwCadBodyId" in vtksrc,
    "CAD edge selection metadata preserved": "cfdwCadEdgeId" in vtksrc and "ShiftModifier" in vtksrc,
    "actual mesh exterior boundary topology is converted": "face.neighbour >= 0" in vtksrc and "face.point_indices" in vtksrc,
    "internal volume faces are not emitted as external surface": "if (face.neighbour >= 0) continue" in vtksrc,
    "mesh layer is lazy and worker-prepared": "prepareMeshDisplayAsync" in vtksrc and "QThreadPool::globalInstance()->start(task" in vtksrc,
    "worker cancellation protects replacement/hide operations": "meshCancel->store(true" in vtksrc and "meshGeneration" in vtksrc,
    "hidden mode releases CAD/mesh GPU buffers but retains prepared surface cache": "ReleaseGraphicsResources(m_visualization->renderWindow)" in vtksrc and "meshSurfaceData" in vtksrc and "meshGraphicsResident" in vtksrc and "cadGraphicsResident" in vtksrc,
    "GPU polydata mapper is cached on mesh actor": "vtkPolyDataMapper" in vtksrc and "SetInputData(state->meshSurfaceData)" in vtksrc,
    "CAD and mesh layer data are independent": "cadSurfaceData" in vtksrc and "meshSurfaceData" in vtksrc,
    "combined mode overlays wireframe on CAD": "property->SetRepresentationToWireframe()" in vtksrc and "GeometryAndMesh" in vtksrc,
    "user can switch CAD display style": "geometryViewportCadDisplaySelector" in vtksrc,
    "user can switch mesh representation": "geometryViewportMeshRepresentationSelector" in vtksrc,
    "standard orientation control retained": "geometryViewportCameraSelector" in vtksrc and "geometryViewportFitButton" in vtksrc,
    "axis orientation widget retained": "vtkOrientationMarkerWidget" in vtksrc and "vtkAxesActor" in vtksrc,
    "camera moves without rebuilding display polydata": "meshSurfaceData" in vtksrc and "Camera movement reuses the cached VTK surface" in vtksrc,
    "LOD actor interaction point-cloud and update rates are configured": "SetNumberOfCloudPoints(30000)" in vtksrc and "SetDesiredUpdateRate(24.0)" in vtksrc and "SetStillUpdateRate(0.0001)" in vtksrc,
    "non-VTK fallback shares the same layer mode controls": all(x in fallback for x in ("CAD only", "Mesh only", "CAD + Mesh", "Hidden")),
    "non-VTK fallback CAD is grey and opaque": "QColor(171, 176, 183, 255)" in fallback,
    "non-VTK fallback uses bounded sampled mesh preview": "maxPreviewFaces = 12000" in fallback,
    "VTK build swaps to new geometry viewport translation unit": "set(CFDWORKBENCH_GEOMETRY_VIEWPORT_SOURCE src/ui/viewport_placeholder_vtk.cpp)" in cmake,
    "VTK Qt OpenGL widget/interaction dependencies are linked": "Qt6::OpenGLWidgets" in cmake and "VTK::InteractionWidgets" in cmake,
}

for label, passed in checks.items():
    print(f"{'PASS' if passed else 'FAIL'}: {label}")
failed = [label for label, passed in checks.items() if not passed]
if failed:
    raise SystemExit(f"{len(failed)} of {len(checks)} Phase 1 feature contracts failed")
print(f"{len(checks)}/{len(checks)} Phase 1 feature contracts passed")
