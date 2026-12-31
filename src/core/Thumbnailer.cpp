#include "Thumbnailer.h"
#include "Com.h"
#include "Formats.h"
#include "ImageDecoder.h"
#include "VideoFile.h"

#include <QCache>
#include <QDir>
#include <QMutex>
#include <QRunnable>

#include <atomic>
#include <memory>

#include <shlobj_core.h>
#include <shobjidl_core.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace {

constexpr int MemoryCacheKilobytes = 192 * 1024;

struct MemoryCache
{
    QMutex mutex;
    QCache<QString, QImage> images{MemoryCacheKilobytes};
};

MemoryCache &memoryCache()
{
    static MemoryCache cache;
    return cache;
}

bool hasVisibleAlpha(const QImage &image)
{
    for (int y = 0; y < image.height(); y += qMax(1, image.height() / 16)) {
        const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); x += qMax(1, image.width() / 16)) {
            if (qAlpha(line[x]))
                return true;
        }
    }
    return false;
}

QImage shellThumbnail(const QString &path, int side, bool cacheOnly)
{
    ensureCom();
    ComPtr<IShellItemImageFactory> factory;
    const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
    if (FAILED(SHCreateItemFromParsingName(native.c_str(), nullptr, IID_PPV_ARGS(&factory))))
        return {};
    // The shell fits the picture into a square; ask for enough to cover `side` for common ratios.
    const int box = side * 16 / 9;
    SIIGBF flags = SIIGBF_THUMBNAILONLY | SIIGBF_BIGGERSIZEOK;
    if (cacheOnly)
        flags |= SIIGBF_INCACHEONLY;
    HBITMAP bitmap = nullptr;
    if (FAILED(factory->GetImage({box, box}, flags, &bitmap)) || !bitmap)
        return {};
    QImage image = QImage::fromHBITMAP(bitmap);
    DeleteObject(bitmap);
    if (image.isNull())
        return {};
    if (image.depth() == 32 && Formats::canHaveAlpha(path) && hasVisibleAlpha(image))
        image.reinterpretAsFormat(QImage::Format_ARGB32_Premultiplied);
    else
        image.convertTo(QImage::Format_RGB32);
    return image;
}

QImage covering(const QImage &image, int side)
{
    if (qMin(image.width(), image.height()) <= side)
        return image;
    return image.scaled(side, side, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
}

class ThumbnailResponse : public QQuickImageResponse
{
public:
    // The state outlives whichever of the response and the worker finishes first.
    struct State
    {
        std::atomic_bool cancelled = false;
        QImage image;
    };

    ThumbnailResponse() : state(std::make_shared<State>()) {}

    QQuickTextureFactory *textureFactory() const override
    {
        return QQuickTextureFactory::textureFactoryForImage(state->image);
    }
    QString errorString() const override
    {
        return state->image.isNull() ? QStringLiteral("no thumbnail") : QString();
    }
    void cancel() override { state->cancelled = true; }

    std::shared_ptr<State> state;
};

} // namespace

QImage Thumbnailer::create(const QString &path, int side)
{
    QImage image = shellThumbnail(path, side, false);
    if (image.isNull() && !ImageDecoder::isCloudOnly(path))
        image = Formats::opensAsVideo(path) ? VideoFile::read(path, VideoFile::Frame::Typical).frame
                                            : ImageDecoder::decode(path).image;
    return image.isNull() ? image : covering(image, side);
}

QImage Thumbnailer::cached(const QString &path, int side)
{
    return shellThumbnail(path, side, true);
}

ThumbnailProvider::ThumbnailProvider()
{
    m_pool.setMaxThreadCount(qBound(2, QThread::idealThreadCount() / 2, 6));
    m_pool.setExpiryTimeout(-1);
    m_pool.setThreadPriority(QThread::LowPriority);
}

ThumbnailProvider::~ThumbnailProvider()
{
    VideoFile::stop(); // it may be waiting for this thread, which waits for it from now on
    m_pool.clear();
    m_pool.waitForDone();
}

QString ThumbnailProvider::url(const QString &path, qint64 version, int side)
{
    // Quantised so that small layout changes reuse the same picture.
    const int step = side <= 192 ? 192 : side <= 288 ? 288 : side <= 448 ? 448 : 720;
    return QStringLiteral("image://thumb/%1/%2/%3")
        .arg(QString::fromLatin1(path.toUtf8().toBase64(QByteArray::Base64UrlEncoding
                                                        | QByteArray::OmitTrailingEquals)))
        .arg(version)
        .arg(step);
}

QQuickImageResponse *ThumbnailProvider::requestImageResponse(const QString &id, const QSize &)
{
    auto *response = new ThumbnailResponse;
    {
        MemoryCache &cache = memoryCache();
        const QMutexLocker lock(&cache.mutex);
        if (const QImage *image = cache.images.object(id)) {
            response->state->image = *image;
            QMetaObject::invokeMethod(response, &QQuickImageResponse::finished, Qt::QueuedConnection);
            return response;
        }
    }

    const QStringList parts = id.split(u'/');
    const QString path = QString::fromUtf8(
        QByteArray::fromBase64(parts.value(0).toLatin1(), QByteArray::Base64UrlEncoding));
    const int side = qBound(16, parts.value(2).toInt(), 2048);
    // The engine keeps the response alive until finished() has been delivered.
    m_pool.start([response, state = response->state, id, path, side] {
        if (!state->cancelled) {
            state->image = Thumbnailer::create(path, side);
            if (!state->image.isNull()) {
                MemoryCache &cache = memoryCache();
                const QMutexLocker lock(&cache.mutex);
                cache.images.insert(id, new QImage(state->image),
                                    int(state->image.sizeInBytes() / 1024) + 1);
            }
        }
        emit response->finished();
    });
    return response;
}
