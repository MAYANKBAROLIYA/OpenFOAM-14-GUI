#pragma once

#include "geometry/cad_geometry.h"
#include "mesh/mesh_io.h"

#include <QPoint>
#include <QPointF>
#include <QWidget>
#include <QString>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

class QContextMenuEvent;
class QMouseEvent;
class QPaintEvent;
class QPainter;
class QResizeEvent;
class QComboBox;
class QWheelEvent;

class ViewportPlaceholder final : public QWidget {
    Q_OBJECT
public:
    enum class DisplayStyle { Shaded, Wireframe, ShadedWithEdges };
    enum class MeshDisplayMode { Hidden, BoundingBox, SurfacePreview };
    enum class SceneDisplayMode { GeometryOnly, MeshOnly, GeometryAndMesh, Hidden };
    enum class MeshRepresentation { Surface, Wireframe, SurfaceWithEdges };

    explicit ViewportPlaceholder(QWidget* parent = nullptr);
    ~ViewportPlaceholder() override;
    void setDarkTheme(bool enabled);
    void setMesh(std::shared_ptr<const cfdworkbench::mesh::MeshData> mesh);
    void setCadGeometry(std::shared_ptr<const cfdworkbench::geometry::CadGeometryModel> geometry);
    void clearCadGeometry();
    void setSelectedPatch(int patchIndex);
    void setSelectedCadFace(int faceId);
    void setSelectedCadBody(int bodyId);
    void setSelectedCadEdge(int edgeId);
    void setSelectedCadTopology(int faceId, int bodyId, int edgeId);
    void setDisplayStyle(DisplayStyle style);
    void setMeshDisplayMode(MeshDisplayMode mode); // Compatibility alias for scripted/UI callers.
    [[nodiscard]] MeshDisplayMode meshDisplayMode() const noexcept;
    void setSceneDisplayMode(SceneDisplayMode mode);
    [[nodiscard]] SceneDisplayMode sceneDisplayMode() const noexcept;
    void setMeshRepresentation(MeshRepresentation representation);
    [[nodiscard]] MeshRepresentation meshRepresentation() const noexcept;
    void fitView();
    void setStandardView(const QString& preset);
    [[nodiscard]] bool hasMesh() const noexcept;
    [[nodiscard]] bool hasCadGeometry() const noexcept;

signals:
    void cadFaceSelected(int faceId);
    void cadEdgeSelected(int edgeId);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    struct CameraPoint { double x = 0.0; double y = 0.0; double depth = 0.0; };
    struct ProjectedPoint { QPointF screen; double depth = 0.0; };

    [[nodiscard]] ProjectedPoint project(const cfdworkbench::geometry::CadPoint& point,
                                         const QPointF& viewCenter,
                                         double scale) const;
    [[nodiscard]] ProjectedPoint project(const cfdworkbench::mesh::Point3D& point,
                                         const QPointF& viewCenter,
                                         double scale) const;
    void drawOrientationTriad(QPainter& painter) const;
    void prepareMeshPreviewAsync();
    void prepareMeshDisplayAsync();
    void applyLayerVisibility();
    void updateLayerControls();
    void pickCadFace(const QPoint& position);
    void pickCadEdge(const QPoint& position);

    bool m_darkTheme = false;
    struct VisualizationState;
    std::unique_ptr<VisualizationState> m_visualization;
    QComboBox* m_cameraSelector = nullptr;
    QComboBox* m_meshDisplaySelector = nullptr; // Scene layer selector.
    QComboBox* m_meshRepresentationSelector = nullptr;
    QComboBox* m_cadDisplaySelector = nullptr;
    std::shared_ptr<const cfdworkbench::mesh::MeshData> m_mesh;
    std::shared_ptr<const cfdworkbench::geometry::CadGeometryModel> m_cadGeometry;
    int m_selectedPatch = -1;
    int m_selectedCadFace = -1;
    int m_selectedCadBody = -1;
    int m_selectedCadEdge = -1;
    DisplayStyle m_displayStyle = DisplayStyle::Shaded;
    MeshDisplayMode m_meshDisplayMode = MeshDisplayMode::Hidden;
    SceneDisplayMode m_sceneDisplayMode = SceneDisplayMode::Hidden;
    MeshRepresentation m_meshRepresentation = MeshRepresentation::SurfaceWithEdges;
    struct MeshDisplayCache {
        std::array<double, 6> bounds{}; // xmin, xmax, ymin, ymax, zmin, zmax
        bool hasBounds = false;
        std::vector<std::size_t> boundaryFaceIndices;
        std::size_t totalBoundaryFaces = 0;
        bool previewReady = false;
    };
    std::shared_ptr<const MeshDisplayCache> m_meshDisplayCache;
    std::shared_ptr<std::atomic_bool> m_meshDisplayCancelToken;
    quint64 m_meshDisplayGeneration = 0;
    bool m_meshDisplayCacheReady = false;
    bool m_meshPreviewPreparing = false;
    bool m_cameraInteracting = false;
    cfdworkbench::geometry::CadPoint m_sceneCenter;
    double m_yaw = -0.72;
    double m_pitch = 0.48;
    double m_zoom = 1.0;
    QPointF m_pan;
    QPoint m_dragStart;
    QPoint m_lastMouse;
    Qt::MouseButton m_dragButton = Qt::NoButton;
    bool m_dragMoved = false;
    bool m_needsFit = true;
};
