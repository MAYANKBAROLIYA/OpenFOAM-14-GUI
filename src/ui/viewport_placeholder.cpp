#include "ui/viewport_placeholder.h"

#include <QAction>
#include <QBrush>
#include <QColor>
#include <QCoreApplication>
#include <QContextMenuEvent>
#include <QComboBox>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QFont>
#include <QLinearGradient>
#include <QMenu>
#include <QMetaObject>
#include <QPointer>
#include <QRunnable>
#include <QThreadPool>
#include <QThread>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QPolygonF>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

namespace {

QColor patchColor(int index)
{
    static const QList<QColor> palette = {
        QColor(55, 150, 220), QColor(235, 145, 55), QColor(70, 175, 125),
        QColor(190, 105, 205), QColor(215, 90, 95), QColor(80, 175, 190),
        QColor(195, 175, 65), QColor(125, 145, 220)
    };
    return index < 0 ? QColor(95, 150, 188) : palette.at(index % palette.size());
}

bool pointInTriangle(const QPointF& p, const QPointF& a, const QPointF& b, const QPointF& c)
{
    const auto sign = [](const QPointF& p1, const QPointF& p2, const QPointF& p3) {
        return (p1.x() - p3.x()) * (p2.y() - p3.y())
             - (p2.x() - p3.x()) * (p1.y() - p3.y());
    };
    const double d1 = sign(p, a, b);
    const double d2 = sign(p, b, c);
    const double d3 = sign(p, c, a);
    const bool hasNegative = d1 < 0.0 || d2 < 0.0 || d3 < 0.0;
    const bool hasPositive = d1 > 0.0 || d2 > 0.0 || d3 > 0.0;
    return !(hasNegative && hasPositive);
}

} // namespace

// The non-VTK build keeps the Qt painter fallback and does not need a VTK
// renderer state object. This definition completes the common pimpl member.
struct ViewportPlaceholder::VisualizationState {};

ViewportPlaceholder::ViewportPlaceholder(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("viewportPlaceholder"));
    setMinimumSize(420, 300);
    setAutoFillBackground(false);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(QStringLiteral("Interactive 3D CAD geometry and CFD mesh viewport"));
    setAccessibleDescription(QStringLiteral("Interactive 3D viewport. Use the camera selector for Front, Back, Left, Right, Top, Bottom or Isometric views. Left-drag to orbit, middle-drag or Shift-left-drag to pan, mouse wheel to zoom, double-click to fit the scene, click a CAD face to select it, and Shift-click a CAD edge to select it."));

    m_cameraSelector = new QComboBox(this);
    m_cameraSelector->setObjectName(QStringLiteral("geometryViewportCameraSelector"));
    m_cameraSelector->setToolTip(QStringLiteral("Standard camera views (Cartesian X/Y/Z)"));
    m_cameraSelector->setAccessibleName(QStringLiteral("CAD and mesh standard camera views"));
    m_cameraSelector->addItem(QStringLiteral("Isometric"), QStringLiteral("isometric"));
    m_cameraSelector->addItem(QStringLiteral("Front (−Y)"), QStringLiteral("front"));
    m_cameraSelector->addItem(QStringLiteral("Back (+Y)"), QStringLiteral("back"));
    m_cameraSelector->addItem(QStringLiteral("Left (+X)"), QStringLiteral("left"));
    m_cameraSelector->addItem(QStringLiteral("Right (−X)"), QStringLiteral("right"));
    m_cameraSelector->addItem(QStringLiteral("Top (+Z)"), QStringLiteral("top"));
    m_cameraSelector->addItem(QStringLiteral("Bottom (−Z)"), QStringLiteral("bottom"));
    m_cameraSelector->setFixedHeight(25);
    m_cameraSelector->setMinimumWidth(132);
    connect(m_cameraSelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { setStandardView(m_cameraSelector->currentData().toString()); });

    m_meshDisplaySelector = new QComboBox(this);
    m_meshDisplaySelector->setObjectName(QStringLiteral("geometryViewportSceneDisplaySelector"));
    m_meshDisplaySelector->setToolTip(QStringLiteral("Choose CAD only, mesh only, both layers, or hide both. Mesh display is independent of the CFD mesh data."));
    m_meshDisplaySelector->setAccessibleName(QStringLiteral("Geometry and mesh visibility"));
    m_meshDisplaySelector->addItem(QStringLiteral("CAD only"), static_cast<int>(SceneDisplayMode::GeometryOnly));
    m_meshDisplaySelector->addItem(QStringLiteral("Mesh only"), static_cast<int>(SceneDisplayMode::MeshOnly));
    m_meshDisplaySelector->addItem(QStringLiteral("CAD + Mesh"), static_cast<int>(SceneDisplayMode::GeometryAndMesh));
    m_meshDisplaySelector->addItem(QStringLiteral("Hidden"), static_cast<int>(SceneDisplayMode::Hidden));
    m_meshDisplaySelector->setFixedHeight(25);
    m_meshDisplaySelector->setMinimumWidth(125);
    m_meshDisplaySelector->setCurrentIndex(3);
    connect(m_meshDisplaySelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (index < 0) return;
                setSceneDisplayMode(static_cast<SceneDisplayMode>(m_meshDisplaySelector->itemData(index).toInt()));
            });

    m_cadDisplaySelector = new QComboBox(this);
    m_cadDisplaySelector->setObjectName(QStringLiteral("geometryViewportCadDisplaySelector"));
    m_cadDisplaySelector->addItem(QStringLiteral("CAD: Shaded"), static_cast<int>(DisplayStyle::Shaded));
    m_cadDisplaySelector->addItem(QStringLiteral("CAD: Wireframe"), static_cast<int>(DisplayStyle::Wireframe));
    m_cadDisplaySelector->addItem(QStringLiteral("CAD: Shaded + edges"), static_cast<int>(DisplayStyle::ShadedWithEdges));
    m_cadDisplaySelector->setFixedHeight(25);
    m_cadDisplaySelector->setMinimumWidth(145);
    m_cadDisplaySelector->setEnabled(false);
    connect(m_cadDisplaySelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (index >= 0) setDisplayStyle(static_cast<DisplayStyle>(m_cadDisplaySelector->itemData(index).toInt()));
            });

    m_meshRepresentationSelector = new QComboBox(this);
    m_meshRepresentationSelector->setObjectName(QStringLiteral("geometryViewportMeshRepresentationSelector"));
    m_meshRepresentationSelector->addItem(QStringLiteral("Mesh: Shaded + edges"), static_cast<int>(MeshRepresentation::SurfaceWithEdges));
    m_meshRepresentationSelector->addItem(QStringLiteral("Mesh: Wireframe"), static_cast<int>(MeshRepresentation::Wireframe));
    m_meshRepresentationSelector->addItem(QStringLiteral("Mesh: Shaded"), static_cast<int>(MeshRepresentation::Surface));
    m_meshRepresentationSelector->setFixedHeight(25);
    m_meshRepresentationSelector->setMinimumWidth(150);
    m_meshRepresentationSelector->setEnabled(false);
    connect(m_meshRepresentationSelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (index >= 0) setMeshRepresentation(static_cast<MeshRepresentation>(m_meshRepresentationSelector->itemData(index).toInt()));
            });

}

ViewportPlaceholder::~ViewportPlaceholder()
{
    if (m_meshDisplayCancelToken) m_meshDisplayCancelToken->store(true, std::memory_order_relaxed);
}

void ViewportPlaceholder::setDarkTheme(bool enabled)
{
    if (m_darkTheme == enabled) return;
    m_darkTheme = enabled;
    update();
}

void ViewportPlaceholder::setMesh(std::shared_ptr<const cfdworkbench::mesh::MeshData> mesh)
{
    ++m_meshDisplayGeneration;
    if (m_meshDisplayCancelToken) m_meshDisplayCancelToken->store(true, std::memory_order_relaxed);
    m_meshDisplayCancelToken = std::make_shared<std::atomic_bool>(false);
    m_mesh = std::move(mesh);
    m_selectedPatch = -1;
    m_meshDisplayCache.reset();
    m_meshDisplayCacheReady = !hasMesh();
    m_meshPreviewPreparing = false;
    // Show a newly loaded/generated mesh immediately. Keep the CAD model as
    // a separate selectable layer; avoid overlaying coincident hull surfaces
    // by default because it can produce z-fighting.
    const auto initialSceneMode = hasMesh() ? SceneDisplayMode::MeshOnly
        : (hasCadGeometry() ? SceneDisplayMode::GeometryOnly : SceneDisplayMode::Hidden);
    m_needsFit = true;
    m_zoom = 1.0;
    m_pan = {};
    setSceneDisplayMode(initialSceneMode);
    m_needsFit = true;
    updateLayerControls();
    update();
}

void ViewportPlaceholder::prepareMeshDisplayAsync()
{
    if (!hasMesh() || m_meshDisplayCacheReady) return;
    const quint64 generation = m_meshDisplayGeneration;
    if (m_meshDisplayCancelToken) m_meshDisplayCancelToken->store(true, std::memory_order_relaxed);
    m_meshDisplayCancelToken = std::make_shared<std::atomic_bool>(false);
    const auto cancelToken = m_meshDisplayCancelToken;
    const auto sourceMesh = m_mesh;
    auto cache = std::make_shared<MeshDisplayCache>();
    const QPointer<ViewportPlaceholder> guard(this);
    auto* task = QRunnable::create([guard, generation, sourceMesh, cache, cancelToken]() {
        const auto& points = sourceMesh->points;
        bool firstFinitePoint = true;
        for (std::size_t pointIndex = 0; pointIndex < points.size(); ++pointIndex) {
            if ((pointIndex & 8191U) == 0U && cancelToken->load(std::memory_order_relaxed)) return;
            const auto& point = points[pointIndex];
            if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) continue;
            if (firstFinitePoint) {
                cache->bounds = {point.x, point.x, point.y, point.y, point.z, point.z};
                firstFinitePoint = false;
            } else {
                cache->bounds[0] = std::min(cache->bounds[0], point.x);
                cache->bounds[1] = std::max(cache->bounds[1], point.x);
                cache->bounds[2] = std::min(cache->bounds[2], point.y);
                cache->bounds[3] = std::max(cache->bounds[3], point.y);
                cache->bounds[4] = std::min(cache->bounds[4], point.z);
                cache->bounds[5] = std::max(cache->bounds[5], point.z);
            }
        }
        cache->hasBounds = !firstFinitePoint && std::all_of(cache->bounds.begin(), cache->bounds.end(),
            [](double value) { return std::isfinite(value); });
        if (cancelToken->load(std::memory_order_relaxed) || !guard) return;
        QMetaObject::invokeMethod(guard.data(), [guard, generation, cache]() {
            if (!guard || guard->m_meshDisplayGeneration != generation) return;
            guard->m_meshDisplayCache = cache;
            guard->m_meshDisplayCacheReady = true;
            guard->m_needsFit = true;
            if (guard->m_meshDisplayMode == MeshDisplayMode::SurfacePreview)
                guard->prepareMeshPreviewAsync();
            guard->update();
        }, Qt::QueuedConnection);
    });
    QThreadPool::globalInstance()->start(task, QThread::LowPriority);
}

void ViewportPlaceholder::prepareMeshPreviewAsync()
{
    if (!hasMesh() || !m_meshDisplayCacheReady || !m_meshDisplayCache
        || m_meshDisplayCache->previewReady || m_meshPreviewPreparing) return;

    m_meshPreviewPreparing = true;
    const quint64 generation = m_meshDisplayGeneration;
    if (m_meshDisplayCancelToken) m_meshDisplayCancelToken->store(true, std::memory_order_relaxed);
    m_meshDisplayCancelToken = std::make_shared<std::atomic_bool>(false);
    const auto cancelToken = m_meshDisplayCancelToken;
    const auto sourceMesh = m_mesh;
    auto cache = std::make_shared<MeshDisplayCache>(*m_meshDisplayCache);
    const QPointer<ViewportPlaceholder> guard(this);
    auto* task = QRunnable::create([guard, generation, sourceMesh, cache, cancelToken]() {
        constexpr std::size_t maxPreviewFaces = 12000;
        // Count only exterior faces. Interior volume faces are not rendered.
        for (std::size_t index = 0; index < sourceMesh->faces.size(); ++index) {
            if ((index & 65535U) == 0U && cancelToken->load(std::memory_order_relaxed)) return;
            const auto& face = sourceMesh->faces[index];
            if (face.neighbour < 0 && face.point_indices.size() >= 3) ++cache->totalBoundaryFaces;
        }
        const std::size_t stride = std::max<std::size_t>(1,
            (cache->totalBoundaryFaces + maxPreviewFaces - 1) / maxPreviewFaces);
        cache->boundaryFaceIndices.reserve(std::min(cache->totalBoundaryFaces, maxPreviewFaces));
        std::size_t boundaryOrdinal = 0;
        for (std::size_t index = 0; index < sourceMesh->faces.size(); ++index) {
            if ((index & 65535U) == 0U && cancelToken->load(std::memory_order_relaxed)) return;
            const auto& face = sourceMesh->faces[index];
            if (face.neighbour >= 0 || face.point_indices.size() < 3) continue;
            if ((boundaryOrdinal % stride) == 0 && cache->boundaryFaceIndices.size() < maxPreviewFaces) {
                cache->boundaryFaceIndices.push_back(index);
            }
            ++boundaryOrdinal;
        }
        cache->previewReady = true;
        if (cancelToken->load(std::memory_order_relaxed) || !guard) return;
        QMetaObject::invokeMethod(guard.data(), [guard, generation, cache]() {
            if (!guard || guard->m_meshDisplayGeneration != generation) return;
            guard->m_meshDisplayCache = cache;
            guard->m_meshPreviewPreparing = false;
            guard->update();
        }, Qt::QueuedConnection);
    });
    QThreadPool::globalInstance()->start(task, QThread::LowPriority);
}

void ViewportPlaceholder::setCadGeometry(std::shared_ptr<const cfdworkbench::geometry::CadGeometryModel> geometry)
{
    m_cadGeometry = std::move(geometry);
    m_selectedCadFace = -1;
    m_selectedCadBody = -1;
    m_selectedCadEdge = -1;
    if (hasCadGeometry() && m_cadGeometry->bounds.valid) {
        m_sceneCenter = {(m_cadGeometry->bounds.minimum.x + m_cadGeometry->bounds.maximum.x) * 0.5,
                         (m_cadGeometry->bounds.minimum.y + m_cadGeometry->bounds.maximum.y) * 0.5,
                         (m_cadGeometry->bounds.minimum.z + m_cadGeometry->bounds.maximum.z) * 0.5};
    }
    const auto nextSceneMode = hasMesh() ? SceneDisplayMode::MeshOnly
        : (hasCadGeometry() ? SceneDisplayMode::GeometryOnly : SceneDisplayMode::Hidden);
    m_needsFit = true;
    m_zoom = 1.0;
    m_pan = {};
    setSceneDisplayMode(nextSceneMode);
    m_needsFit = true;
    updateLayerControls();
    update();
}

void ViewportPlaceholder::clearCadGeometry()
{
    m_cadGeometry.reset();
    m_selectedCadFace = -1;
    m_selectedCadBody = -1;
    m_selectedCadEdge = -1;
    const auto nextSceneMode = hasMesh() ? SceneDisplayMode::MeshOnly : SceneDisplayMode::Hidden;
    m_needsFit = true;
    m_zoom = 1.0;
    m_pan = {};
    setSceneDisplayMode(nextSceneMode);
    m_needsFit = true;
    updateLayerControls();
    update();
}

void ViewportPlaceholder::setSelectedPatch(int patchIndex)
{
    m_selectedPatch = patchIndex;
    update();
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
    update();
}

void ViewportPlaceholder::setDisplayStyle(DisplayStyle style)
{
    m_displayStyle = style;
    if (m_cadDisplaySelector != nullptr) {
        const QSignalBlocker blocker(m_cadDisplaySelector);
        const int index = m_cadDisplaySelector->findData(static_cast<int>(style));
        if (index >= 0) m_cadDisplaySelector->setCurrentIndex(index);
    }
    update();
}

void ViewportPlaceholder::setMeshDisplayMode(MeshDisplayMode mode)
{
    if (!hasMesh()) mode = MeshDisplayMode::Hidden;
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
    if (sceneChanged) m_needsFit = true;
    const bool meshVisible = mode == SceneDisplayMode::MeshOnly || mode == SceneDisplayMode::GeometryAndMesh;
    m_meshDisplayMode = meshVisible ? MeshDisplayMode::SurfacePreview : MeshDisplayMode::Hidden;
    if (m_meshDisplaySelector != nullptr) {
        const QSignalBlocker blocker(m_meshDisplaySelector);
        const int index = m_meshDisplaySelector->findData(static_cast<int>(mode));
        if (index >= 0) m_meshDisplaySelector->setCurrentIndex(index);
    }
    if (meshVisible && hasMesh() && !m_meshDisplayCacheReady) {
        prepareMeshDisplayAsync();
    } else if (!meshVisible && hasMesh() && !m_meshDisplayCacheReady) {
        if (m_meshDisplayCancelToken) m_meshDisplayCancelToken->store(true, std::memory_order_relaxed);
    }
    if (!meshVisible && m_meshPreviewPreparing) {
        if (m_meshDisplayCancelToken) m_meshDisplayCancelToken->store(true, std::memory_order_relaxed);
        m_meshPreviewPreparing = false;
    }
    m_needsFit = true;
    updateLayerControls();
    update();
}

ViewportPlaceholder::SceneDisplayMode ViewportPlaceholder::sceneDisplayMode() const noexcept
{
    return m_sceneDisplayMode;
}

void ViewportPlaceholder::setMeshRepresentation(MeshRepresentation representation)
{
    m_meshRepresentation = representation;
    if (m_meshRepresentationSelector != nullptr) {
        const QSignalBlocker blocker(m_meshRepresentationSelector);
        const int index = m_meshRepresentationSelector->findData(static_cast<int>(representation));
        if (index >= 0) m_meshRepresentationSelector->setCurrentIndex(index);
    }
    update();
}

ViewportPlaceholder::MeshRepresentation ViewportPlaceholder::meshRepresentation() const noexcept
{
    return m_meshRepresentation;
}

void ViewportPlaceholder::updateLayerControls()
{
    if (m_meshDisplaySelector != nullptr) {
        const QSignalBlocker blocker(m_meshDisplaySelector);
        const int index = m_meshDisplaySelector->findData(static_cast<int>(m_sceneDisplayMode));
        if (index >= 0) m_meshDisplaySelector->setCurrentIndex(index);
    }
    if (m_cadDisplaySelector != nullptr) m_cadDisplaySelector->setEnabled(hasCadGeometry());
    if (m_meshRepresentationSelector != nullptr) m_meshRepresentationSelector->setEnabled(hasMesh());
}

void ViewportPlaceholder::applyLayerVisibility()
{
    update();
}

bool ViewportPlaceholder::hasMesh() const noexcept
{
    return m_mesh && !m_mesh->points.empty();
}

bool ViewportPlaceholder::hasCadGeometry() const noexcept
{
    return m_cadGeometry && !m_cadGeometry->empty();
}

ViewportPlaceholder::ProjectedPoint ViewportPlaceholder::project(
    const cfdworkbench::geometry::CadPoint& point, const QPointF& viewCenter, double scale) const
{
    const double x = point.x - m_sceneCenter.x;
    const double y = point.y - m_sceneCenter.y;
    const double z = point.z - m_sceneCenter.z;
    const double cy = std::cos(m_yaw), sy = std::sin(m_yaw);
    const double cp = std::cos(m_pitch), sp = std::sin(m_pitch);
    const double rotatedX = cy * x - sy * y;
    const double rotatedY = sy * x + cy * y;
    const double screenY = cp * rotatedY - sp * z;
    const double depth = sp * rotatedY + cp * z;
    return {{viewCenter.x() + rotatedX * scale * m_zoom + m_pan.x(),
             viewCenter.y() - screenY * scale * m_zoom + m_pan.y()}, depth};
}

ViewportPlaceholder::ProjectedPoint ViewportPlaceholder::project(
    const cfdworkbench::mesh::Point3D& point, const QPointF& viewCenter, double scale) const
{
    return project(cfdworkbench::geometry::CadPoint{point.x, point.y, point.z}, viewCenter, scale);
}

void ViewportPlaceholder::fitView()
{
    setStandardView(QStringLiteral("isometric"));
}

void ViewportPlaceholder::setStandardView(const QString& preset)
{
    constexpr double pi = 3.14159265358979323846;
    const QString key = preset.trimmed().toLower();
    if (key == QStringLiteral("front")) { m_yaw = 0.0; m_pitch = pi * 0.5; }
    else if (key == QStringLiteral("back")) { m_yaw = pi; m_pitch = pi * 0.5; }
    else if (key == QStringLiteral("left")) { m_yaw = pi * 0.5; m_pitch = pi * 0.5; }
    else if (key == QStringLiteral("right")) { m_yaw = -pi * 0.5; m_pitch = pi * 0.5; }
    else if (key == QStringLiteral("top")) { m_yaw = 0.0; m_pitch = 0.0; }
    else if (key == QStringLiteral("bottom")) { m_yaw = 0.0; m_pitch = pi; }
    else { m_yaw = -0.72; m_pitch = 0.48; }

    if (m_cameraSelector != nullptr) {
        const QSignalBlocker blocker(m_cameraSelector);
        const int index = m_cameraSelector->findData(key.isEmpty() ? QStringLiteral("isometric") : key);
        m_cameraSelector->setCurrentIndex(index >= 0 ? index : 0);
    }
    m_zoom = 1.0;
    m_pan = {};
    m_needsFit = true;
    update();
}

void ViewportPlaceholder::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    int x = 16;
    const int y = 7;
    const int gap = 6;
    for (QComboBox* selector : {m_meshDisplaySelector, m_cadDisplaySelector, m_meshRepresentationSelector}) {
        if (selector == nullptr) continue;
        selector->move(x, y);
        selector->raise();
        x += selector->width() + gap;
    }
    if (m_cameraSelector != nullptr) {
        m_cameraSelector->move(std::max(x, width() - m_cameraSelector->width() - 18), y);
        m_cameraSelector->raise();
    }
}

void ViewportPlaceholder::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const bool dark = m_darkTheme;
    const QColor topColor = dark ? QColor(31, 31, 31) : QColor(246, 249, 252);
    const QColor bottomColor = dark ? QColor(22, 22, 22) : QColor(232, 239, 246);
    const QColor gridColor = dark ? QColor(145, 145, 145, 25) : QColor(91, 119, 145, 30);
    const QColor textColor = dark ? QColor(224, 224, 224) : QColor(60, 78, 96);
    const QColor mutedColor = dark ? QColor(165, 165, 165) : QColor(113, 131, 149);

    QLinearGradient background(0.0, 0.0, 0.0, height());
    background.setColorAt(0.0, topColor);
    background.setColorAt(1.0, bottomColor);
    painter.fillRect(rect(), background);
    painter.setPen(QPen(gridColor, 1.0));
    constexpr int gridSpacing = 32;
    for (int x = 0; x < width(); x += gridSpacing) painter.drawLine(x, 0, x, height());
    for (int y = 0; y < height(); y += gridSpacing) painter.drawLine(0, y, width(), y);

    QFont headingFont = painter.font();
    headingFont.setPointSize(9);
    headingFont.setWeight(QFont::DemiBold);
    painter.setFont(headingFont);
    painter.setPen(mutedColor);
    const bool cadAvailable = hasCadGeometry();
    const bool meshAvailable = hasMesh();
    const bool cad = cadAvailable && (m_sceneDisplayMode == SceneDisplayMode::GeometryOnly
                                      || m_sceneDisplayMode == SceneDisplayMode::GeometryAndMesh);
    const bool mesh = meshAvailable && (m_sceneDisplayMode == SceneDisplayMode::MeshOnly
                                        || m_sceneDisplayMode == SceneDisplayMode::GeometryAndMesh);
    const bool showMesh = mesh && m_meshDisplayMode != MeshDisplayMode::Hidden;
    const QString heading = m_sceneDisplayMode == SceneDisplayMode::Hidden ? QStringLiteral("MODEL SPACE  /  HIDDEN")
        : (m_sceneDisplayMode == SceneDisplayMode::GeometryOnly ? QStringLiteral("GEOMETRY MODEL  /  CAD ONLY")
        : (m_sceneDisplayMode == SceneDisplayMode::MeshOnly ? QStringLiteral("MESH MODEL  /  CFD")
        : QStringLiteral("GEOMETRY MODEL  /  CAD + CFD MESH")));
    painter.drawText(QRect(20, 12, width() - 40, 22), Qt::AlignLeft | Qt::AlignVCenter, heading);
    const QString rightInfo = cad
        ? QStringLiteral("OCCT  ·  %1 bodies  ·  %2 faces").arg(m_cadGeometry->body_count).arg(m_cadGeometry->faces.size())
        : (mesh ? QStringLiteral("%1 patches").arg(m_mesh->boundary_patches.size()) : QStringLiteral("SOURCE UNITS"));
    painter.drawText(QRect(width() - 500, 12, 190, 22), Qt::AlignRight | Qt::AlignVCenter, rightInfo);
    painter.setPen(QPen(gridColor, 1.0));
    painter.drawLine(18, 40, width() - 18, 40);

    const QRectF viewRect(26.0, 48.0, std::max(1, width() - 52), std::max(1, height() - 104));
    const QPointF viewCenter = viewRect.center();

    if (!cad && !mesh) {
        painter.setPen(textColor);
        QFont titleFont = painter.font();
        titleFont.setPointSize(13);
        titleFont.setWeight(QFont::DemiBold);
        painter.setFont(titleFont);
        painter.drawText(QRectF(24, height() * 0.43, width() - 48, 30),
                         Qt::AlignHCenter | Qt::AlignVCenter,
                         QStringLiteral("3D GRAPHICS WORKSPACE"));
        painter.setPen(mutedColor);
        QFont caption = painter.font();
        caption.setPointSize(9);
        caption.setWeight(QFont::Normal);
        painter.setFont(caption);
        painter.drawText(QRectF(24, height() * 0.43 + 36, width() - 48, 52),
                         Qt::AlignHCenter | Qt::AlignTop,
                         (cadAvailable || meshAvailable)
                            ? QStringLiteral("Choose CAD only, Mesh only, CAD + Mesh, or Hidden from the viewport controls.")
                            : QStringLiteral("Import CAD geometry or a CFD mesh, then choose which layer to display."));
        drawOrientationTriad(painter);
        return;
    }

    if (!cad && showMesh && (!m_meshDisplayCacheReady
        || (m_meshDisplayMode == MeshDisplayMode::SurfacePreview
            && (!m_meshDisplayCache || !m_meshDisplayCache->previewReady)))) {
        painter.setPen(textColor);
        painter.drawText(QRectF(28, height() * 0.43, width() - 56, 28),
                         Qt::AlignCenter, QStringLiteral("Preparing lightweight mesh overview in background…"));
        painter.setPen(mutedColor);
        painter.drawText(QRectF(28, height() * 0.43 + 32, width() - 56, 24),
                         Qt::AlignCenter, QStringLiteral("Full mesh data is retained for CFD; viewport display is not being built on the UI thread."));
        drawOrientationTriad(painter);
        return;
    }

    // Fit only the visible display layers. For a CFD mesh use the cached bounds,
    // never scan hundreds of thousands of points on each fit or camera update.
    if (m_needsFit) {
        cfdworkbench::geometry::CadPoint minimum{
            std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
            std::numeric_limits<double>::max()};
        cfdworkbench::geometry::CadPoint maximum{
            std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest(),
            std::numeric_limits<double>::lowest()};
        bool hasScenePoints = false;
        const auto includeWorldPoint = [&](const cfdworkbench::geometry::CadPoint& point) {
            minimum.x = std::min(minimum.x, point.x); maximum.x = std::max(maximum.x, point.x);
            minimum.y = std::min(minimum.y, point.y); maximum.y = std::max(maximum.y, point.y);
            minimum.z = std::min(minimum.z, point.z); maximum.z = std::max(maximum.z, point.z);
            hasScenePoints = true;
        };
        if (cad && m_cadGeometry->bounds.valid) {
            includeWorldPoint(m_cadGeometry->bounds.minimum);
            includeWorldPoint(m_cadGeometry->bounds.maximum);
        }
        if (showMesh && m_meshDisplayCacheReady && m_meshDisplayCache && m_meshDisplayCache->hasBounds) {
            const auto& b = m_meshDisplayCache->bounds;
            includeWorldPoint({b[0], b[2], b[4]});
            includeWorldPoint({b[1], b[3], b[5]});
        }
        if (hasScenePoints) {
            m_sceneCenter = {(minimum.x + maximum.x) * 0.5,
                             (minimum.y + maximum.y) * 0.5,
                             (minimum.z + maximum.z) * 0.5};
            double minX = std::numeric_limits<double>::max();
            double maxX = std::numeric_limits<double>::lowest();
            double minY = std::numeric_limits<double>::max();
            double maxY = std::numeric_limits<double>::lowest();
            const auto includeProjectedPoint = [&](const cfdworkbench::geometry::CadPoint& point) {
                const auto projected = project(point, viewCenter, 1.0);
                minX = std::min(minX, projected.screen.x()); maxX = std::max(maxX, projected.screen.x());
                minY = std::min(minY, projected.screen.y()); maxY = std::max(maxY, projected.screen.y());
            };
            if (cad && m_cadGeometry->bounds.valid) {
                const auto& b = m_cadGeometry->bounds;
                for (const double x : {b.minimum.x, b.maximum.x})
                    for (const double y : {b.minimum.y, b.maximum.y})
                        for (const double z : {b.minimum.z, b.maximum.z}) includeProjectedPoint({x, y, z});
            }
            if (showMesh && m_meshDisplayCacheReady && m_meshDisplayCache && m_meshDisplayCache->hasBounds) {
                const auto& b = m_meshDisplayCache->bounds;
                for (const double x : {b[0], b[1]})
                    for (const double y : {b[2], b[3]})
                        for (const double z : {b[4], b[5]}) includeProjectedPoint({x, y, z});
            }
            const double spanX = std::max(1e-9, maxX - minX);
            const double spanY = std::max(1e-9, maxY - minY);
            m_zoom = std::clamp(std::min(viewRect.width() / spanX, viewRect.height() / spanY) * 0.82, 1e-6, 1e6);
            m_pan = {};
        }
        m_needsFit = false;
    }
    const double baseScale = 1.0;

    if (cad && m_displayStyle != DisplayStyle::Wireframe) {
        struct RenderTriangle { QPolygonF polygon; double depth; int faceId; QColor color; };
        std::vector<RenderTriangle> renderTriangles;
        // Bound CPU-side QPainter work for dense CAD tessellations. During an
        // orbit gesture use a coarser deterministic LOD; after release restore
        // a more detailed (still bounded) display representation.
        const std::size_t triangleLimit = m_cameraInteracting ? 6000U : 32000U;
        const std::size_t triangleStride = std::max<std::size_t>(1,
            (m_cadGeometry->triangles.size() + triangleLimit - 1) / triangleLimit);
        renderTriangles.reserve(std::min(triangleLimit,
            (m_cadGeometry->triangles.size() + triangleStride - 1) / triangleStride));
        for (std::size_t triangleIndex = 0; triangleIndex < m_cadGeometry->triangles.size(); triangleIndex += triangleStride) {
            const auto& triangle = m_cadGeometry->triangles[triangleIndex];
            if (triangle.a >= m_cadGeometry->vertices.size()
                || triangle.b >= m_cadGeometry->vertices.size()
                || triangle.c >= m_cadGeometry->vertices.size()) continue;
            const auto& a = m_cadGeometry->vertices[triangle.a];
            const auto& b = m_cadGeometry->vertices[triangle.b];
            const auto& c = m_cadGeometry->vertices[triangle.c];
            const auto pa = project(a, viewCenter, baseScale);
            const auto pb = project(b, viewCenter, baseScale);
            const auto pc = project(c, viewCenter, baseScale);
            QPolygonF polygon; polygon << pa.screen << pb.screen << pc.screen;
            const double ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z;
            const double vx = c.x - a.x, vy = c.y - a.y, vz = c.z - a.z;
            const double nx = uy * vz - uz * vy;
            const double ny = uz * vx - ux * vz;
            const double nz = ux * vy - uy * vx;
            const double normalLength = std::max(1e-16, std::sqrt(nx * nx + ny * ny + nz * nz));
            const double light = 0.34 + 0.66 * std::abs(nz) / normalLength;
            const bool selected = triangle.face_id == m_selectedCadFace
                || (m_selectedCadBody >= 0 && triangle.body_id == m_selectedCadBody);
            QColor color = selected
                ? QColor(255, 171, 55, 255) : QColor(171, 176, 183, 255);
            if (!selected) {
                color.setRed(static_cast<int>(color.red() * light));
                color.setGreen(static_cast<int>(color.green() * light));
                color.setBlue(static_cast<int>(color.blue() * light));
            }
            renderTriangles.push_back({std::move(polygon), (pa.depth + pb.depth + pc.depth) / 3.0,
                                       triangle.face_id, color});
        }
        // Sorting tens or hundreds of thousands of triangles on every camera
        // update costs more than the bounded painter pass; retain depth sorting
        // only for modest CAD tessellations.
        if (renderTriangles.size() <= 10000U) {
            std::stable_sort(renderTriangles.begin(), renderTriangles.end(),
                             [](const RenderTriangle& lhs, const RenderTriangle& rhs) { return lhs.depth < rhs.depth; });
        }
        for (const auto& triangle : renderTriangles) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(triangle.color);
            painter.drawPolygon(triangle.polygon);
        }
    }

    if (cad && (m_displayStyle != DisplayStyle::Shaded || m_selectedCadEdge >= 0)) {
        painter.setBrush(Qt::NoBrush);
        for (const auto& edge : m_cadGeometry->edges) {
            if (edge.points.size() < 2) continue;
            const bool selectedEdge = edge.edge_id >= 0 && edge.edge_id == m_selectedCadEdge;
            if (m_displayStyle == DisplayStyle::Shaded && !selectedEdge) continue;
            QPolygonF polyline;
            for (const auto& point : edge.points) polyline << project(point, viewCenter, baseScale).screen;
            const QColor edgeColor = selectedEdge ? QColor(255, 177, 55)
                : (dark ? QColor(26, 43, 59, 225) : QColor(35, 64, 90, 220));
            painter.setPen(QPen(edgeColor, selectedEdge ? 3.0 : 1.15,
                                Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPolyline(polyline);
        }
        if (m_selectedCadFace >= 0) {
            painter.setPen(QPen(QColor(255, 177, 55), 2.8, Qt::SolidLine, Qt::RoundCap));
            for (const auto& triangle : m_cadGeometry->triangles) {
                if (triangle.face_id != m_selectedCadFace || triangle.a >= m_cadGeometry->vertices.size()
                    || triangle.b >= m_cadGeometry->vertices.size() || triangle.c >= m_cadGeometry->vertices.size()) continue;
                QPolygonF polygon;
                polygon << project(m_cadGeometry->vertices[triangle.a], viewCenter, baseScale).screen
                        << project(m_cadGeometry->vertices[triangle.b], viewCenter, baseScale).screen
                        << project(m_cadGeometry->vertices[triangle.c], viewCenter, baseScale).screen;
                painter.drawPolygon(polygon);
            }
        }
    }

    if (showMesh && m_meshDisplayCacheReady && m_meshDisplayCache && m_meshDisplayCache->hasBounds) {
        const auto& bounds = m_meshDisplayCache->bounds;
        if (m_meshDisplayMode == MeshDisplayMode::BoundingBox) {
            const std::array<cfdworkbench::geometry::CadPoint, 8> corners = {{
                {bounds[0], bounds[2], bounds[4]}, {bounds[1], bounds[2], bounds[4]},
                {bounds[1], bounds[3], bounds[4]}, {bounds[0], bounds[3], bounds[4]},
                {bounds[0], bounds[2], bounds[5]}, {bounds[1], bounds[2], bounds[5]},
                {bounds[1], bounds[3], bounds[5]}, {bounds[0], bounds[3], bounds[5]}
            }};
            constexpr int boxEdges[12][2] = {
                {0, 1}, {1, 2}, {2, 3}, {3, 0},
                {4, 5}, {5, 6}, {6, 7}, {7, 4},
                {0, 4}, {1, 5}, {2, 6}, {3, 7}
            };
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(75, 155, 205, 210), 1.6, Qt::DashLine));
            for (const auto& edge : boxEdges) {
                painter.drawLine(project(corners[static_cast<std::size_t>(edge[0])], viewCenter, baseScale).screen,
                                 project(corners[static_cast<std::size_t>(edge[1])], viewCenter, baseScale).screen);
            }
        } else if (m_meshDisplayMode == MeshDisplayMode::SurfacePreview) {
            // This is intentionally a display-only boundary-surface sample.
            // The authoritative mesh, internal faces, cells and connectivity
            // are never reduced or replaced.
            painter.setPen(Qt::NoPen);
            for (const std::size_t faceIndex : m_meshDisplayCache->boundaryFaceIndices) {
                if (faceIndex >= m_mesh->faces.size()) continue;
                const auto& face = m_mesh->faces[faceIndex];
                QPolygonF polygon;
                bool valid = face.point_indices.size() >= 3;
                for (const std::size_t pointIndex : face.point_indices) {
                    if (pointIndex >= m_mesh->points.size()) { valid = false; break; }
                    polygon << project(m_mesh->points[pointIndex], viewCenter, baseScale).screen;
                }
                if (!valid || polygon.size() < 3) continue;
                const bool overlayWire = cad && mesh;
                const bool wireOnly = overlayWire || m_meshRepresentation == MeshRepresentation::Wireframe;
                const bool showEdges = overlayWire || m_meshRepresentation == MeshRepresentation::SurfaceWithEdges;
                if (m_selectedPatch >= 0 && face.patch_index == m_selectedPatch) {
                    painter.setBrush(wireOnly ? Qt::NoBrush : QBrush(QColor(255, 178, 48, 255)));
                    painter.setPen(QPen(QColor(255, 145, 25), 1.15));
                } else if (wireOnly) {
                    painter.setBrush(Qt::NoBrush);
                    painter.setPen(QPen(dark ? QColor(210, 215, 220) : QColor(45, 54, 63), overlayWire ? 0.75 : 0.9));
                } else {
                    painter.setBrush(QColor(177, 183, 190, 255));
                    painter.setPen(showEdges ? QPen(QColor(47, 54, 62), 0.65) : Qt::NoPen);
                }
                painter.drawPolygon(polygon);
            }
        }
    }

    if (meshAvailable && !mesh && m_sceneDisplayMode == SceneDisplayMode::Hidden) {
        painter.setPen(mutedColor);
        painter.drawText(QRectF(28, height() * 0.43, width() - 56, 28),
                         Qt::AlignCenter, QStringLiteral("CAD and mesh are hidden. Choose a display mode to view either layer."));
    } else if (mesh && m_meshDisplayMode == MeshDisplayMode::SurfacePreview
               && (!m_meshDisplayCache || !m_meshDisplayCache->previewReady)) {
        painter.setPen(mutedColor);
        painter.drawText(QRect(150, height() - 50, std::max(1, width() - 170), 16),
                         Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Preparing display-only mesh preview in background…"));
    }

    // Fixed-size orientation indicator: independent of model origin, fit and zoom.
    drawOrientationTriad(painter);

    painter.setPen(mutedColor);
    QFont hintFont = painter.font(); hintFont.setPointSize(8); painter.setFont(hintFont);
    painter.drawText(QRect(150, height() - 34, std::max(1, width() - 170), 18), Qt::AlignLeft | Qt::AlignVCenter,
                     QStringLiteral("LMB orbit  ·  MMB pan  ·  Shift+LMB edge select  ·  Wheel zoom  ·  Double-click fit"));
    if (cadAvailable) {
        painter.drawText(QRect(150, height() - 17, std::max(1, width() - 170), 16), Qt::AlignLeft | Qt::AlignVCenter,
                         QStringLiteral("CAD: %1 faces  ·  %2 topological edges  ·  %3 triangles  ·  %4 bodies")
                             .arg(m_cadGeometry->faces.size()).arg(m_cadGeometry->edges.size())
                             .arg(m_cadGeometry->triangles.size()).arg(m_cadGeometry->body_count));
    } else if (mesh) {
        painter.drawText(QRect(150, height() - 17, std::max(1, width() - 170), 16), Qt::AlignLeft | Qt::AlignVCenter,
                         QStringLiteral("Mesh: %1 points  ·  %2 cells  ·  %3 faces  ·  %4 patches  ·  display: %5%6")
                             .arg(m_mesh->points.size()).arg(m_mesh->cell_count)
                             .arg(m_mesh->faces.size()).arg(m_mesh->boundary_patches.size())
                             .arg(m_meshDisplayMode == MeshDisplayMode::Hidden ? QStringLiteral("hidden")
                                 : (m_meshDisplayMode == MeshDisplayMode::BoundingBox ? QStringLiteral("outline")
                                                                                     : QStringLiteral("LOD preview")))
                             .arg(m_meshDisplayMode == MeshDisplayMode::SurfacePreview && m_meshDisplayCache
                                  ? QStringLiteral(" (%1 / %2 boundary faces)")
                                      .arg(m_meshDisplayCache->boundaryFaceIndices.size())
                                      .arg(m_meshDisplayCache->totalBoundaryFaces)
                                  : QString()));
    }
}

void ViewportPlaceholder::drawOrientationTriad(QPainter& painter) const
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    // Project world-axis directions through the same camera rotation as the
    // model, but deliberately omit scene translation, pan and zoom. This keeps
    // the triad fixed-size and correctly oriented for every CAD model scale.
    const auto projectDirection = [this](double x, double y, double z) {
        const double cy = std::cos(m_yaw);
        const double sy = std::sin(m_yaw);
        const double cp = std::cos(m_pitch);
        const double sp = std::sin(m_pitch);
        const double rotatedX = cy * x - sy * y;
        const double rotatedY = sy * x + cy * y;
        const double screenY = cp * rotatedY - sp * z;
        return QPointF(rotatedX, -screenY);
    };

    const double axisLength = 54.0;
    const QPointF origin(72.0, height() - 92.0);
    const QPointF xVector = projectDirection(1.0, 0.0, 0.0) * axisLength;
    const QPointF yVector = projectDirection(0.0, 1.0, 0.0) * axisLength;
    const QPointF zVector = projectDirection(0.0, 0.0, 1.0) * axisLength;

    const QColor panel = m_darkTheme ? QColor(18, 22, 28, 205) : QColor(250, 252, 255, 220);
    const QColor outline = m_darkTheme ? QColor(120, 135, 150, 150) : QColor(92, 112, 132, 130);
    painter.setPen(QPen(outline, 1.0));
    painter.setBrush(panel);
    painter.drawEllipse(QRectF(origin.x() - 53.0, origin.y() - 53.0, 106.0, 106.0));

    const auto drawArrow = [&painter, &origin, axisLength](const QPointF& projectedDirection,
                                                              const QColor& color, const QString& label) {
        const double magnitude = std::hypot(projectedDirection.x(), projectedDirection.y());
        if (magnitude < 1.0e-8) {
            // An axis viewed almost end-on has no meaningful screen direction.
            // Show a small coloured point rather than a zero-length arrow.
            painter.setPen(QPen(color, 2.0));
            painter.setBrush(color);
            painter.drawEllipse(origin, 3.0, 3.0);
            return;
        }
        const QPointF direction(projectedDirection.x() / magnitude,
                                projectedDirection.y() / magnitude);
        const QPointF end = origin + direction * axisLength;
        const QPointF normal(-direction.y(), direction.x());
        const QPointF base = end - direction * 9.0;
        QPolygonF head;
        head << end << (base + normal * 4.6) << (base - normal * 4.6);

        painter.setPen(QPen(color, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawLine(origin, base);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPolygon(head);

        QFont axisFont = painter.font();
        axisFont.setPointSize(9);
        axisFont.setBold(true);
        painter.setFont(axisFont);
        painter.setPen(color);
        const QPointF labelPosition = end + direction * 8.0 + QPointF(-5.0, -7.0);
        painter.drawText(QRectF(labelPosition, QSizeF(18.0, 18.0)), Qt::AlignCenter, label);
    };

    drawArrow(xVector, QColor(218, 76, 72), QStringLiteral("X"));
    drawArrow(yVector, QColor(48, 166, 99), QStringLiteral("Y"));
    drawArrow(zVector, QColor(55, 105, 218), QStringLiteral("Z"));
    painter.restore();
}

void ViewportPlaceholder::mousePressEvent(QMouseEvent* event)
{
    m_dragStart = event->pos();
    m_lastMouse = event->pos();
    m_dragButton = event->button();
    m_dragMoved = false;
    if (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton) {
        setCursor(event->button() == Qt::MiddleButton ? Qt::ClosedHandCursor : Qt::OpenHandCursor);
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void ViewportPlaceholder::mouseMoveEvent(QMouseEvent* event)
{
    if (m_dragButton != Qt::NoButton && (event->buttons() & (Qt::LeftButton | Qt::MiddleButton))) {
        const QPoint delta = event->pos() - m_lastMouse;
        if ((event->pos() - m_dragStart).manhattanLength() > 3) m_dragMoved = true;
        m_cameraInteracting = true;
        if (m_dragButton == Qt::MiddleButton || (event->modifiers() & Qt::ShiftModifier)) {
            m_pan += QPointF(delta);
        } else {
            m_yaw += static_cast<double>(delta.x()) * 0.009;
            m_pitch = std::clamp(m_pitch + static_cast<double>(delta.y()) * 0.009, -1.52, 1.52);
        }
        m_lastMouse = event->pos();
        update();
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void ViewportPlaceholder::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_dragButton == Qt::LeftButton && event->button() == Qt::LeftButton && !m_dragMoved
        && (m_sceneDisplayMode == SceneDisplayMode::GeometryOnly || m_sceneDisplayMode == SceneDisplayMode::GeometryAndMesh)) {
        if (event->modifiers() & Qt::ShiftModifier) pickCadEdge(event->pos());
        else pickCadFace(event->pos());
    }
    m_dragButton = Qt::NoButton;
    m_cameraInteracting = false;
    unsetCursor();
    update();
    event->accept();
}

void ViewportPlaceholder::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        fitView();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void ViewportPlaceholder::wheelEvent(QWheelEvent* event)
{
    const double factor = event->angleDelta().y() >= 0 ? 1.15 : (1.0 / 1.15);
    m_zoom = std::clamp(m_zoom * factor, 1e-5, 1e5);
    m_needsFit = false;
    update();
    event->accept();
}

void ViewportPlaceholder::contextMenuEvent(QContextMenuEvent* event)
{
    QMenu menu(this);
    auto* shaded = menu.addAction(QStringLiteral("Shaded"));
    auto* wireframe = menu.addAction(QStringLiteral("Wireframe"));
    auto* shadedEdges = menu.addAction(QStringLiteral("Shaded with edges"));
    shaded->setCheckable(true); wireframe->setCheckable(true); shadedEdges->setCheckable(true);
    shaded->setChecked(m_displayStyle == DisplayStyle::Shaded);
    wireframe->setChecked(m_displayStyle == DisplayStyle::Wireframe);
    shadedEdges->setChecked(m_displayStyle == DisplayStyle::ShadedWithEdges);
    menu.addSeparator();
    auto* fit = menu.addAction(QStringLiteral("Fit view / Isometric"));
    menu.addSeparator();
    auto* front = menu.addAction(QStringLiteral("Front (−Y)"));
    auto* back = menu.addAction(QStringLiteral("Back (+Y)"));
    auto* left = menu.addAction(QStringLiteral("Left (+X)"));
    auto* right = menu.addAction(QStringLiteral("Right (−X)"));
    auto* top = menu.addAction(QStringLiteral("Top (+Z)"));
    auto* bottom = menu.addAction(QStringLiteral("Bottom (−Z)"));
    QAction* selected = menu.exec(event->globalPos());
    if (selected == shaded) setDisplayStyle(DisplayStyle::Shaded);
    else if (selected == wireframe) setDisplayStyle(DisplayStyle::Wireframe);
    else if (selected == shadedEdges) setDisplayStyle(DisplayStyle::ShadedWithEdges);
    else if (selected == fit) fitView();
    else if (selected == front) setStandardView(QStringLiteral("front"));
    else if (selected == back) setStandardView(QStringLiteral("back"));
    else if (selected == left) setStandardView(QStringLiteral("left"));
    else if (selected == right) setStandardView(QStringLiteral("right"));
    else if (selected == top) setStandardView(QStringLiteral("top"));
    else if (selected == bottom) setStandardView(QStringLiteral("bottom"));
}

void ViewportPlaceholder::pickCadFace(const QPoint& position)
{
    if (!hasCadGeometry()) return;
    const QRectF viewRect(26.0, 48.0, std::max(1, width() - 52), std::max(1, height() - 104));
    const QPointF viewCenter = viewRect.center();
    int bestFace = -1;
    double bestDepth = -std::numeric_limits<double>::infinity();
    for (const auto& triangle : m_cadGeometry->triangles) {
        if (triangle.a >= m_cadGeometry->vertices.size()
            || triangle.b >= m_cadGeometry->vertices.size()
            || triangle.c >= m_cadGeometry->vertices.size()) continue;
        const auto a = project(m_cadGeometry->vertices[triangle.a], viewCenter, 1.0);
        const auto b = project(m_cadGeometry->vertices[triangle.b], viewCenter, 1.0);
        const auto c = project(m_cadGeometry->vertices[triangle.c], viewCenter, 1.0);
        if (pointInTriangle(position, a.screen, b.screen, c.screen)) {
            const double depth = (a.depth + b.depth + c.depth) / 3.0;
            if (depth > bestDepth) { bestDepth = depth; bestFace = triangle.face_id; }
        }
    }
    setSelectedCadTopology(bestFace, -1, -1);
    emit cadFaceSelected(bestFace);
}

void ViewportPlaceholder::pickCadEdge(const QPoint& position)
{
    if (!hasCadGeometry()) return;
    const QRectF viewRect(26.0, 48.0, std::max(1, width() - 52), std::max(1, height() - 104));
    const QPointF viewCenter = viewRect.center();
    const QPointF target(position);
    int bestEdge = -1;
    double bestDistance = 6.0;
    double bestDepth = -std::numeric_limits<double>::infinity();
    for (const auto& edge : m_cadGeometry->edges) {
        if (edge.edge_id < 0 || edge.points.size() < 2) continue;
        for (std::size_t index = 1; index < edge.points.size(); ++index) {
            const auto a = project(edge.points[index - 1], viewCenter, 1.0);
            const auto b = project(edge.points[index], viewCenter, 1.0);
            const QPointF segment = b.screen - a.screen;
            const double lengthSquared = segment.x() * segment.x() + segment.y() * segment.y();
            const double t = lengthSquared > 1e-18
                ? std::clamp(((target.x() - a.screen.x()) * segment.x()
                            + (target.y() - a.screen.y()) * segment.y()) / lengthSquared, 0.0, 1.0)
                : 0.0;
            const QPointF closest = a.screen + segment * t;
            const double dx = target.x() - closest.x();
            const double dy = target.y() - closest.y();
            const double distance = std::sqrt(dx * dx + dy * dy);
            const double depth = a.depth * (1.0 - t) + b.depth * t;
            if (distance < bestDistance || (std::abs(distance - bestDistance) < 1e-6 && depth > bestDepth)) {
                bestDistance = distance;
                bestDepth = depth;
                bestEdge = edge.edge_id;
            }
        }
    }
    setSelectedCadTopology(-1, -1, bestEdge);
    emit cadEdgeSelected(bestEdge);
}
