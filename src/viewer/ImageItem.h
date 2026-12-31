#pragma once

#include <QImage>
#include <QQuickItem>

// Draws a QImage scaled to the item, for pictures that exist only in memory.
class ImageItem : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QImage image READ image WRITE setImage NOTIFY imageChanged)
    Q_PROPERTY(bool cover MEMBER m_cover NOTIFY coverChanged) // fill the item, cropping the excess

public:
    explicit ImageItem(QQuickItem *parent = nullptr);

    QImage image() const { return m_image; }
    void setImage(const QImage &image);

signals:
    void imageChanged();
    void coverChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void releaseResources() override { m_dirty = true; }

private:
    QImage m_image;
    bool m_cover = false;
    bool m_dirty = false;
};
