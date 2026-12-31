#pragma once

#include <QImage>
#include <QQuickAsyncImageProvider>
#include <QThreadPool>

// Serves "image://thumb/<encoded path>/<version>/<side>". Thumbnails come from the Windows
// thumbnail cache, so they are shared with Explorer and survive restarts.
class ThumbnailProvider : public QQuickAsyncImageProvider
{
public:
    ThumbnailProvider();
    ~ThumbnailProvider() override;

    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;

    // `version` changes when the file does (modification time); `side` is the length in physical
    // pixels that the shorter edge of the thumbnail has to cover.
    static QString url(const QString &path, qint64 version, int side);

private:
    QThreadPool m_pool;
};

namespace Thumbnailer {

QImage create(const QString &path, int side);

// Returns only what Windows already has cached; never touches the photo itself.
QImage cached(const QString &path, int side);

} // namespace Thumbnailer
