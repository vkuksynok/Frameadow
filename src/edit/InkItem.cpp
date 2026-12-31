#include "InkItem.h"

#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QRandomGenerator>

#include <cmath>

namespace {

constexpr qreal EraserRadius = 8;

// Speckled stipple that gives pencil strokes their grain.
QImage grain(const QColor &color)
{
    QImage texture(96, 96, QImage::Format_ARGB32_Premultiplied);
    QRandomGenerator random(7);
    for (int y = 0; y < texture.height(); ++y) {
        for (int x = 0; x < texture.width(); ++x) {
            QColor speck = color;
            speck.setAlphaF(random.bounded(100) < 28 ? 0.12f : 0.45f + float(random.generateDouble()) * 0.45f);
            texture.setPixelColor(x, y, speck);
        }
    }
    return texture;
}

QPainterPath smoothPath(const QList<QPointF> &points)
{
    QPainterPath path(points.first());
    if (points.size() == 1) {
        path.lineTo(points.first() + QPointF(0.01, 0));
        return path;
    }
    for (qsizetype i = 1; i + 1 < points.size(); ++i)
        path.quadTo(points[i], (points[i] + points[i + 1]) / 2);
    path.lineTo(points.last());
    return path;
}

qreal distanceToSegment(const QPointF &p, const QPointF &a, const QPointF &b)
{
    const QPointF ab = b - a;
    const qreal length = QPointF::dotProduct(ab, ab);
    const qreal t = length > 0 ? qBound(0.0, QPointF::dotProduct(p - a, ab) / length, 1.0) : 0;
    const QPointF nearest = a + ab * t;
    return std::hypot(p.x() - nearest.x(), p.y() - nearest.y());
}

} // namespace

InkItem::InkItem(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::LeftButton);
    setAntialiasing(true);
    connect(this, &InkItem::pictureSizeChanged, this, [this] {
        m_cacheValid = false;
        update();
    });
}

qreal InkItem::pictureScale() const { return m_pictureSize.isEmpty() ? 1 : width() / m_pictureSize.width(); }

void InkItem::paintStroke(QPainter &painter, const InkStroke &stroke)
{
    if (stroke.points.isEmpty())
        return;
    if (stroke.tool == InkStroke::Calligraphy) {
        // A flat nib held at 45°: every segment sweeps a parallelogram.
        const QPointF nib = QPointF(stroke.width, -stroke.width) * 0.42;
        painter.setPen(QPen(stroke.color, stroke.width * 0.16, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(stroke.color);
        const QPainterPath path = smoothPath(stroke.points);
        const int steps = qMax(1, int(path.length() / qMax(1.0, stroke.width * 0.15)));
        QPainterPath sweep;
        sweep.setFillRule(Qt::WindingFill);
        QPointF previous = path.pointAtPercent(0);
        for (int i = 1; i <= steps; ++i) {
            const QPointF point = path.pointAtPercent(qreal(i) / steps);
            QPolygonF quad{previous - nib, previous + nib, point + nib, point - nib, previous - nib};
            // The winding must not depend on the direction, or overlaps would cancel out.
            const QPointF direction = point - previous;
            if (direction.x() * nib.y() - direction.y() * nib.x() > 0)
                std::reverse(quad.begin(), quad.end());
            sweep.addPolygon(quad);
            previous = point;
        }
        painter.drawPath(sweep);
        return;
    }
    const QBrush brush = stroke.tool == InkStroke::Pencil ? QBrush(grain(stroke.color)) : QBrush(stroke.color);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(brush, stroke.width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPath(smoothPath(stroke.points));
}

void InkItem::rebuildCache()
{
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
    m_cache = QImage((size() * dpr).toSize().expandedTo({1, 1}), QImage::Format_ARGB32_Premultiplied);
    m_cache.setDevicePixelRatio(dpr);
    m_cache.fill(Qt::transparent);
    QPainter painter(&m_cache);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(pictureScale(), pictureScale());
    for (const InkStroke &stroke : std::as_const(m_strokes))
        paintStroke(painter, stroke);
    m_cacheValid = true;
}

void InkItem::paint(QPainter *painter)
{
    if (!m_cacheValid)
        rebuildCache();
    painter->drawImage(QPointF(), m_cache);
    if (m_drawing && m_tool != Eraser) {
        painter->setRenderHint(QPainter::Antialiasing);
        painter->scale(pictureScale(), pictureScale());
        paintStroke(*painter, m_current);
    }
}

void InkItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    m_cacheValid = false;
    update();
}

void InkItem::remember()
{
    m_undo << m_strokes;
    m_redo.clear();
}

void InkItem::mousePressEvent(QMouseEvent *event)
{
    m_drawing = true;
    const QPointF position = event->position() / pictureScale();
    if (m_tool == Eraser) {
        m_erased = false;
        m_beforeErase = m_strokes;
        eraseAt(position);
        return;
    }
    m_current = {static_cast<InkStroke::Tool>(m_tool), m_color, m_thickness / pictureScale(), {position}};
    update();
}

void InkItem::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_drawing)
        return;
    const QPointF position = event->position() / pictureScale();
    if (m_tool == Eraser) {
        eraseAt(position);
        return;
    }
    const QPointF moved = (position - m_current.points.last()) * pictureScale();
    if (std::hypot(moved.x(), moved.y()) < 1.5)
        return;
    m_current.points << position;
    update();
}

void InkItem::mouseReleaseEvent(QMouseEvent *) { finishStroke(); }

void InkItem::mouseUngrabEvent() { finishStroke(); }

void InkItem::finishStroke()
{
    if (!m_drawing)
        return;
    m_drawing = false;
    if (m_tool == Eraser) {
        if (m_erased) {
            m_undo << m_beforeErase;
            m_redo.clear();
        }
    } else {
        remember();
        m_strokes << m_current;
        m_cacheValid = false;
    }
    update();
    emit strokesChanged();
}

void InkItem::eraseAt(const QPointF &position)
{
    const qreal radius = EraserRadius / pictureScale();
    const auto removed = m_strokes.removeIf([&](const InkStroke &stroke) {
        if (stroke.points.size() == 1) {
            const QPointF offset = position - stroke.points.first();
            return std::hypot(offset.x(), offset.y()) < radius + stroke.width / 2;
        }
        for (qsizetype i = 1; i < stroke.points.size(); ++i) {
            if (distanceToSegment(position, stroke.points[i - 1], stroke.points[i]) < radius + stroke.width / 2)
                return true;
        }
        return false;
    });
    if (!removed)
        return;
    m_erased = true;
    m_cacheValid = false;
    update();
}

void InkItem::undo()
{
    if (m_undo.isEmpty())
        return;
    m_redo << m_strokes;
    m_strokes = m_undo.takeLast();
    m_cacheValid = false;
    update();
    emit strokesChanged();
}

void InkItem::redo()
{
    if (m_redo.isEmpty())
        return;
    m_undo << m_strokes;
    m_strokes = m_redo.takeLast();
    m_cacheValid = false;
    update();
    emit strokesChanged();
}

void InkItem::clear()
{
    if (m_strokes.isEmpty())
        return;
    remember();
    m_strokes.clear();
    m_cacheValid = false;
    update();
    emit strokesChanged();
}

void InkItem::reset()
{
    m_strokes.clear();
    m_undo.clear();
    m_redo.clear();
    m_drawing = false;
    m_cacheValid = false;
    update();
    emit strokesChanged();
}
