#include "ImageItem.h"

#include <QQuickWindow>
#include <QSGImageNode>

ImageItem::ImageItem(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    connect(this, &ImageItem::coverChanged, this, &QQuickItem::update);
}

void ImageItem::setImage(const QImage &image)
{
    if (m_image.cacheKey() == image.cacheKey())
        return;
    m_image = image;
    m_dirty = true;
    setImplicitSize(image.width(), image.height());
    update();
    emit imageChanged();
}

QSGNode *ImageItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGImageNode *>(old);
    if (m_image.isNull() || width() <= 0 || height() <= 0) {
        delete node;
        m_dirty = true;
        return nullptr;
    }
    if (!node) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
        node->setMipmapFiltering(QSGTexture::Linear);
        m_dirty = true;
    }
    if (m_dirty) {
        node->setTexture(window()->createTextureFromImage(m_image, QQuickWindow::TextureHasMipmaps));
        m_dirty = false;
    }
    QRectF source({}, m_image.size());
    if (m_cover) {
        const QSizeF visible = size().scaled(source.size(), Qt::KeepAspectRatio);
        source = {(source.width() - visible.width()) / 2, (source.height() - visible.height()) / 2,
                  visible.width(), visible.height()};
    }
    node->setSourceRect(source);
    node->setRect(boundingRect());
    return node;
}
