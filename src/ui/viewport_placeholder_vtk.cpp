#include "ui/viewport_placeholder.h"

#include <QComboBox>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QRunnable>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QThread>
#include <QThreadPool>
#include <QWheelEvent>
#include <QVBoxLayout>

#include <QVTKOpenGLNativeWidget.h>

#include <vtkActor.h>
#include <vtkAxesActor.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkCellPicker.h>
#include <vtkCommand.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkIntArray.h>
#include <vtkLODActor.h>
#include <vtkMapper.h>
#include <vtkNew.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkPolyDataNormals.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkSmartPointer.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

const char* faceIdArrayName = "cfdwCadFaceId";
const char* bodyIdArrayName = "cfdwCadBodyId";
const char* patchIdArrayName = "cfdwMeshPatchId";
const char* edgeIdArrayName = "cfdwCadEdgeId";

struct CadBuildResult {
    vtkSmartPointer<vtkPolyData> surface;
    vtkSmartPointer<vtkPolyData> edges;
    std::size_t validTriangles = 0;
    std::size_t validEdges = 0;
    QString error;
};

CadBuildResult buildCadDisplay(const cfdworkbench::geometry::CadGeometryModel& geometry,
                               const std::shared_ptr<std::atomic_bool>& cancel)
{
    CadBuildResult result;
    if (geometry.vertices.empty() || geometry.triangles.empty()) {
        result.error = QStringLiteral("The CAD model has no display triangles.");
        return result;
    }

    auto points = vtkSmartPointer<vtkPoints>::New();
    points->SetDataTypeToDouble();
    points->SetNumberOfPoints(static_cast<vtkIdType>(geometry.vertices.size()));
    for (std::size_t i = 0; i < geometry.vertices.size(); ++i) {
        if ((i & 16383U) == 0U && cancel->load(std::memory_order_relaxed)) return result;
        const auto& p = geometry.vertices[i];
        points->SetPoint(static_cast<vtkIdType>(i), p.x, p.y, p.z);
    }

    auto polygons = vtkSmartPointer<vtkCellArray>::New();
    auto faceIds = vtkSmartPointer<vtkIntArray>::New();
    faceIds->SetName(faceIdArrayName);
    auto bodyIds = vtkSmartPointer<vtkIntArray>::New();
    bodyIds->SetName(bodyIdArrayName);
    for (std::size_t i = 0; i < geometry.triangles.size(); ++i) {
        if ((i & 16383U) == 0U && cancel->load(std::memory_order_relaxed)) return result;
        const auto& triangle = geometry.triangles[i];
        if (triangle.a >= geometry.vertices.size() || triangle.b >= geometry.vertices.size()
            || triangle.c >= geometry.vertices.size()) continue;
        const vtkIdType ids[3] = {static_cast<vtkIdType>(triangle.a),
                                  static_cast<vtkIdType>(triangle.b),
                                  static_cast<vtkIdType>(triangle.c)};
        polygons->InsertNextCell(3, ids);
        faceIds->InsertNextValue(triangle.face_id);
        bodyIds->InsertNextValue(triangle.body_id);
        ++result.validTriangles;
    }
    if (result.validTriangles == 0) {
        result.error = QStringLiteral("The CAD model did not contain valid triangle connectivity.");
        return result;
    }

    auto rawSurface = vtkSmartPointer<vtkPolyData>::New();
    rawSurface->SetPoints(points);
    rawSurface->SetPolys(polygons);
    rawSurface->GetCellData()->AddArray(faceIds);
    rawSurface->GetCellData()->AddArray(bodyIds);

    // Compute smooth point normals away from the GUI thread. The final
    // immutable polydata is handed to the renderer only after it is complete.
    auto normals = vtkSmartPointer<vtkPolyDataNormals>::New();
    normals->SetInputData(rawSurface);
    normals->ComputePointNormalsOn();
    normals->ComputeCellNormalsOff();
    normals->ConsistencyOn();
    normals->AutoOrientNormalsOn();
    normals->SplittingOff();
    normals->NonManifoldTraversalOn();
    normals->Update();
    result.surface = vtkSmartPointer<vtkPolyData>::New();
    result.surface->DeepCopy(normals->GetOutput());

    auto edgePoints = vtkSmartPointer<vtkPoints>::New();
    edgePoints->SetDataTypeToDouble();
    auto lines = vtkSmartPointer<vtkCellArray>::New();
    auto edgeIds = vtkSmartPointer<vtkIntArray>::New();
    edgeIds->SetName(edgeIdArrayName);
    for (std::size_t edgeIndex = 0; edgeIndex < geometry.edges.size(); ++edgeIndex) {
        if ((edgeIndex & 4095U) == 0U && cancel->load(std::memory_order_relaxed)) return {};
        const auto& edge = geometry.edges[edgeIndex];
        if (edge.points.size() < 2) continue;
        // vtkCellArray::InsertNextCell(int) accepts an int point count. Guard
        // before narrowing so very large imported edges cannot overflow.
        if (edge.points.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            result.error = QStringLiteral("A CAD edge exceeds VTK's maximum supported points per cell.");
            return result;
        }
        lines->InsertNextCell(static_cast<int>(edge.points.size()));
        for (const auto& p : edge.points) {
            const vtkIdType id = edgePoints->InsertNextPoint(p.x, p.y, p.z);
            lines->InsertCellPoint(id);
        }
        edgeIds->InsertNextValue(edge.edge_id);
        ++result.validEdges;
    }
    result.edges = vtkSmartPointer<vtkPolyData>::New();
    result.edges->SetPoints(edgePoints);
    result.edges->SetLines(lines);
    result.edges->GetCellData()->AddArray(edgeIds);
    return result;
}

struct MeshBuildResult {
    vtkSmartPointer<vtkPolyData> surface;
    std::size_t boundaryFaces = 0;
    std::size_t sourceFaces = 0;
    QString error;
};

std::size_t gmshCornerCount(int type, std::size_t fallback)
{
    switch (type) {
    case 2: case 9: case 20: case 21: case 22: case 23: case 24: case 25: return 3;
    case 3: case 10: case 16: return 4;
    case 4: case 11: return 4;
    case 5: case 12: case 17: return 8;
    case 6: case 13: case 18: return 6;
    case 7: case 14: case 19: return 5;
    default: return fallback;
    }
}

MeshBuildResult buildMeshDisplay(const cfdworkbench::mesh::MeshData& mesh,
                                 const std::shared_ptr<std::atomic_bool>& cancel,
                                 int selectedPatch = -1)
{
    using cfdworkbench::mesh::MeshData;
    MeshBuildResult result;
    if (mesh.points.empty()) {
        result.error = QStringLiteral("The imported mesh contains no points.");
        return result;
    }

    auto points = vtkSmartPointer<vtkPoints>::New();
    points->SetDataTypeToDouble();
    auto polygons = vtkSmartPointer<vtkCellArray>::New();
    auto lines = vtkSmartPointer<vtkCellArray>::New();
    auto patchIds = vtkSmartPointer<vtkIntArray>::New();
    patchIds->SetName(patchIdArrayName);

    // Compact the visible surface to just the points referenced by exterior
    // faces. This avoids uploading millions of interior-only volume nodes to
    // the GPU. The source MeshData is immutable and never modified.
    std::vector<vtkIdType> remap(mesh.points.size(), static_cast<vtkIdType>(-1));
    const auto mappedPoint = [&](std::size_t sourceIndex) -> vtkIdType {
        if (sourceIndex >= mesh.points.size()) return static_cast<vtkIdType>(-1);
        vtkIdType& mapped = remap[sourceIndex];
        if (mapped < 0) {
            const auto& p = mesh.points[sourceIndex];
            mapped = points->InsertNextPoint(p.x, p.y, p.z);
        }
        return mapped;
    };

    std::vector<vtkIdType> ids;
    ids.reserve(8);
    const auto appendPolygon = [&](const std::vector<std::size_t>& sourceIndices, int patchIndex) {
        if (sourceIndices.size() < 3) return false;
        ids.clear();
        if (ids.capacity() < sourceIndices.size()) ids.reserve(sourceIndices.size());
        for (const auto sourceIndex : sourceIndices) {
            const vtkIdType id = mappedPoint(sourceIndex);
            if (id < 0) return false;
            ids.push_back(id);
        }
        polygons->InsertNextCell(static_cast<vtkIdType>(ids.size()), ids.data());
        patchIds->InsertNextValue(patchIndex);
        return true;
    };

    if (mesh.topological_dimension == 3 && !mesh.faces.empty()) {
        result.sourceFaces = mesh.faces.size();
        for (std::size_t index = 0; index < mesh.faces.size(); ++index) {
            if ((index & 32767U) == 0U && cancel->load(std::memory_order_relaxed)) return {};
            const auto& face = mesh.faces[index];
            if (face.neighbour >= 0) continue; // Hide internal volume faces.
            if (selectedPatch >= 0 && face.patch_index != selectedPatch) continue;
            if (appendPolygon(face.point_indices, face.patch_index)) ++result.boundaryFaces;
        }
    } else if (mesh.topological_dimension == 2) {
        result.sourceFaces = mesh.elements.size();
        for (std::size_t index = 0; index < mesh.elements.size(); ++index) {
            if ((index & 32767U) == 0U && cancel->load(std::memory_order_relaxed)) return {};
            const auto& element = mesh.elements[index];
            if (element.dimension != 2) continue;
            const std::size_t corners = gmshCornerCount(element.gmsh_type, element.point_indices.size());
            const std::size_t count = std::min(corners, element.point_indices.size());
            if (count < 3) continue;
            std::vector<std::size_t> face(element.point_indices.begin(),
                                          element.point_indices.begin() + static_cast<std::ptrdiff_t>(count));
            if (appendPolygon(face, -1)) ++result.boundaryFaces;
        }
    } else if (mesh.topological_dimension == 1) {
        for (std::size_t index = 0; index < mesh.elements.size(); ++index) {
            if ((index & 32767U) == 0U && cancel->load(std::memory_order_relaxed)) return {};
            const auto& element = mesh.elements[index];
            if (element.dimension != 1 || element.point_indices.size() < 2) continue;
            const vtkIdType a = mappedPoint(element.point_indices[0]);
            const vtkIdType b = mappedPoint(element.point_indices[1]);
            if (a < 0 || b < 0) continue;
            lines->InsertNextCell(2);
            lines->InsertCellPoint(a);
            lines->InsertCellPoint(b);
            ++result.boundaryFaces;
        }
    } else if (mesh.topological_dimension == 3) {
        // Fallback for source meshes that carry only physical boundary surface
        // elements and have not reconstructed volume faces.
        result.sourceFaces = mesh.elements.size();
        for (std::size_t index = 0; index < mesh.elements.size(); ++index) {
            if ((index & 32767U) == 0U && cancel->load(std::memory_order_relaxed)) return {};
            const auto& element = mesh.elements[index];
            if (element.dimension != 2) continue;
            const std::size_t corners = gmshCornerCount(element.gmsh_type, element.point_indices.size());
            const std::size_t count = std::min(corners, element.point_indices.size());
            if (count < 3) continue;
            std::vector<std::size_t> face(element.point_indices.begin(),
                                          element.point_indices.begin() + static_cast<std::ptrdiff_t>(count));
            if (appendPolygon(face, -1)) ++result.boundaryFaces;
        }
    }

    if (result.boundaryFaces == 0) {
        result.error = QStringLiteral("No exterior surface faces were found in the imported mesh. Check the mesh topology and dimension.");
        return result;
    }
    result.surface = vtkSmartPointer<vtkPolyData>::New();
    result.surface->SetPoints(points);
    if (polygons->GetNumberOfCells() > 0) result.surface->SetPolys(polygons);
    if (lines->GetNumberOfCells() > 0) result.surface->SetLines(lines);
    if (patchIds->GetNumberOfTuples() > 0) result.surface->GetCellData()->AddArray(patchIds);
    return result;
}

vtkSmartPointer<vtkPolyData> buildCadSelection(const cfdworkbench::geometry::CadGeometryModel& geometry,
                                               int faceId, int bodyId)
{
    auto data = vtkSmartPointer<vtkPolyData>::New();
    auto points = vtkSmartPointer<vtkPoints>::New();
    points->SetDataTypeToDouble();
    auto polys = vtkSmartPointer<vtkCellArray>::New();
    std::unordered_map<std::size_t, vtkIdType> remap;
    remap.reserve(2048);
    for (const auto& triangle : geometry.triangles) {
        if (faceId >= 0 && triangle.face_id != faceId) continue;
        if (bodyId >= 0 && triangle.body_id != bodyId) continue;
        const std::array<std::size_t, 3> source = {triangle.a, triangle.b, triangle.c};
        vtkIdType ids[3]{};
        bool valid = true;
        for (std::size_t i = 0; i < source.size(); ++i) {
            if (source[i] >= geometry.vertices.size()) { valid = false; break; }
            auto found = remap.find(source[i]);
            if (found == remap.end()) {
                const auto& p = geometry.vertices[source[i]];
                const vtkIdType id = points->InsertNextPoint(p.x, p.y, p.z);
                found = remap.emplace(source[i], id).first;
            }
            ids[i] = found->second;
        }
        if (valid) polys->InsertNextCell(3, ids);
    }
    data->SetPoints(points);
    data->SetPolys(polys);
    return data;
}

vtkSmartPointer<vtkPolyData> buildCadEdgeSelection(const cfdworkbench::geometry::CadGeometryModel& geometry,
                                                   int edgeId)
{
    auto data = vtkSmartPointer<vtkPolyData>::New();
    auto points = vtkSmartPointer<vtkPoints>::New();
    points->SetDataTypeToDouble();
    auto lines = vtkSmartPointer<vtkCellArray>::New();
    for (const auto& edge : geometry.edges) {
        if (edge.edge_id != edgeId || edge.points.size() < 2) continue;
        // Match vtkCellArray::InsertNextCell(int) without an implicit
        // size_t-to-int conversion or a possible overflow.
        if (edge.points.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return data;
        lines->InsertNextCell(static_cast<int>(edge.points.size()));
        for (const auto& p : edge.points) {
            const vtkIdType id = points->InsertNextPoint(p.x, p.y, p.z);
            lines->InsertCellPoint(id);
        }
        break;
    }
    data->SetPoints(points);
    data->SetLines(lines);
    return data;
}

class GeometryVtkWidget final : public QVTKOpenGLNativeWidget {
public:
    explicit GeometryVtkWidget(QWidget* parent = nullptr) : QVTKOpenGLNativeWidget(parent) {}
    std::function<void(const QPoint&, Qt::KeyboardModifiers)> clickHandler;
    std::function<void()> fitHandler;

protected:
    void mousePressEvent(QMouseEvent* event) override
    {
        m_pressPosition = event->position().toPoint();
        m_pressButton = event->button();
        QVTKOpenGLNativeWidget::mousePressEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        QVTKOpenGLNativeWidget::mouseReleaseEvent(event);
        if (m_pressButton == Qt::LeftButton && event->button() == Qt::LeftButton
            && (event->position().toPoint() - m_pressPosition).manhattanLength() <= 4
            && clickHandler) {
            clickHandler(event->position().toPoint(), event->modifiers());
        }
        m_pressButton = Qt::NoButton;
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        QVTKOpenGLNativeWidget::mouseDoubleClickEvent(event);
        if (fitHandler) fitHandler();
    }

private:
    QPoint m_pressPosition;
    Qt::MouseButton m_pressButton = Qt::NoButton;
};

} // namespace

struct ViewportPlaceholder::VisualizationState {
    GeometryVtkWidget* renderWidget = nullptr;
    QComboBox* sceneSelector = nullptr;
    QComboBox* meshRepresentationSelector = nullptr;
    QComboBox* cadDisplaySelector = nullptr;
    QComboBox* cameraSelector = nullptr;
    QPushButton* fitButton = nullptr;
    QLabel* statusLabel = nullptr;

    vtkSmartPointer<vtkGenericOpenGLRenderWindow> renderWindow;
    vtkSmartPointer<vtkRenderer> renderer;
    vtkSmartPointer<vtkAxesActor> axesActor;
    vtkSmartPointer<vtkOrientationMarkerWidget> orientationWidget;
    vtkSmartPointer<vtkCellPicker> cellPicker;
    vtkSmartPointer<vtkPolyData> cadSurfaceData;
    vtkSmartPointer<vtkPolyData> cadEdgeData;
    vtkSmartPointer<vtkPolyData> meshSurfaceData;
    vtkSmartPointer<vtkLODActor> cadActor;
    vtkSmartPointer<vtkActor> cadEdgeActor;
    vtkSmartPointer<vtkLODActor> meshActor;
    vtkSmartPointer<vtkActor> selectedCadActor;
    vtkSmartPointer<vtkActor> selectedCadEdgeActor;
    vtkSmartPointer<vtkActor> selectedPatchActor;
    vtkSmartPointer<vtkActor> meshOutlineActor;

    std::shared_ptr<std::atomic_bool> cadCancel;
    std::shared_ptr<std::atomic_bool> meshCancel;
    std::shared_ptr<std::atomic_bool> selectionCancel;
    std::shared_ptr<std::atomic_bool> patchCancel;
    quint64 cadGeneration = 0;
    quint64 meshGeneration = 0;
    quint64 selectionGeneration = 0;
    quint64 patchGeneration = 0;
    bool cadBuilding = false;
    bool meshBuilding = false;
    bool cadGraphicsResident = false;
    bool meshGraphicsResident = false;
    bool fitPending = true;
    std::size_t cadTriangleCount = 0;
    std::size_t meshBoundaryFaceCount = 0;

    void setStatus(const QString& message)
    {
        if (statusLabel != nullptr) statusLabel->setText(message);
    }

    void cancelWorkers()
    {
        if (cadCancel) cadCancel->store(true, std::memory_order_relaxed);
        if (meshCancel) meshCancel->store(true, std::memory_order_relaxed);
        if (selectionCancel) selectionCancel->store(true, std::memory_order_relaxed);
        if (patchCancel) patchCancel->store(true, std::memory_order_relaxed);
    }
};

ViewportPlaceholder::ViewportPlaceholder(QWidget* parent)
    : QWidget(parent), m_visualization(std::make_unique<VisualizationState>())
{
    setObjectName(QStringLiteral("viewportPlaceholder"));
    setMinimumSize(520, 360);
    setAutoFillBackground(false);
    setAccessibleName(QStringLiteral("GPU-accelerated CAD geometry and CFD mesh viewport"));
    setAccessibleDescription(QStringLiteral("Display CAD only, mesh only, CAD and mesh together, or hide both. VTK renders solid geometry and the full exterior mesh surface on the GPU. Orbit with the left mouse button, pan with the middle button or Shift-left, zoom with the wheel, and double-click to fit."));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(5, 5, 5, 5);
    root->setSpacing(4);
    auto* controls = new QHBoxLayout;
    controls->setSpacing(6);

    controls->addWidget(new QLabel(QStringLiteral("View:"), this));
    m_visualization->sceneSelector = new QComboBox(this);
    m_visualization->sceneSelector->setObjectName(QStringLiteral("geometryViewportSceneDisplaySelector"));
    m_visualization->sceneSelector->addItem(QStringLiteral("CAD only"), static_cast<int>(SceneDisplayMode::GeometryOnly));
    m_visualization->sceneSelector->addItem(QStringLiteral("Mesh only"), static_cast<int>(SceneDisplayMode::MeshOnly));
    m_visualization->sceneSelector->addItem(QStringLiteral("CAD + Mesh"), static_cast<int>(SceneDisplayMode::GeometryAndMesh));
    m_visualization->sceneSelector->addItem(QStringLiteral("Hidden"), static_cast<int>(SceneDisplayMode::Hidden));
    m_visualization->sceneSelector->setCurrentIndex(3);
    controls->addWidget(m_visualization->sceneSelector);

    controls->addWidget(new QLabel(QStringLiteral("CAD:"), this));
    m_visualization->cadDisplaySelector = new QComboBox(this);
    m_visualization->cadDisplaySelector->setObjectName(QStringLiteral("geometryViewportCadDisplaySelector"));
    m_visualization->cadDisplaySelector->addItem(QStringLiteral("Shaded"), static_cast<int>(DisplayStyle::Shaded));
    m_visualization->cadDisplaySelector->addItem(QStringLiteral("Wireframe"), static_cast<int>(DisplayStyle::Wireframe));
    m_visualization->cadDisplaySelector->addItem(QStringLiteral("Shaded + edges"), static_cast<int>(DisplayStyle::ShadedWithEdges));
    controls->addWidget(m_visualization->cadDisplaySelector);

    controls->addWidget(new QLabel(QStringLiteral("Mesh:"), this));
    m_visualization->meshRepresentationSelector = new QComboBox(this);
    m_visualization->meshRepresentationSelector->setObjectName(QStringLiteral("geometryViewportMeshRepresentationSelector"));
    m_visualization->meshRepresentationSelector->addItem(QStringLiteral("Shaded + edges"), static_cast<int>(MeshRepresentation::SurfaceWithEdges));
    m_visualization->meshRepresentationSelector->addItem(QStringLiteral("Wireframe"), static_cast<int>(MeshRepresentation::Wireframe));
    m_visualization->meshRepresentationSelector->addItem(QStringLiteral("Shaded"), static_cast<int>(MeshRepresentation::Surface));
    controls->addWidget(m_visualization->meshRepresentationSelector);

    m_visualization->cameraSelector = new QComboBox(this);
    m_visualization->cameraSelector->setObjectName(QStringLiteral("geometryViewportCameraSelector"));
    m_visualization->cameraSelector->addItem(QStringLiteral("Isometric"), QStringLiteral("isometric"));
    m_visualization->cameraSelector->addItem(QStringLiteral("Front (−Y)"), QStringLiteral("front"));
    m_visualization->cameraSelector->addItem(QStringLiteral("Back (+Y)"), QStringLiteral("back"));
    m_visualization->cameraSelector->addItem(QStringLiteral("Left (+X)"), QStringLiteral("left"));
    m_visualization->cameraSelector->addItem(QStringLiteral("Right (−X)"), QStringLiteral("right"));
    m_visualization->cameraSelector->addItem(QStringLiteral("Top (+Z)"), QStringLiteral("top"));
    m_visualization->cameraSelector->addItem(QStringLiteral("Bottom (−Z)"), QStringLiteral("bottom"));
    controls->addWidget(m_visualization->cameraSelector);

    m_visualization->fitButton = new QPushButton(QStringLiteral("Fit"), this);
    m_visualization->fitButton->setObjectName(QStringLiteral("geometryViewportFitButton"));
    controls->addWidget(m_visualization->fitButton);
    controls->addStretch(1);
    root->addLayout(controls);

    m_visualization->renderWidget = new GeometryVtkWidget(this);
    m_visualization->renderWidget->setObjectName(QStringLiteral("geometryVtkRenderViewport"));
    m_visualization->renderWindow = vtkSmartPointer<vtkGenericOpenGLRenderWindow>::New();
    m_visualization->renderer = vtkSmartPointer<vtkRenderer>::New();
    m_visualization->renderer->GradientBackgroundOn();
    m_visualization->renderer->SetBackground(0.34, 0.49, 0.70);
    m_visualization->renderer->SetBackground2(0.80, 0.86, 0.94);
    m_visualization->renderer->SetUseDepthPeeling(false);
    m_visualization->renderWindow->SetMultiSamples(0);
    m_visualization->renderWindow->AddRenderer(m_visualization->renderer);
    m_visualization->renderWidget->setRenderWindow(m_visualization->renderWindow);
    m_visualization->renderWidget->setMinimumSize(300, 240);
    root->addWidget(m_visualization->renderWidget, 1);

    m_visualization->statusLabel = new QLabel(QStringLiteral("Import CAD or a Gmsh/OpenFOAM mesh. Large meshes stay hidden until you choose a display mode."), this);
    m_visualization->statusLabel->setObjectName(QStringLiteral("geometryViewportStatus"));
    m_visualization->statusLabel->setProperty("role", "mutedText");
    m_visualization->statusLabel->setWordWrap(true);
    root->addWidget(m_visualization->statusLabel);

    m_visualization->cadActor = vtkSmartPointer<vtkLODActor>::New();
    m_visualization->cadActor->GetProperty()->SetColor(0.70, 0.72, 0.75);
    m_visualization->cadActor->GetProperty()->SetOpacity(1.0);
    m_visualization->cadActor->GetProperty()->SetInterpolationToPhong();
    m_visualization->cadActor->GetProperty()->SetAmbient(0.20);
    m_visualization->cadActor->GetProperty()->SetDiffuse(0.74);
    m_visualization->cadActor->GetProperty()->SetSpecular(0.22);
    m_visualization->cadActor->GetProperty()->SetSpecularPower(32.0);
    m_visualization->cadActor->GetProperty()->SetPointSize(2.0);
    m_visualization->cadActor->GetProperty()->BackfaceCullingOff();
    // A denser point-cloud LOD keeps large CAD tessellations recognisable
    // while the VTK interactor is actively moving the camera.
    m_visualization->cadActor->SetNumberOfCloudPoints(12000);
    m_visualization->cadActor->SetVisibility(false);
    m_visualization->renderer->AddActor(m_visualization->cadActor);

    m_visualization->cadEdgeActor = vtkSmartPointer<vtkActor>::New();
    m_visualization->cadEdgeActor->GetProperty()->SetColor(0.16, 0.20, 0.25);
    m_visualization->cadEdgeActor->GetProperty()->SetLineWidth(1.0);
    m_visualization->cadEdgeActor->GetProperty()->SetLighting(false);
    m_visualization->cadEdgeActor->SetVisibility(false);
    m_visualization->renderer->AddActor(m_visualization->cadEdgeActor);

    // vtkLODActor lets VTK choose a lighter representation while the user is
    // interacting with very large surfaces, without rebuilding input data.
    m_visualization->meshActor = vtkSmartPointer<vtkLODActor>::New();
    m_visualization->meshActor->GetProperty()->SetColor(0.78, 0.80, 0.83);
    m_visualization->meshActor->GetProperty()->SetOpacity(1.0);
    m_visualization->meshActor->GetProperty()->SetEdgeColor(0.12, 0.15, 0.19);
    m_visualization->meshActor->GetProperty()->SetLineWidth(0.8);
    m_visualization->meshActor->GetProperty()->SetAmbient(0.22);
    m_visualization->meshActor->GetProperty()->SetDiffuse(0.72);
    m_visualization->meshActor->GetProperty()->SetSpecular(0.12);
    m_visualization->meshActor->GetProperty()->SetSpecularPower(24.0);
    m_visualization->meshActor->GetProperty()->SetPointSize(2.0);
    // A useful interaction LOD for multi-million-cell boundary surfaces.
    // The full mesh mapper is restored automatically when the camera stops.
    m_visualization->meshActor->SetNumberOfCloudPoints(30000);
    m_visualization->meshActor->SetVisibility(false);
    m_visualization->renderer->AddActor(m_visualization->meshActor);

    m_visualization->selectedCadActor = vtkSmartPointer<vtkActor>::New();
    m_visualization->selectedCadActor->GetProperty()->SetColor(1.0, 0.56, 0.12);
    m_visualization->selectedCadActor->GetProperty()->SetOpacity(0.52);
    m_visualization->selectedCadActor->GetProperty()->SetAmbient(0.65);
    m_visualization->selectedCadActor->GetProperty()->SetDiffuse(0.35);
    m_visualization->selectedCadActor->SetVisibility(false);
    m_visualization->renderer->AddActor(m_visualization->selectedCadActor);

    m_visualization->selectedCadEdgeActor = vtkSmartPointer<vtkActor>::New();
    m_visualization->selectedCadEdgeActor->GetProperty()->SetColor(1.0, 0.52, 0.08);
    m_visualization->selectedCadEdgeActor->GetProperty()->SetLineWidth(3.0);
    m_visualization->selectedCadEdgeActor->GetProperty()->SetLighting(false);
    m_visualization->selectedCadEdgeActor->SetVisibility(false);
    m_visualization->renderer->AddActor(m_visualization->selectedCadEdgeActor);

    m_visualization->selectedPatchActor = vtkSmartPointer<vtkActor>::New();
    m_visualization->selectedPatchActor->GetProperty()->SetColor(1.0, 0.56, 0.10);
    m_visualization->selectedPatchActor->GetProperty()->SetLineWidth(3.0);
    m_visualization->selectedPatchActor->GetProperty()->SetLighting(false);
    m_visualization->selectedPatchActor->SetVisibility(false);
    m_visualization->renderer->AddActor(m_visualization->selectedPatchActor);

    m_visualization->cellPicker = vtkSmartPointer<vtkCellPicker>::New();
    m_visualization->cellPicker->SetTolerance(0.0008);

    m_visualization->axesActor = vtkSmartPointer<vtkAxesActor>::New();
    m_visualization->axesActor->SetTotalLength(1.0, 1.0, 1.0);
    m_visualization->orientationWidget = vtkSmartPointer<vtkOrientationMarkerWidget>::New();
    m_visualization->orientationWidget->SetOrientationMarker(m_visualization->axesActor);
    if (auto* interactor = m_visualization->renderWidget->interactor()) {
        // vtkLODActor uses these targets to choose between full geometry and
        // its cached point-cloud/outline LOD during camera interaction.
        interactor->SetDesiredUpdateRate(24.0);
        interactor->SetStillUpdateRate(0.0001);
        m_visualization->orientationWidget->SetInteractor(interactor);
        m_visualization->orientationWidget->SetViewport(0.0, 0.0, 0.18, 0.18);
        m_visualization->orientationWidget->SetEnabled(1);
        m_visualization->orientationWidget->InteractiveOff();
    }

    m_visualization->renderWidget->clickHandler = [this](const QPoint& point, Qt::KeyboardModifiers modifiers) {
        if (!m_visualization || !m_cadGeometry || !m_visualization->cadActor->GetVisibility()) return;
        if (modifiers.testFlag(Qt::ShiftModifier)) {
            // Edge picking is deliberately performed only on a user click.
            // The per-edge projection scan is never part of normal rendering.
            auto renderer = m_visualization->renderer;
            double bestDistance = 8.0;
            int bestEdge = -1;
            const double px = point.x();
            const double py = static_cast<double>(m_visualization->renderWidget->height() - point.y());
            const auto toDisplay = [renderer](const cfdworkbench::geometry::CadPoint& p) {
                renderer->SetWorldPoint(p.x, p.y, p.z, 1.0);
                renderer->WorldToDisplay();
                const double* display = renderer->GetDisplayPoint();
                return QPointF(display[0], display[1]);
            };
            for (const auto& edge : m_cadGeometry->edges) {
                for (std::size_t i = 1; i < edge.points.size(); ++i) {
                    const QPointF a = toDisplay(edge.points[i - 1]);
                    const QPointF b = toDisplay(edge.points[i]);
                    const QPointF delta = b - a;
                    const double lengthSquared = delta.x() * delta.x() + delta.y() * delta.y();
                    const double t = lengthSquared > 1.0e-16
                        ? std::clamp(((px - a.x()) * delta.x() + (py - a.y()) * delta.y()) / lengthSquared, 0.0, 1.0)
                        : 0.0;
                    const QPointF nearest = a + delta * t;
                    const double distance = std::hypot(nearest.x() - px, nearest.y() - py);
                    if (distance < bestDistance) { bestDistance = distance; bestEdge = edge.edge_id; }
                }
            }
            if (bestEdge >= 0) {
                setSelectedCadEdge(bestEdge);
                emit cadEdgeSelected(bestEdge);
            }
            return;
        }
        const int displayY = m_visualization->renderWidget->height() - point.y() - 1;
        if (m_visualization->cellPicker->Pick(point.x(), displayY, 0.0, m_visualization->renderer)) {
            if (m_visualization->cellPicker->GetActor() != m_visualization->cadActor) return;
            const vtkIdType cellId = m_visualization->cellPicker->GetCellId();
            if (cellId < 0 || m_visualization->cadSurfaceData == nullptr) return;
            auto* faceArray = m_visualization->cadSurfaceData->GetCellData()->GetArray(faceIdArrayName);
            if (faceArray == nullptr || cellId >= faceArray->GetNumberOfTuples()) return;
            const int faceId = static_cast<int>(faceArray->GetTuple1(cellId));
            setSelectedCadFace(faceId);
            emit cadFaceSelected(faceId);
        }
    };
    m_visualization->renderWidget->fitHandler = [this]() { fitView(); };

    connect(m_visualization->sceneSelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (index >= 0) setSceneDisplayMode(static_cast<SceneDisplayMode>(m_visualization->sceneSelector->itemData(index).toInt()));
            });
    connect(m_visualization->cadDisplaySelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (index >= 0) setDisplayStyle(static_cast<DisplayStyle>(m_visualization->cadDisplaySelector->itemData(index).toInt()));
            });
    connect(m_visualization->meshRepresentationSelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (index >= 0) setMeshRepresentation(static_cast<MeshRepresentation>(m_visualization->meshRepresentationSelector->itemData(index).toInt()));
            });
    connect(m_visualization->cameraSelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (index >= 0) setStandardView(m_visualization->cameraSelector->currentData().toString());
            });
    connect(m_visualization->fitButton, &QPushButton::clicked, this, &ViewportPlaceholder::fitView);

    updateLayerControls();
    applyLayerVisibility();
}

ViewportPlaceholder::~ViewportPlaceholder()
{
    if (m_visualization) m_visualization->cancelWorkers();
}

void ViewportPlaceholder::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    // QVTKOpenGLNativeWidget owns geometry and mesh rendering in this build.
}

void ViewportPlaceholder::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
}

void ViewportPlaceholder::mousePressEvent(QMouseEvent* event) { QWidget::mousePressEvent(event); }
void ViewportPlaceholder::mouseMoveEvent(QMouseEvent* event) { QWidget::mouseMoveEvent(event); }
void ViewportPlaceholder::mouseReleaseEvent(QMouseEvent* event) { QWidget::mouseReleaseEvent(event); }
void ViewportPlaceholder::mouseDoubleClickEvent(QMouseEvent* event) { QWidget::mouseDoubleClickEvent(event); }
void ViewportPlaceholder::wheelEvent(QWheelEvent* event) { QWidget::wheelEvent(event); }
void ViewportPlaceholder::contextMenuEvent(QContextMenuEvent* event) { QWidget::contextMenuEvent(event); }

void ViewportPlaceholder::setDarkTheme(bool enabled)
{
    if (m_darkTheme == enabled) return;
    m_darkTheme = enabled;
    if (enabled) {
        m_visualization->renderer->GradientBackgroundOff();
        m_visualization->renderer->SetBackground(0.105, 0.115, 0.13);
    } else {
        m_visualization->renderer->GradientBackgroundOn();
        m_visualization->renderer->SetBackground(0.34, 0.49, 0.70);
        m_visualization->renderer->SetBackground2(0.80, 0.86, 0.94);
    }
    m_visualization->renderWindow->Render();
}

void ViewportPlaceholder::setMesh(std::shared_ptr<const cfdworkbench::mesh::MeshData> mesh)
{
    ++m_visualization->meshGeneration;
    if (m_visualization->meshCancel) m_visualization->meshCancel->store(true, std::memory_order_relaxed);
    m_visualization->meshBuilding = false;
    m_visualization->meshSurfaceData = nullptr;
    if (m_visualization->meshActor != nullptr) {
        m_visualization->meshActor->SetVisibility(false);
        if (m_visualization->meshGraphicsResident) {
            m_visualization->meshActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->meshGraphicsResident = false;
        }
        m_visualization->meshActor->SetMapper(nullptr);
    }
    if (m_visualization->selectedPatchActor != nullptr) {
        m_visualization->selectedPatchActor->SetVisibility(false);
        m_visualization->selectedPatchActor->ReleaseGraphicsResources(m_visualization->renderWindow);
        m_visualization->selectedPatchActor->SetMapper(nullptr);
    }
    m_mesh = std::move(mesh);
    m_visualization->fitPending = true;
    m_selectedPatch = -1;
    // Show the newly generated/imported mesh immediately. Keep CAD available
    // as a separate selectable layer and avoid coincident surface overlays.
    const auto initialSceneMode = hasMesh() ? SceneDisplayMode::MeshOnly
        : (hasCadGeometry() ? SceneDisplayMode::GeometryOnly : SceneDisplayMode::Hidden);
    updateLayerControls();
    applyLayerVisibility();
    setSceneDisplayMode(initialSceneMode);
    if (hasMesh()) {
        m_visualization->setStatus(QStringLiteral("Mesh loaded: %1 points, %2 cells, %3 faces. Preparing its exterior surface on a background worker; CAD remains available from the scene selector.")
            .arg(static_cast<qulonglong>(m_mesh->points.size()))
            .arg(static_cast<qulonglong>(m_mesh->cell_count))
            .arg(static_cast<qulonglong>(m_mesh->faces.size())));
    } else {
        m_visualization->setStatus(hasCadGeometry()
            ? QStringLiteral("CAD geometry remains visible. No CFD mesh is loaded.")
            : QStringLiteral("No CAD geometry or mesh is loaded."));
    }
}

void ViewportPlaceholder::setCadGeometry(std::shared_ptr<const cfdworkbench::geometry::CadGeometryModel> geometry)
{
    ++m_visualization->cadGeneration;
    if (m_visualization->cadCancel) m_visualization->cadCancel->store(true, std::memory_order_relaxed);
    m_visualization->cadBuilding = false;
    m_visualization->cadSurfaceData = nullptr;
    m_visualization->cadEdgeData = nullptr;
    if (m_visualization->cadActor != nullptr) {
        m_visualization->cadActor->SetVisibility(false);
        if (m_visualization->cadGraphicsResident) {
            m_visualization->cadActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->cadEdgeActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->selectedCadActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->selectedCadEdgeActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->cadGraphicsResident = false;
        }
        m_visualization->cadActor->SetMapper(nullptr);
    }
    if (m_visualization->cadEdgeActor != nullptr) {
        m_visualization->cadEdgeActor->SetVisibility(false);
        m_visualization->cadEdgeActor->SetMapper(nullptr);
    }
    if (m_visualization->selectedCadActor != nullptr) {
        m_visualization->selectedCadActor->SetVisibility(false);
        m_visualization->selectedCadActor->SetMapper(nullptr);
    }
    if (m_visualization->selectedCadEdgeActor != nullptr) {
        m_visualization->selectedCadEdgeActor->SetVisibility(false);
        m_visualization->selectedCadEdgeActor->SetMapper(nullptr);
    }
    m_cadGeometry = std::move(geometry);
    m_visualization->fitPending = true;
    m_selectedCadFace = -1;
    m_selectedCadBody = -1;
    m_selectedCadEdge = -1;
    const auto nextSceneMode = hasMesh() ? SceneDisplayMode::MeshOnly
        : (hasCadGeometry() ? SceneDisplayMode::GeometryOnly : SceneDisplayMode::Hidden);
    setSceneDisplayMode(nextSceneMode);
    if (!hasCadGeometry()) return;

    m_visualization->cadBuilding = true;
    m_visualization->cadCancel = std::make_shared<std::atomic_bool>(false);
    const auto cancel = m_visualization->cadCancel;
    const auto sourceGeometry = m_cadGeometry;
    const quint64 generation = m_visualization->cadGeneration;
    const QPointer<ViewportPlaceholder> guard(this);
    m_visualization->setStatus(QStringLiteral("Preparing opaque CAD surface and normals in the background…"));
    auto* task = QRunnable::create([guard, sourceGeometry, cancel, generation]() mutable {
        CadBuildResult result = buildCadDisplay(*sourceGeometry, cancel);
        if (cancel->load(std::memory_order_relaxed) || !guard) return;
        QMetaObject::invokeMethod(guard.data(), [guard, generation, result = std::move(result)]() mutable {
            if (!guard || generation != guard->m_visualization->cadGeneration) return;
            auto* state = guard->m_visualization.get();
            state->cadBuilding = false;
            if (!result.error.isEmpty()) {
                state->setStatus(QStringLiteral("CAD display preparation failed: %1").arg(result.error));
                return;
            }
            state->cadSurfaceData = std::move(result.surface);
            state->cadEdgeData = std::move(result.edges);
            state->cadTriangleCount = result.validTriangles;
            auto cadMapper = vtkSmartPointer<vtkPolyDataMapper>::New();
            cadMapper->SetInputData(state->cadSurfaceData);
            cadMapper->ScalarVisibilityOff();
            state->cadActor->SetMapper(cadMapper);
            state->cadActor->GetProperty()->SetOpacity(1.0);
            auto edgeMapper = vtkSmartPointer<vtkPolyDataMapper>::New();
            edgeMapper->SetInputData(state->cadEdgeData);
            edgeMapper->ScalarVisibilityOff();
            state->cadEdgeActor->SetMapper(edgeMapper);
            state->setStatus(QStringLiteral("CAD ready: %1 triangles, %2 topological edges. Opaque grey CAD is GPU-rendered; the CFD mesh remains a separate layer.")
                .arg(static_cast<qulonglong>(state->cadTriangleCount))
                .arg(static_cast<qulonglong>(guard->m_cadGeometry->edges.size())));
            guard->applyLayerVisibility();
            if (state->fitPending) guard->fitView();
            else state->renderWindow->Render();
        }, Qt::QueuedConnection);
    });
    QThreadPool::globalInstance()->start(task, QThread::LowPriority);
}

void ViewportPlaceholder::clearCadGeometry()
{
    ++m_visualization->cadGeneration;
    if (m_visualization->cadCancel) m_visualization->cadCancel->store(true, std::memory_order_relaxed);
    m_visualization->cadBuilding = false;
    m_visualization->cadSurfaceData = nullptr;
    m_visualization->cadEdgeData = nullptr;
    m_cadGeometry.reset();
    m_visualization->fitPending = true;
    m_selectedCadFace = -1;
    m_selectedCadBody = -1;
    m_selectedCadEdge = -1;
    const auto nextSceneMode = hasMesh() ? SceneDisplayMode::MeshOnly : SceneDisplayMode::Hidden;
    if (m_visualization->cadActor) {
        m_visualization->cadActor->SetVisibility(false);
        if (m_visualization->cadGraphicsResident) {
            m_visualization->cadActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->cadEdgeActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->selectedCadActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->selectedCadEdgeActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->cadGraphicsResident = false;
        }
        m_visualization->cadActor->SetMapper(nullptr);
    }
    if (m_visualization->cadEdgeActor) { m_visualization->cadEdgeActor->SetVisibility(false); m_visualization->cadEdgeActor->SetMapper(nullptr); }
    if (m_visualization->selectedCadActor) { m_visualization->selectedCadActor->SetVisibility(false); m_visualization->selectedCadActor->SetMapper(nullptr); }
    if (m_visualization->selectedCadEdgeActor) { m_visualization->selectedCadEdgeActor->SetVisibility(false); m_visualization->selectedCadEdgeActor->SetMapper(nullptr); }
    setSceneDisplayMode(nextSceneMode);
    m_visualization->setStatus(hasMesh()
        ? QStringLiteral("CAD cleared. The loaded CFD mesh remains visible.")
        : QStringLiteral("No CAD geometry or mesh is loaded."));
}

void ViewportPlaceholder::setSelectedPatch(int patchIndex)
{
    m_selectedPatch = patchIndex;
    ++m_visualization->patchGeneration;
    if (m_visualization->patchCancel) m_visualization->patchCancel->store(true, std::memory_order_relaxed);
    m_visualization->selectedPatchActor->SetVisibility(false);
    if (!hasMesh() || patchIndex < 0) { m_visualization->renderWindow->Render(); return; }
    m_visualization->patchCancel = std::make_shared<std::atomic_bool>(false);
    const auto cancel = m_visualization->patchCancel;
    const auto sourceMesh = m_mesh;
    const quint64 generation = m_visualization->patchGeneration;
    const QPointer<ViewportPlaceholder> guard(this);
    auto* task = QRunnable::create([guard, sourceMesh, patchIndex, cancel, generation]() mutable {
        auto result = buildMeshDisplay(*sourceMesh, cancel, patchIndex);
        if (cancel->load(std::memory_order_relaxed) || !guard) return;
        QMetaObject::invokeMethod(guard.data(), [guard, generation, result = std::move(result)]() mutable {
            if (!guard || generation != guard->m_visualization->patchGeneration) return;
            auto* state = guard->m_visualization.get();
            if (!result.error.isEmpty() || !result.surface || result.surface->GetNumberOfCells() == 0) {
                state->selectedPatchActor->SetVisibility(false);
                state->renderWindow->Render();
                return;
            }
            auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
            mapper->SetInputData(result.surface);
            mapper->ScalarVisibilityOff();
            state->selectedPatchActor->SetMapper(mapper);
            state->selectedPatchActor->SetVisibility(guard->m_sceneDisplayMode == SceneDisplayMode::MeshOnly
                || guard->m_sceneDisplayMode == SceneDisplayMode::GeometryAndMesh);
            state->renderWindow->Render();
        }, Qt::QueuedConnection);
    });
    QThreadPool::globalInstance()->start(task, QThread::LowPriority);
}

void ViewportPlaceholder::setSelectedCadFace(int faceId)
{
    setSelectedCadTopology(faceId, -1, -1);
}

void ViewportPlaceholder::setSelectedCadBody(int bodyId)
{
    setSelectedCadTopology(-1, bodyId, -1);
}

void ViewportPlaceholder::setSelectedCadEdge(int edgeId)
{
    setSelectedCadTopology(-1, -1, edgeId);
}

void ViewportPlaceholder::setSelectedCadTopology(int faceId, int bodyId, int edgeId)
{
    m_selectedCadFace = faceId;
    m_selectedCadBody = bodyId;
    m_selectedCadEdge = edgeId;
    ++m_visualization->selectionGeneration;
    if (m_visualization->selectionCancel) m_visualization->selectionCancel->store(true, std::memory_order_relaxed);
    const quint64 generation = m_visualization->selectionGeneration;
    const auto sourceGeometry = m_cadGeometry;
    if (!sourceGeometry) {
        m_visualization->selectedCadActor->SetVisibility(false);
        m_visualization->selectedCadEdgeActor->SetVisibility(false);
        m_visualization->renderWindow->Render();
        return;
    }
    m_visualization->selectionCancel = std::make_shared<std::atomic_bool>(false);
    const auto cancel = m_visualization->selectionCancel;
    const QPointer<ViewportPlaceholder> guard(this);
    auto* task = QRunnable::create([guard, sourceGeometry, faceId, bodyId, edgeId, cancel, generation]() mutable {
        auto selection = (faceId >= 0 || bodyId >= 0)
            ? buildCadSelection(*sourceGeometry, faceId, bodyId) : vtkSmartPointer<vtkPolyData>::New();
        auto edgeSelection = edgeId >= 0
            ? buildCadEdgeSelection(*sourceGeometry, edgeId) : vtkSmartPointer<vtkPolyData>::New();
        if (cancel->load(std::memory_order_relaxed) || !guard) return;
        QMetaObject::invokeMethod(guard.data(), [guard, generation, edgeId, selection = std::move(selection), edgeSelection = std::move(edgeSelection)]() mutable {
            if (!guard || generation != guard->m_visualization->selectionGeneration) return;
            auto* state = guard->m_visualization.get();
            auto selectionMapper = vtkSmartPointer<vtkPolyDataMapper>::New();
            selectionMapper->SetInputData(selection);
            selectionMapper->ScalarVisibilityOff();
            state->selectedCadActor->SetMapper(selectionMapper);
            state->selectedCadActor->SetVisibility(guard->m_sceneDisplayMode == SceneDisplayMode::GeometryOnly
                || guard->m_sceneDisplayMode == SceneDisplayMode::GeometryAndMesh);
            auto edgeMapper = vtkSmartPointer<vtkPolyDataMapper>::New();
            edgeMapper->SetInputData(edgeSelection);
            edgeMapper->ScalarVisibilityOff();
            state->selectedCadEdgeActor->SetMapper(edgeMapper);
            state->selectedCadEdgeActor->SetVisibility(edgeId >= 0
                && (guard->m_sceneDisplayMode == SceneDisplayMode::GeometryOnly
                    || guard->m_sceneDisplayMode == SceneDisplayMode::GeometryAndMesh));
            state->renderWindow->Render();
        }, Qt::QueuedConnection);
    });
    QThreadPool::globalInstance()->start(task, QThread::LowPriority);
}

void ViewportPlaceholder::setDisplayStyle(DisplayStyle style)
{
    m_displayStyle = style;
    if (m_visualization->cadDisplaySelector != nullptr) {
        const QSignalBlocker blocker(m_visualization->cadDisplaySelector);
        const int index = m_visualization->cadDisplaySelector->findData(static_cast<int>(style));
        if (index >= 0) m_visualization->cadDisplaySelector->setCurrentIndex(index);
    }
    applyLayerVisibility();
}

void ViewportPlaceholder::setMeshDisplayMode(MeshDisplayMode mode)
{
    m_meshDisplayMode = mode;
    if (mode == MeshDisplayMode::Hidden) {
        setSceneDisplayMode(hasCadGeometry() ? SceneDisplayMode::GeometryOnly : SceneDisplayMode::Hidden);
    } else if (mode == MeshDisplayMode::BoundingBox) {
        setSceneDisplayMode(hasCadGeometry() ? SceneDisplayMode::GeometryAndMesh : SceneDisplayMode::MeshOnly);
    } else {
        setSceneDisplayMode(hasCadGeometry() ? SceneDisplayMode::GeometryAndMesh : SceneDisplayMode::MeshOnly);
    }
}

ViewportPlaceholder::MeshDisplayMode ViewportPlaceholder::meshDisplayMode() const noexcept
{
    return m_meshDisplayMode;
}

void ViewportPlaceholder::setSceneDisplayMode(SceneDisplayMode mode)
{
    if (mode == SceneDisplayMode::GeometryOnly && !hasCadGeometry()) mode = SceneDisplayMode::Hidden;
    if (mode == SceneDisplayMode::MeshOnly && !hasMesh()) mode = hasCadGeometry() ? SceneDisplayMode::GeometryOnly : SceneDisplayMode::Hidden;
    if (mode == SceneDisplayMode::GeometryAndMesh) {
        if (!hasCadGeometry() && hasMesh()) mode = SceneDisplayMode::MeshOnly;
        else if (hasCadGeometry() && !hasMesh()) mode = SceneDisplayMode::GeometryOnly;
        else if (!hasCadGeometry() && !hasMesh()) mode = SceneDisplayMode::Hidden;
    }
    const bool sceneChanged = m_sceneDisplayMode != mode;
    m_sceneDisplayMode = mode;
    if (sceneChanged) m_visualization->fitPending = true;
    m_meshDisplayMode = (mode == SceneDisplayMode::MeshOnly || mode == SceneDisplayMode::GeometryAndMesh)
        ? MeshDisplayMode::SurfacePreview : MeshDisplayMode::Hidden;
    if (m_visualization->sceneSelector != nullptr) {
        const QSignalBlocker blocker(m_visualization->sceneSelector);
        const int index = m_visualization->sceneSelector->findData(static_cast<int>(mode));
        if (index >= 0) m_visualization->sceneSelector->setCurrentIndex(index);
    }
    applyLayerVisibility();
    if ((mode == SceneDisplayMode::MeshOnly || mode == SceneDisplayMode::GeometryAndMesh) && hasMesh()) {
        prepareMeshDisplayAsync();
    } else if (hasMesh() && m_visualization->meshBuilding && m_visualization->meshCancel) {
        m_visualization->meshCancel->store(true, std::memory_order_relaxed);
        m_visualization->meshBuilding = false;
        ++m_visualization->meshGeneration;
    }
    if (sceneChanged && m_visualization->fitPending
        && ((m_sceneDisplayMode == SceneDisplayMode::GeometryOnly && m_visualization->cadSurfaceData != nullptr)
            || (m_sceneDisplayMode == SceneDisplayMode::GeometryAndMesh && m_visualization->cadSurfaceData != nullptr
                && m_visualization->meshSurfaceData != nullptr)
            || (m_sceneDisplayMode == SceneDisplayMode::MeshOnly && m_visualization->meshSurfaceData != nullptr))) {
        fitView();
    }
    updateLayerControls();
}

ViewportPlaceholder::SceneDisplayMode ViewportPlaceholder::sceneDisplayMode() const noexcept
{
    return m_sceneDisplayMode;
}

void ViewportPlaceholder::setMeshRepresentation(MeshRepresentation representation)
{
    m_meshRepresentation = representation;
    if (m_visualization->meshRepresentationSelector != nullptr) {
        const QSignalBlocker blocker(m_visualization->meshRepresentationSelector);
        const int index = m_visualization->meshRepresentationSelector->findData(static_cast<int>(representation));
        if (index >= 0) m_visualization->meshRepresentationSelector->setCurrentIndex(index);
    }
    applyLayerVisibility();
}

ViewportPlaceholder::MeshRepresentation ViewportPlaceholder::meshRepresentation() const noexcept
{
    return m_meshRepresentation;
}

bool ViewportPlaceholder::hasMesh() const noexcept
{
    return m_mesh && !m_mesh->points.empty();
}

bool ViewportPlaceholder::hasCadGeometry() const noexcept
{
    return m_cadGeometry && !m_cadGeometry->empty();
}

void ViewportPlaceholder::prepareMeshDisplayAsync()
{
    if (!hasMesh() || m_visualization->meshSurfaceData != nullptr || m_visualization->meshBuilding) return;
    ++m_visualization->meshGeneration;
    const quint64 generation = m_visualization->meshGeneration;
    if (m_visualization->meshCancel) m_visualization->meshCancel->store(true, std::memory_order_relaxed);
    m_visualization->meshCancel = std::make_shared<std::atomic_bool>(false);
    const auto cancel = m_visualization->meshCancel;
    const auto sourceMesh = m_mesh;
    const QPointer<ViewportPlaceholder> guard(this);
    m_visualization->meshBuilding = true;
    m_visualization->setStatus(QStringLiteral("Preparing the full exterior mesh surface in the background. Interior volume faces are skipped; the source CFD mesh is untouched."));
    auto* task = QRunnable::create([guard, sourceMesh, cancel, generation]() mutable {
        MeshBuildResult result = buildMeshDisplay(*sourceMesh, cancel);
        if (cancel->load(std::memory_order_relaxed) || !guard) return;
        QMetaObject::invokeMethod(guard.data(), [guard, generation, result = std::move(result)]() mutable {
            if (!guard || generation != guard->m_visualization->meshGeneration) return;
            auto* state = guard->m_visualization.get();
            state->meshBuilding = false;
            if (!result.error.isEmpty()) {
                state->setStatus(QStringLiteral("Mesh display preparation failed: %1").arg(result.error));
                return;
            }
            state->meshSurfaceData = std::move(result.surface);
            state->meshBoundaryFaceCount = result.boundaryFaces;
            auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
            mapper->SetInputData(state->meshSurfaceData);
            mapper->ScalarVisibilityOff();
            state->meshActor->SetMapper(mapper);
            state->setStatus(QStringLiteral("GPU mesh surface ready: %1 exterior faces from %2 source faces. Camera movement reuses the cached VTK surface; the full volume mesh remains unchanged for OpenFOAM.")
                .arg(static_cast<qulonglong>(state->meshBoundaryFaceCount))
                .arg(static_cast<qulonglong>(result.sourceFaces)));
            guard->applyLayerVisibility();
            if (state->fitPending) guard->fitView();
            else state->renderWindow->Render();
        }, Qt::QueuedConnection);
    });
    QThreadPool::globalInstance()->start(task, QThread::LowPriority);
}

void ViewportPlaceholder::applyLayerVisibility()
{
    const bool showCad = hasCadGeometry()
        && (m_sceneDisplayMode == SceneDisplayMode::GeometryOnly || m_sceneDisplayMode == SceneDisplayMode::GeometryAndMesh)
        && m_visualization->cadSurfaceData != nullptr;
    const bool showMesh = hasMesh()
        && (m_sceneDisplayMode == SceneDisplayMode::MeshOnly || m_sceneDisplayMode == SceneDisplayMode::GeometryAndMesh)
        && m_visualization->meshSurfaceData != nullptr;

    if (m_visualization->cadActor != nullptr) {
        auto* property = m_visualization->cadActor->GetProperty();
        property->SetOpacity(1.0);
        property->SetRepresentation(m_displayStyle == DisplayStyle::Wireframe ? VTK_WIREFRAME : VTK_SURFACE);
        property->EdgeVisibilityOff();
    }
    const bool showCadEdges = showCad && m_displayStyle == DisplayStyle::ShadedWithEdges;
    if (m_visualization->cadEdgeActor != nullptr) m_visualization->cadEdgeActor->SetVisibility(showCadEdges);
    if (m_visualization->selectedCadActor != nullptr) m_visualization->selectedCadActor->SetVisibility(showCad && m_visualization->selectedCadActor->GetMapper() != nullptr);
    if (m_visualization->selectedCadEdgeActor != nullptr) m_visualization->selectedCadEdgeActor->SetVisibility(showCad && m_selectedCadEdge >= 0);

    if (m_visualization->cadActor != nullptr) {
        m_visualization->cadActor->SetVisibility(showCad);
        if (!showCad && m_visualization->cadGraphicsResident) {
            m_visualization->cadActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->cadEdgeActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->selectedCadActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->selectedCadEdgeActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->cadGraphicsResident = false;
        }
    }
    if (m_visualization->meshActor != nullptr) {
        auto* property = m_visualization->meshActor->GetProperty();
        if (m_sceneDisplayMode == SceneDisplayMode::GeometryAndMesh) {
            // In overlay mode only the computational surface edges are drawn
            // over the opaque CAD solid; a second translucent surface is not.
            property->SetRepresentationToWireframe();
            property->EdgeVisibilityOff();
        } else if (m_meshRepresentation == MeshRepresentation::Wireframe) {
            property->SetRepresentationToWireframe();
            property->EdgeVisibilityOff();
        } else if (m_meshRepresentation == MeshRepresentation::Surface) {
            property->SetRepresentationToSurface();
            property->EdgeVisibilityOff();
        } else {
            property->SetRepresentationToSurface();
            property->EdgeVisibilityOn();
        }
        m_visualization->meshActor->SetVisibility(showMesh);
        // Keep the authoritative MeshData and prepared CPU polydata cached,
        // but release VBO/IBO allocations when switching to CAD-only/Hidden.
        if (!showMesh && m_visualization->meshGraphicsResident) {
            m_visualization->meshActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->selectedPatchActor->ReleaseGraphicsResources(m_visualization->renderWindow);
            m_visualization->meshGraphicsResident = false;
        }
    }
    if (m_visualization->selectedPatchActor != nullptr) {
        m_visualization->selectedPatchActor->SetVisibility(showMesh && m_selectedPatch >= 0
            && m_visualization->selectedPatchActor->GetMapper() != nullptr);
    }
    m_visualization->renderWindow->Render();
    if (showCad) m_visualization->cadGraphicsResident = true;
    if (showMesh) m_visualization->meshGraphicsResident = true;
}

void ViewportPlaceholder::updateLayerControls()
{
    if (m_visualization->sceneSelector != nullptr) {
        const QSignalBlocker blocker(m_visualization->sceneSelector);
        const int index = m_visualization->sceneSelector->findData(static_cast<int>(m_sceneDisplayMode));
        if (index >= 0) m_visualization->sceneSelector->setCurrentIndex(index);
    }
    if (m_visualization->cadDisplaySelector != nullptr) m_visualization->cadDisplaySelector->setEnabled(hasCadGeometry());
    if (m_visualization->meshRepresentationSelector != nullptr) m_visualization->meshRepresentationSelector->setEnabled(hasMesh());
}

void ViewportPlaceholder::fitView()
{
    m_visualization->fitPending = true;
    if (m_visualization->renderer == nullptr) return;
    double bounds[6];
    m_visualization->renderer->ComputeVisiblePropBounds(bounds);
    if (bounds[0] > bounds[1]) return;
    m_visualization->renderer->ResetCamera(bounds);
    m_visualization->renderer->ResetCameraClippingRange();
    m_visualization->fitPending = false;
    m_visualization->renderWindow->Render();
}

void ViewportPlaceholder::setStandardView(const QString& preset)
{
    if (m_visualization->renderer == nullptr) return;
    double bounds[6];
    m_visualization->renderer->ComputeVisiblePropBounds(bounds);
    if (bounds[0] > bounds[1]) return;
    const double center[3] = {(bounds[0] + bounds[1]) * 0.5,
                               (bounds[2] + bounds[3]) * 0.5,
                               (bounds[4] + bounds[5]) * 0.5};
    const double span = std::max({bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4], 1.0e-9});
    const double distance = span * 2.8;
    std::array<double, 3> direction = {1.0, -1.0, 1.0};
    std::array<double, 3> viewUp = {0.0, 0.0, 1.0};
    if (preset == QStringLiteral("front")) direction = {0.0, -1.0, 0.0};
    else if (preset == QStringLiteral("back")) direction = {0.0, 1.0, 0.0};
    else if (preset == QStringLiteral("left")) direction = {1.0, 0.0, 0.0};
    else if (preset == QStringLiteral("right")) direction = {-1.0, 0.0, 0.0};
    else if (preset == QStringLiteral("top")) { direction = {0.0, 0.0, 1.0}; viewUp = {0.0, 1.0, 0.0}; }
    else if (preset == QStringLiteral("bottom")) { direction = {0.0, 0.0, -1.0}; viewUp = {0.0, 1.0, 0.0}; }
    const double norm = std::sqrt(direction[0]*direction[0] + direction[1]*direction[1] + direction[2]*direction[2]);
    for (double& component : direction) component /= norm;
    auto* camera = m_visualization->renderer->GetActiveCamera();
    camera->SetFocalPoint(center);
    camera->SetPosition(center[0] + direction[0]*distance, center[1] + direction[1]*distance, center[2] + direction[2]*distance);
    camera->SetViewUp(viewUp.data());
    camera->OrthogonalizeViewUp();
    m_visualization->renderer->ResetCameraClippingRange();
    m_visualization->renderWindow->Render();
}

