#pragma once

#include "core/ImageDecoder.h"

#include <QBuffer>
#include <QImage>
#include <QMovie>
#include <QQuickItem>
#include <QTimer>
#include <QVariantAnimation>

#include <memory>

// Shows one photo and handles zooming and panning.
//
// Zoom is measured in physical screen pixels per photo pixel, so 1.0 is always "actual size". While
// something moves the photo is drawn from a mipmapped texture; as soon as it rests, a copy resampled
// for exactly this zoom replaces it, which keeps downscaled photos sharp.
class PhotoView : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(QSize imageSize READ imageSize NOTIFY imageSizeChanged)
    Q_PROPERTY(qreal zoom READ zoom NOTIFY zoomChanged)
    Q_PROPERTY(qreal fitZoom READ fitZoom NOTIFY zoomChanged)
    Q_PROPERTY(qreal maxZoom READ maxZoom NOTIFY zoomChanged)
    Q_PROPERTY(bool fitted READ isFitted NOTIFY zoomChanged)
    Q_PROPERTY(bool enlargeSmall MEMBER m_enlargeSmall WRITE setEnlargeSmall NOTIFY enlargeSmallChanged)
    Q_PROPERTY(bool wheelZooms MEMBER m_wheelZooms NOTIFY wheelZoomsChanged)
    Q_PROPERTY(bool playing READ isPlaying WRITE setPlaying NOTIFY playingChanged)
    Q_PROPERTY(bool animated READ isAnimated NOTIFY statusChanged)
    Q_PROPERTY(QRectF paintedRect READ paintedRect NOTIFY zoomChanged)

public:
    enum Status { Null, Loading, Preview, Ready, Error };
    Q_ENUM(Status)

    explicit PhotoView(QQuickItem *parent = nullptr);
    ~PhotoView() override;

    QString source() const { return m_source; }
    void setSource(const QString &path);
    Status status() const { return m_status; }
    QSize imageSize() const { return m_size; }
    qreal zoom() const { return m_zoom; }
    qreal fitZoom() const;
    qreal maxZoom() const;
    bool isFitted() const { return m_fitted; }
    void setEnlargeSmall(bool enlarge);
    bool isPlaying() const { return m_playing; }
    void setPlaying(bool playing);
    bool isAnimated() const { return m_movie != nullptr; }
    QRectF paintedRect() const; // in item coordinates

    Q_INVOKABLE void zoomBy(qreal factor);
    Q_INVOKABLE void zoomAt(qreal factor, const QPointF &position, bool animated = true);
    Q_INVOKABLE void zoomTo(qreal zoom, bool animated = true);
    Q_INVOKABLE void fit(bool animated = true);
    Q_INVOKABLE void toggleActualSize(const QPointF &position);
    Q_INVOKABLE void panBy(qreal dx, qreal dy);
    Q_INVOKABLE void reload();
    // Swaps in the picture turned by 90°·quarterTurns and animates the turn.
    Q_INVOKABLE void showRotated(int quarterTurns);

signals:
    void sourceChanged();
    void statusChanged();
    void imageSizeChanged();
    void zoomChanged();
    void enlargeSmallChanged();
    void wheelZoomsChanged();
    void playingChanged();
    void navigateRequested(int step);
    void clicked();
    void contextMenuRequested(const QPointF &position);
    void activity();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    void releaseResources() override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void wheelEvent(QWheelEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;

private:
    struct Detail
    {
        QImage image;
        QRect source;    // part of the photo it covers
        qreal zoom = 0;
        bool whole = false;
    };

    qreal ratio() const; // device pixels per logical pixel
    bool canPan() const;
    QPointF clamped(const QPointF &offset, qreal zoom) const;
    void apply(qreal zoom, const QPointF &offset);
    qreal aimedZoom() const; // where a running animation ends
    void animateZoom(qreal target, const QPointF &anchor);
    void stopMotion();
    void setImage(const QImage &image, const QSize &size);
    void setStatus(Status status);
    void showDecoded(const DecodedImage &decoded);
    void startMovie();
    void stopMovie();
    void scheduleDetail();
    void requestDetail();
    bool detailMatches() const;
    QRectF visibleSource() const;

    QString m_source;
    Status m_status = Null;
    QImage m_image; // full picture, a preview, or the current animation frame
    QSize m_size;   // full size even while only a preview is shown
    qreal m_zoom = 1;
    QPointF m_offset; // picture centre relative to the item centre, logical pixels
    bool m_fitted = true;
    bool m_enlargeSmall = false;
    bool m_wheelZooms = false;
    bool m_playing = true;

    bool m_textureDirty = false;
    bool m_detailDirty = false;
    Detail m_detail;
    QTimer m_detailTimer;
    quint64 m_detailRequest = 0;

    QVariantAnimation m_zoomAnimation;
    qreal m_startZoom = 1, m_targetZoom = 1;
    QPointF m_startOffset, m_anchor;
    QVariantAnimation m_turnAnimation;
    qreal m_turn = 0; // degrees still to go
    qreal m_turnStartZoom = 1;

    std::unique_ptr<QMovie> m_movie;
    QByteArray m_movieData; // read up front so that the file itself is never locked
    std::unique_ptr<QBuffer> m_movieBuffer;

    QPointF m_pressPosition, m_lastPosition;
    bool m_pressed = false;
    bool m_dragging = false;
    bool m_touch = false;
    QPointF m_velocity; // logical pixels per ms
    quint64 m_lastMoveTime = 0;
    QTimer m_inertiaTimer;
    QTimer m_clickTimer;
    int m_wheelRemainder = 0;
};
