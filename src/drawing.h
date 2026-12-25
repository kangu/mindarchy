#pragma once
#include "calendar.h"
#include "theme.h"
#include <QPainter>
#include <QPolygonF>
namespace MapDrawing {
// Shared vector strokes for GPU, software canvas and document previews.
struct BranchStroke {
    QPolygonF path;
    QColor color;
    qreal startWidth = 1, endWidth = 1;
};
QStringList branchStyles();
bool artisticBranch(const QString &style);
// Connections that attach at visible points beside each node instead of growing out of it.
bool dockedBranch(const QString &style);
// `reach` is how many levels sit below the start of the limb. `endReach` is the same
// measure at the far end. Leaves stay at a minimum; extra levels thicken only the parents.
QVector<BranchStroke> branchGeometry(QPointF a, QPointF b, const QString &style,
    bool vertical, QColor tint, QColor background, qreal width, int reach, quint32 seed,
    qreal detail = 1, int endReach = -1);
// Docked connections leave a launch point beside the parent and arrive at a body beside the
// child. `compact` routes them down the parent's spine and into the side of the child.
// The body grows with `endReach`: a leaf is a moon, a topic with details is a planet.
QVector<BranchStroke> dockedGeometry(QPointF a, QPointF b, const QString &style,
    bool vertical, bool compact, QColor tint, QColor background, qreal width, int endReach,
    quint32 seed, qreal detail = 1);
QVector<BranchStroke> trunkGeometry(QPointF a, QPointF b, const QString &style,
    QColor tint, QColor background, qreal width, int reach, quint32 seed, qreal detail = 1);
// Slide a connector endpoint onto an underline trunk so the two limbs overlap.
QPointF seatOnTrunk(QPointF point, QRectF node, bool perpendicular);
QVector<QPointF> branchTriangles(const BranchStroke &stroke);
void paintBranches(QPainter &painter, const QVector<BranchStroke> &strokes);

QPolygonF taskCheckPath(QRectF box, bool compact = false);
void paintTask(QPainter &painter, QRectF box, QColor frame, bool checked, qreal progress = -1, const TaskAppearance &task = Themes::taskAppearance({},Qt::white));
QPolygonF taskProgressArc(QRectF box, qreal progress);
QPolygonF edgePath(QPointF a, QPointF b, bool angular, bool vertical, qreal detail = 1);
QPolygonF shapePolygon(QRectF rect, NodeShape shape, qreal radius, qreal detail = 1);
QVector<QPointF> strokeTriangles(const QPolygonF &path, qreal width);
void paintCalendar(QPainter &painter, const CalendarData &data, const NodeAppearance &style, const QString &text = {});
}
