#pragma once

#include "geometry/cad_geometry.h"

#include <QIcon>
#include <QTreeWidget>
#include <QStringList>

class QTreeWidgetItem;

class SimulationTreeWidget final : public QTreeWidget {
public:
    explicit SimulationTreeWidget(QWidget* parent = nullptr);
    void setProjectName(const QString& name);
    void setNodeStatus(const QString& key, const QString& status);
    void setBoundaryPatches(const QStringList& names);
    void setCadGeometryItems(const cfdworkbench::geometry::CadGeometryModel& model);
    void clearCadGeometryItems();
    [[nodiscard]] QTreeWidgetItem* findCadFaceItem(int faceId) const;
    [[nodiscard]] QTreeWidgetItem* findCadEdgeItem(int edgeId) const;

private:
    QTreeWidgetItem* addNode(QTreeWidgetItem* parent,
                             const QString& label,
                             const QString& key,
                             const QIcon& icon = QIcon());
};
