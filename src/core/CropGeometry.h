#pragma once

#include <QPointF>
#include <QRectF>
#include <QSizeF>

// Crop frame over a picture that can be tilted ("straightened") by up to 45°.
//
// The frame lives in a coordinate system centred on the picture whose axes stay parallel to the
// screen; the picture is rotated by angle() around the origin. Units are picture pixels. The frame
// never leaves the picture, so the result has no empty corners.
class CropGeometry
{
public:
    enum Edge { Left = 1, Top = 2, Right = 4, Bottom = 8 };

    CropGeometry() = default;
    explicit CropGeometry(const QSizeF &picture);

    QSizeF pictureSize() const { return m_picture; }
    QRectF rect() const { return m_rect; }
    double angle() const { return m_angle; }
    double aspect() const { return m_aspect; } // 0 when free
    bool isFull() const;

    void setAngle(double degrees);
    void setAspect(double aspect);
    void move(double dx, double dy);
    void resize(int edges, double dx, double dy);

    void rotateClockwise();
    void flipHorizontally();
    void flipVertically();

    bool contains(const QRectF &rect) const;

    bool operator==(const CropGeometry &) const = default;

private:
    QRectF shrunkToFit(const QRectF &rect) const;
    QRectF furthest(const QRectF &from, const QRectF &to) const;
    void commit(const QRectF &rect);

    QSizeF m_picture;
    QRectF m_rect;
    QRectF m_wanted; // what the user chose; m_rect is this, shrunk to fit the current angle
    double m_angle = 0;
    double m_aspect = 0;
};
