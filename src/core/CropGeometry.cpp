#include "CropGeometry.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {

constexpr double Tolerance = 1e-9;
constexpr double SmallestSide = 16;

QRectF centered(const QPointF &center, const QSizeF &size)
{
    return {center.x() - size.width() / 2, center.y() - size.height() / 2, size.width(), size.height()};
}

} // namespace

CropGeometry::CropGeometry(const QSizeF &picture)
    : m_picture(picture), m_rect(centered({}, picture)), m_wanted(m_rect)
{
}

bool CropGeometry::isFull() const
{
    return m_angle == 0 && std::abs(m_rect.width() - m_picture.width()) < 0.5
        && std::abs(m_rect.height() - m_picture.height()) < 0.5;
}

bool CropGeometry::contains(const QRectF &rect) const
{
    const double radians = m_angle * std::numbers::pi / 180;
    const double c = std::cos(radians), s = std::sin(radians);
    const double halfWidth = m_picture.width() / 2 + Tolerance * m_picture.width();
    const double halfHeight = m_picture.height() / 2 + Tolerance * m_picture.height();
    for (const QPointF &corner : {rect.topLeft(), rect.topRight(), rect.bottomLeft(), rect.bottomRight()}) {
        if (std::abs(corner.x() * c + corner.y() * s) > halfWidth
            || std::abs(-corner.x() * s + corner.y() * c) > halfHeight)
            return false;
    }
    return true;
}

// The set of valid frames is convex, so bisection between a valid and a wanted frame finds the limit.
QRectF CropGeometry::furthest(const QRectF &from, const QRectF &to) const
{
    if (contains(to))
        return to;
    const auto between = [&](double t) {
        return QRectF(QPointF(from.left() + (to.left() - from.left()) * t, from.top() + (to.top() - from.top()) * t),
                      QPointF(from.right() + (to.right() - from.right()) * t,
                              from.bottom() + (to.bottom() - from.bottom()) * t));
    };
    double low = 0, high = 1;
    for (int i = 0; i < 40; ++i) {
        const double middle = (low + high) / 2;
        (contains(between(middle)) ? low : high) = middle;
    }
    return between(low);
}

QRectF CropGeometry::shrunkToFit(const QRectF &rect) const
{
    if (contains(rect))
        return rect;
    // Tilting may push even the centre of a corner crop outside; pull it in towards the middle first.
    QPointF center = rect.center();
    if (!contains(centered(center, {0, 0})))
        center = furthest(centered({}, {0, 0}), centered(center, {0, 0})).center() * 0.98;
    return furthest(centered(center, {0, 0}), centered(center, rect.size()));
}

void CropGeometry::commit(const QRectF &rect)
{
    m_rect = rect;
    m_wanted = rect;
}

void CropGeometry::setAngle(double degrees)
{
    m_angle = std::clamp(degrees, -45.0, 45.0);
    m_rect = shrunkToFit(m_wanted);
}

void CropGeometry::setAspect(double aspect)
{
    m_aspect = std::max(0.0, aspect);
    if (m_aspect == 0)
        return;
    const double height = std::max(m_picture.width() / m_aspect, m_picture.height());
    const QSizeF size(height * m_aspect, height);
    QRectF fitted = furthest(centered(m_rect.center(), {0, 0}), centered(m_rect.center(), size));
    // An off-centre frame could be left tiny; the middle of the picture always has room.
    const QRectF middle = furthest(centered({}, {0, 0}), centered({}, size));
    if (fitted.width() < middle.width() * 0.5)
        fitted = middle;
    commit(fitted);
}

void CropGeometry::move(double dx, double dy)
{
    QRectF rect = m_rect;
    rect = furthest(rect, rect.translated(dx, 0));
    rect = furthest(rect, rect.translated(0, dy));
    commit(rect);
}

void CropGeometry::resize(int edges, double dx, double dy)
{
    const double minimum = std::min({SmallestSide, m_rect.width(), m_rect.height()});
    if (m_aspect == 0) {
        QRectF rect = m_rect;
        QRectF wanted = rect;
        if (edges & Left)
            wanted.setLeft(std::min(rect.left() + dx, rect.right() - minimum));
        if (edges & Right)
            wanted.setRight(std::max(rect.right() + dx, rect.left() + minimum));
        rect = furthest(rect, wanted);
        wanted = rect;
        if (edges & Top)
            wanted.setTop(std::min(rect.top() + dy, rect.bottom() - minimum));
        if (edges & Bottom)
            wanted.setBottom(std::max(rect.bottom() + dy, rect.top() + minimum));
        commit(furthest(rect, wanted));
        return;
    }

    // Locked proportions: the opposite corner (or edge centre) stays where it is.
    const double growX = edges & Left ? -dx : edges & Right ? dx : 0;
    const double growY = edges & Top ? -dy : edges & Bottom ? dy : 0;
    const bool byWidth = edges & (Left | Right)
        && (!(edges & (Top | Bottom)) || std::abs(growX) >= std::abs(growY * m_aspect));
    double width = m_rect.width() + (byWidth ? growX : growY * m_aspect);
    width = std::max({width, minimum, minimum * m_aspect});
    const double height = width / m_aspect;

    const double left = edges & Left ? m_rect.right() - width
        : edges & Right              ? m_rect.left()
                                     : m_rect.center().x() - width / 2;
    const double top = edges & Top ? m_rect.bottom() - height
        : edges & Bottom           ? m_rect.top()
                                   : m_rect.center().y() - height / 2;
    commit(furthest(m_rect, {left, top, width, height}));
}

void CropGeometry::rotateClockwise()
{
    const auto turned = [](const QRectF &r) { return QRectF(-r.bottom(), r.left(), r.height(), r.width()); };
    m_picture.transpose();
    m_rect = turned(m_rect);
    m_wanted = turned(m_wanted);
    if (m_aspect > 0)
        m_aspect = 1 / m_aspect;
}

void CropGeometry::flipHorizontally()
{
    const auto mirrored = [](const QRectF &r) { return QRectF(-r.right(), r.top(), r.width(), r.height()); };
    m_rect = mirrored(m_rect);
    m_wanted = mirrored(m_wanted);
    m_angle = -m_angle;
}

void CropGeometry::flipVertically()
{
    const auto mirrored = [](const QRectF &r) { return QRectF(r.left(), -r.bottom(), r.width(), r.height()); };
    m_rect = mirrored(m_rect);
    m_wanted = mirrored(m_wanted);
    m_angle = -m_angle;
}
