#include "PhotoView.h"
#include "core/ImageLoader.h"

#include <QFile>
#include <QGuiApplication>
#include <QPointer>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGTransformNode>
#include <QStyleHints>
#include <QThreadPool>

#include <algorithm>
#include <cmath>

namespace {

constexpr int MaxTextureSide = 8192; // larger pictures get a reduced texture plus detail patches
constexpr qint64 MaxResampledPixels = 48'000'000;
constexpr qreal ZoomStep = 1.25;
constexpr qreal MaxMagnification = 8;
constexpr int DragThreshold = 4;
constexpr qreal SwipeDistance = 80;

class PhotoNode : public QSGTransformNode
{
public:
    explicit PhotoNode(QQuickWindow *window) : base(window->createImageNode()), detail(window->createImageNode())
    {
        for (QSGImageNode *node : {base, detail}) {
            node->setOwnsTexture(true);
            node->setFlag(QSGNode::OwnedByParent, false);
            node->setFiltering(QSGTexture::Linear);
        }
        base->setMipmapFiltering(QSGTexture::Linear);
    }
    ~PhotoNode() override
    {
        removeAllChildNodes();
        delete base;
        delete detail;
    }
    void show(QSGImageNode *node)
    {
        if (firstChild() == node)
            return;
        removeAllChildNodes();
        if (node)
            appendChildNode(node);
    }

    QSGImageNode *base;
    QSGImageNode *detail;
    QSize baseSize;
};

} // namespace

PhotoView::PhotoView(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setAcceptHoverEvents(true);

    m_detailTimer.setSingleShot(true);
    m_detailTimer.setInterval(70);
    connect(&m_detailTimer, &QTimer::timeout, this, &PhotoView::requestDetail);

    m_zoomAnimation.setStartValue(0.0);
    m_zoomAnimation.setEndValue(1.0);
    m_zoomAnimation.setDuration(180);
    m_zoomAnimation.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_zoomAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        const qreal zoom = m_startZoom * std::pow(m_targetZoom / m_startZoom, value.toReal());
        apply(zoom, m_anchor - (m_anchor - m_startOffset) * (zoom / m_startZoom));
    });

    m_turnAnimation.setEndValue(0.0);
    m_turnAnimation.setDuration(220);
    m_turnAnimation.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_turnAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_turn = value.toReal();
        const qreal start = m_turnAnimation.startValue().toReal();
        const qreal progress = start == 0 ? 1 : 1 - m_turn / start;
        apply(m_turnStartZoom * std::pow(fitZoom() / m_turnStartZoom, progress), {});
    });

    m_inertiaTimer.setInterval(8);
    m_inertiaTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_inertiaTimer, &QTimer::timeout, this, [this] {
        const QPointF before = m_offset;
        apply(m_zoom, m_offset + m_velocity * m_inertiaTimer.interval());
        m_velocity *= 0.95;
        if (std::hypot(m_velocity.x(), m_velocity.y()) < 0.02 || before == m_offset)
            m_inertiaTimer.stop();
    });

    // A click only counts once it can no longer become a double click.
    m_clickTimer.setSingleShot(true);
    connect(&m_clickTimer, &QTimer::timeout, this, &PhotoView::clicked);

    if (ImageLoader *loader = ImageLoader::instance()) {
        connect(loader, &ImageLoader::previewReady, this,
                [this](const QString &path, const QImage &preview, const QSize &size) {
                    if (path != m_source || m_status != Loading)
                        return;
                    setImage(ImageDecoder::toDisplayFormat(preview), size);
                    setStatus(Preview);
                });
        connect(loader, &ImageLoader::loaded, this, [this](const QString &path, const DecodedImage &decoded) {
            if (path == m_source && m_status != Ready)
                showDecoded(decoded);
        });
    }
}

PhotoView::~PhotoView() = default;

qreal PhotoView::ratio() const { return window() ? window()->effectiveDevicePixelRatio() : 1; }

qreal PhotoView::fitZoom() const
{
    if (m_size.isEmpty() || width() <= 0 || height() <= 0)
        return 1;
    const qreal zoom = std::min(width() / m_size.width(), height() / m_size.height()) * ratio();
    return m_enlargeSmall ? zoom : std::min(zoom, 1.0);
}

qreal PhotoView::maxZoom() const { return std::max(MaxMagnification, fitZoom() * 2); }

QRectF PhotoView::paintedRect() const
{
    const QSizeF size = QSizeF(m_size) * (m_zoom / ratio());
    return {width() / 2 + m_offset.x() - size.width() / 2, height() / 2 + m_offset.y() - size.height() / 2,
            size.width(), size.height()};
}

void PhotoView::setSource(const QString &path)
{
    if (m_source == path)
        return;
    m_source = path;
    stopMotion();
    stopMovie();
    m_fitted = true;
    const DecodedImage cached = path.isEmpty() ? DecodedImage() : ImageLoader::instance()->cached(path);
    if (!cached.isNull()) {
        m_status = Loading;
        showDecoded(cached);
    } else {
        setImage({}, {});
        setStatus(path.isEmpty() ? Null : Loading);
        if (!path.isEmpty())
            ImageLoader::instance()->request(path);
    }
    emit sourceChanged();
}

void PhotoView::reload()
{
    const QString path = m_source;
    ImageLoader::instance()->invalidate(path);
    m_source.clear();
    setSource(path);
}

void PhotoView::showDecoded(const DecodedImage &decoded)
{
    if (decoded.isNull()) {
        setImage({}, {});
        setStatus(Error);
        return;
    }
    setImage(decoded.image, decoded.image.size());
    if (decoded.animated)
        startMovie();
    m_status = Null; // force the notification: isAnimated() may have changed as well
    setStatus(Ready);
}

void PhotoView::setImage(const QImage &image, const QSize &size)
{
    m_image = image;
    m_textureDirty = true;
    m_detail = {};
    m_detailDirty = true;
    ++m_detailRequest;
    if (m_size != size) {
        m_size = size;
        emit imageSizeChanged();
    }
    if (m_fitted)
        apply(fitZoom(), {});
    else
        apply(m_zoom, m_offset);
}

void PhotoView::setStatus(Status status)
{
    if (m_status == status)
        return;
    m_status = status;
    emit statusChanged();
}

void PhotoView::startMovie()
{
    QFile file(m_source);
    if (!file.open(QIODevice::ReadOnly))
        return;
    m_movieData = file.readAll();
    m_movieBuffer = std::make_unique<QBuffer>(&m_movieData);
    m_movieBuffer->open(QIODevice::ReadOnly);
    m_movie = std::make_unique<QMovie>(m_movieBuffer.get());
    if (!m_movie->isValid()) {
        stopMovie();
        return;
    }
    connect(m_movie.get(), &QMovie::frameChanged, this, [this] {
        const QImage frame = m_movie->currentImage();
        if (frame.isNull())
            return;
        m_image = frame.convertToFormat(frame.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied
                                                                : QImage::Format_RGB32);
        m_textureDirty = true;
        update();
    });
    m_movie->start();
    m_movie->setPaused(!m_playing);
}

void PhotoView::stopMovie()
{
    m_movie.reset();
    m_movieBuffer.reset();
    m_movieData.clear();
}

void PhotoView::setPlaying(bool playing)
{
    if (m_playing == playing)
        return;
    m_playing = playing;
    if (m_movie)
        m_movie->setPaused(!playing);
    emit playingChanged();
}

void PhotoView::setEnlargeSmall(bool enlarge)
{
    if (m_enlargeSmall == enlarge)
        return;
    m_enlargeSmall = enlarge;
    if (m_fitted)
        apply(fitZoom(), {});
    emit enlargeSmallChanged();
    emit zoomChanged();
}

bool PhotoView::canPan() const
{
    const QRectF rect = paintedRect();
    return rect.width() > width() + 1 || rect.height() > height() + 1;
}

QPointF PhotoView::clamped(const QPointF &offset, qreal zoom) const
{
    const QSizeF size = QSizeF(m_size) * (zoom / ratio());
    const qreal limitX = std::max(0.0, (size.width() - width()) / 2);
    const qreal limitY = std::max(0.0, (size.height() - height()) / 2);
    return {std::clamp(offset.x(), -limitX, limitX), std::clamp(offset.y(), -limitY, limitY)};
}

void PhotoView::apply(qreal zoom, const QPointF &offset)
{
    m_zoom = zoom;
    m_offset = clamped(offset, zoom);
    emit zoomChanged();
    scheduleDetail();
    update();
}

void PhotoView::stopMotion()
{
    m_zoomAnimation.stop();
    m_inertiaTimer.stop();
    if (m_turnAnimation.state() == QAbstractAnimation::Running) {
        m_turnAnimation.stop();
        m_turn = 0;
        apply(fitZoom(), {});
    }
}

void PhotoView::animateZoom(qreal target, const QPointF &anchor)
{
    m_zoomAnimation.stop();
    m_inertiaTimer.stop();
    m_startZoom = m_zoom;
    m_startOffset = m_offset;
    m_targetZoom = target;
    m_anchor = anchor;
    m_zoomAnimation.start();
}

qreal PhotoView::aimedZoom() const
{
    return m_zoomAnimation.state() == QAbstractAnimation::Running ? m_targetZoom : m_zoom;
}

void PhotoView::zoomAt(qreal factor, const QPointF &position, bool animated)
{
    if (m_size.isEmpty())
        return;
    if (m_turnAnimation.state() == QAbstractAnimation::Running)
        stopMotion();
    const qreal target = std::clamp(aimedZoom() * factor, fitZoom(), maxZoom());
    m_fitted = target <= fitZoom() * 1.0001;
    const QPointF anchor = position - QPointF(width() / 2, height() / 2);
    if (animated) {
        animateZoom(target, anchor);
    } else {
        stopMotion();
        apply(target, anchor - (anchor - m_offset) * (target / m_zoom));
    }
    emit zoomChanged();
}

void PhotoView::zoomBy(qreal factor) { zoomAt(factor, {width() / 2, height() / 2}); }

void PhotoView::zoomTo(qreal zoom, bool animated)
{
    zoomAt(zoom / aimedZoom(), {width() / 2, height() / 2}, animated);
}

void PhotoView::fit(bool animated) { zoomTo(fitZoom(), animated); }

void PhotoView::toggleActualSize(const QPointF &position)
{
    if (!m_fitted) {
        zoomAt(fitZoom() / aimedZoom(), position);
        return;
    }
    // Pictures that already fit at (nearly) full size are magnified instead.
    const qreal target = fitZoom() > 0.8 ? fitZoom() * 2 : 1.0;
    zoomAt(target / aimedZoom(), position);
}

void PhotoView::panBy(qreal dx, qreal dy)
{
    m_inertiaTimer.stop();
    apply(m_zoom, m_offset + QPointF(dx, dy));
}

void PhotoView::showRotated(int quarterTurns)
{
    if (m_image.isNull() || m_movie)
        return;
    stopMotion();
    const qreal startZoom = m_zoom;
    // The controller has usually turned the cached picture already.
    const QSize expected = quarterTurns % 2 ? m_size.transposed() : m_size;
    QImage turned = ImageLoader::instance()->cached(m_source).image;
    if (turned.isNull() || turned.size() != expected || m_status != Ready)
        turned = m_image.transformed(QTransform().rotate(90 * quarterTurns));
    m_fitted = true;
    setImage(turned, expected);
    m_turnStartZoom = startZoom;
    m_turnAnimation.setStartValue(-90.0 * quarterTurns);
    m_turnAnimation.start();
}

// --- Sharp rendering -------------------------------------------------------------------------

QRectF PhotoView::visibleSource() const
{
    const QRectF painted = paintedRect();
    const QRectF visible = painted.intersected(boundingRect());
    if (visible.isEmpty())
        return {};
    const qreal scale = ratio() / m_zoom;
    return {(visible.x() - painted.x()) * scale, (visible.y() - painted.y()) * scale,
            visible.width() * scale, visible.height() * scale};
}

bool PhotoView::detailMatches() const
{
    if (m_detail.image.isNull() || m_turn != 0)
        return false;
    const bool sameZoom = qFuzzyCompare(m_detail.zoom, m_zoom);
    if (m_detail.whole)
        return sameZoom;
    // A patch in full resolution can be enlarged further.
    return (sameZoom || (m_detail.zoom >= 1 && m_zoom >= 1))
        && QRectF(m_detail.source).adjusted(-0.5, -0.5, 0.5, 0.5).contains(visibleSource());
}

void PhotoView::scheduleDetail()
{
    if (!m_movie && !m_image.isNull() && !detailMatches())
        m_detailTimer.start();
}

void PhotoView::requestDetail()
{
    if (m_image.isNull() || m_movie || m_image.size() != m_size || detailMatches() || !isVisible())
        return;
    if (m_zoomAnimation.state() == QAbstractAnimation::Running || m_turn != 0) {
        m_detailTimer.start();
        return;
    }

    Detail wanted;
    wanted.zoom = m_zoom;
    QSize target(qRound(m_size.width() * m_zoom), qRound(m_size.height() * m_zoom));
    if (target.isEmpty())
        return;
    const bool reducing = m_zoom < 0.999;
    if (!reducing && std::max(m_size.width(), m_size.height()) <= MaxTextureSide)
        return; // the base texture already has every pixel
    if (reducing && qint64(target.width()) * target.height() <= MaxResampledPixels
        && std::max(target.width(), target.height()) <= MaxTextureSide) {
        wanted.whole = true;
        wanted.source = QRect({}, m_size);
    } else {
        const int margin = qCeil(64 / std::min(m_zoom, 1.0)); // to pan a little without a new patch
        wanted.source = visibleSource().toAlignedRect().adjusted(-margin, -margin, margin, margin)
                            .intersected(m_image.rect());
        if (wanted.source.isEmpty())
            return;
        target = reducing ? QSize(qMax(1, qRound(wanted.source.width() * m_zoom)),
                                  qMax(1, qRound(wanted.source.height() * m_zoom)))
                          : wanted.source.size();
        if (std::max(target.width(), target.height()) > MaxTextureSide)
            return;
    }

    const quint64 request = ++m_detailRequest;
    QThreadPool::globalInstance()->start([self = QPointer(this), image = m_image, wanted, target, request]() mutable {
        wanted.image = wanted.whole ? image : image.copy(wanted.source);
        if (wanted.image.size() != target)
            wanted.image = wanted.image.scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                               .convertToFormat(image.format());
        QMetaObject::invokeMethod(qApp, [self, wanted, request] {
            if (!self || self->m_detailRequest != request)
                return;
            self->m_detail = wanted;
            self->m_detailDirty = true;
            self->update();
        }, Qt::QueuedConnection);
    });
}

QSGNode *PhotoView::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<PhotoNode *>(old);
    if (m_image.isNull() || m_size.isEmpty()) {
        delete node;
        m_textureDirty = true;
        m_detailDirty = true;
        return nullptr;
    }
    if (!node) {
        node = new PhotoNode(window());
        m_textureDirty = true;
        m_detailDirty = true;
    }

    const auto options = [](const QImage &image) {
        return image.hasAlphaChannel() ? QQuickWindow::TextureHasAlphaChannel : QQuickWindow::TextureIsOpaque;
    };
    if (m_textureDirty) {
        QImage image = m_image;
        if (std::max(image.width(), image.height()) > MaxTextureSide)
            image = image.scaled(MaxTextureSide, MaxTextureSide, Qt::KeepAspectRatio, Qt::FastTransformation);
        QQuickWindow::CreateTextureOptions flags = options(image);
        flags.setFlag(QQuickWindow::TextureHasMipmaps, !m_movie);
        node->base->setTexture(window()->createTextureFromImage(image, flags));
        node->base->setMipmapFiltering(m_movie ? QSGTexture::None : QSGTexture::Linear);
        node->base->setSourceRect(QRectF({}, image.size()));
        m_textureDirty = false;
    }
    const bool sharp = detailMatches();
    if (sharp && m_detailDirty) {
        node->detail->setTexture(window()->createTextureFromImage(m_detail.image, options(m_detail.image)));
        node->detail->setSourceRect(QRectF({}, m_detail.image.size()));
        m_detailDirty = false;
    }

    const qreal dpr = ratio();
    const QSizeF size = QSizeF(m_size) * (m_zoom / dpr);
    QPointF topLeft(width() / 2 + m_offset.x() - size.width() / 2, height() / 2 + m_offset.y() - size.height() / 2);
    QMatrix4x4 matrix;
    if (m_turn != 0) {
        const QPointF center = QRectF(topLeft, size).center();
        matrix.translate(float(center.x()), float(center.y()));
        matrix.rotate(float(m_turn), 0, 0, 1);
        matrix.translate(float(-center.x()), float(-center.y()));
    } else {
        topLeft = {std::round(topLeft.x() * dpr) / dpr, std::round(topLeft.y() * dpr) / dpr};
    }
    node->setMatrix(matrix);

    if (sharp) {
        if (m_detail.whole) {
            node->detail->setRect(QRectF(topLeft, QSizeF(m_detail.image.size()) / dpr));
        } else {
            const qreal scale = m_zoom / dpr;
            node->detail->setRect(QRectF(topLeft + QPointF(m_detail.source.topLeft()) * scale,
                                         QSizeF(m_detail.source.size()) * scale));
        }
        node->show(node->detail);
    } else {
        node->base->setRect(QRectF(topLeft, size));
        node->show(node->base);
    }
    return node;
}

void PhotoView::releaseResources()
{
    m_textureDirty = true;
    m_detailDirty = true;
}

void PhotoView::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() == oldGeometry.size())
        return;
    m_zoomAnimation.stop();
    if (m_fitted)
        apply(fitZoom(), {});
    else
        apply(m_zoom, m_offset);
}

void PhotoView::itemChange(ItemChange change, const ItemChangeData &value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemDevicePixelRatioHasChanged && m_fitted)
        apply(fitZoom(), {});
    else if (change == ItemVisibleHasChanged && value.boolValue)
        scheduleDetail();
}

// --- Input -----------------------------------------------------------------------------------

void PhotoView::mousePressEvent(QMouseEvent *event)
{
    emit activity();
    if (event->button() != Qt::LeftButton)
        return;
    m_inertiaTimer.stop();
    m_pressed = true;
    m_dragging = false;
    m_touch = event->source() != Qt::MouseEventNotSynthesized
        || event->pointingDevice()->type() == QInputDevice::DeviceType::TouchScreen;
    m_pressPosition = m_lastPosition = event->position();
    m_velocity = {};
    m_lastMoveTime = event->timestamp();
}

void PhotoView::mouseMoveEvent(QMouseEvent *event)
{
    emit activity();
    if (!m_pressed)
        return;
    const QPointF position = event->position();
    if (!m_dragging) {
        const QPointF moved = position - m_pressPosition;
        if (std::hypot(moved.x(), moved.y()) < DragThreshold)
            return;
        m_dragging = true;
        m_zoomAnimation.stop();
        m_lastPosition = position;
    }
    if (canPan()) {
        const QPointF delta = position - m_lastPosition;
        apply(m_zoom, m_offset + delta);
        const qreal elapsed = std::max<qreal>(1, qreal(event->timestamp() - m_lastMoveTime));
        m_velocity = m_velocity * 0.4 + delta / elapsed * 0.6;
    }
    m_lastPosition = position;
    m_lastMoveTime = event->timestamp();
}

void PhotoView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::RightButton) {
        emit contextMenuRequested(event->position());
        return;
    }
    if (!m_pressed)
        return;
    m_pressed = false;
    if (!m_dragging) {
        m_clickTimer.start(QGuiApplication::styleHints()->mouseDoubleClickInterval());
        return;
    }
    m_dragging = false;
    if (canPan()) {
        const bool resting = event->timestamp() - m_lastMoveTime > 60;
        if (!resting && std::hypot(m_velocity.x(), m_velocity.y()) > 0.15)
            m_inertiaTimer.start();
    } else if (m_touch) {
        const qreal swiped = event->position().x() - m_pressPosition.x();
        if (std::abs(swiped) > SwipeDistance)
            emit navigateRequested(swiped < 0 ? 1 : -1);
    }
}

void PhotoView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;
    m_clickTimer.stop();
    m_pressed = false;
    toggleActualSize(event->position());
}

void PhotoView::mouseUngrabEvent()
{
    m_pressed = false;
    m_dragging = false;
}

void PhotoView::wheelEvent(QWheelEvent *event)
{
    emit activity();
    const bool control = event->modifiers() & Qt::ControlModifier;
    const QPoint angle = event->angleDelta();
    const bool sideways = std::abs(angle.x()) > std::abs(angle.y());
    if (!sideways && (control || m_wheelZooms)) {
        zoomAt(std::pow(ZoomStep, angle.y() / 120.0), event->position());
    } else {
        // High-resolution wheels and touchpads report fractions of a notch.
        const int delta = sideways ? angle.x() : angle.y();
        if ((delta > 0) != (m_wheelRemainder > 0))
            m_wheelRemainder = 0;
        m_wheelRemainder += delta;
        if (std::abs(m_wheelRemainder) >= 120) {
            emit navigateRequested(m_wheelRemainder > 0 ? -1 : 1);
            m_wheelRemainder = 0;
        }
    }
    event->accept();
}

void PhotoView::hoverMoveEvent(QHoverEvent *event)
{
    if (event->position() != event->oldPosF())
        emit activity();
    QQuickItem::hoverMoveEvent(event);
}
