#include "ImageLoader.h"
#include "Thumbnailer.h"

#include <QDateTime>
#include <QFileInfo>

namespace {

constexpr qint64 MemoryLimit = 768LL * 1024 * 1024;
constexpr int PreviewSide = 720;
constexpr int KeepAtLeast = 3; // the current photo and both neighbours

qint64 fileStamp(const QString &path)
{
    const QFileInfo file(path);
    return file.exists() ? file.lastModified().toMSecsSinceEpoch() ^ (file.size() << 20) : 0;
}

} // namespace

ImageLoader *ImageLoader::s_instance = nullptr;

ImageLoader::ImageLoader(QObject *parent) : QObject(parent)
{
    s_instance = this;
    m_pool.setMaxThreadCount(3);
    m_previewPool.setMaxThreadCount(1);
}

ImageLoader::~ImageLoader()
{
    m_pool.clear();
    m_previewPool.clear();
    m_pool.waitForDone();
    m_previewPool.waitForDone();
    s_instance = nullptr;
}

DecodedImage ImageLoader::cached(const QString &path)
{
    const auto entry = m_entries.find(path);
    if (entry == m_entries.end() || entry->stamp != fileStamp(path))
        return {};
    entry->lastUse = ++m_clock;
    return entry->decoded;
}

void ImageLoader::request(const QString &path)
{
    if (const DecodedImage image = cached(path); !image.isNull()) {
        QMetaObject::invokeMethod(this, [this, path, image] { emit loaded(path, image); }, Qt::QueuedConnection);
        return;
    }
    m_requested.insert(path);
    {
        const QMutexLocker lock(&m_wantedMutex);
        m_wanted << path;
    }
    m_previewPool.clear();
    m_previewPool.start([this, path] {
        const QImage preview = Thumbnailer::cached(path, PreviewSide);
        const QSize size = preview.isNull() ? QSize() : ImageDecoder::readSize(path);
        if (!size.isEmpty())
            QMetaObject::invokeMethod(this, [this, path, preview, size] {
                if (m_requested.contains(path))
                    emit previewReady(path, preview, size);
            }, Qt::QueuedConnection);
    });
    start(path, true);
}

void ImageLoader::preload(const QStringList &paths)
{
    {
        const QMutexLocker lock(&m_wantedMutex);
        m_wanted = paths;
    }
    for (const QString &path : paths) {
        if (cached(path).isNull())
            start(path, false);
    }
}

bool ImageLoader::isWanted(const QString &path) const
{
    const QMutexLocker lock(&m_wantedMutex);
    return m_wanted.contains(path);
}

void ImageLoader::start(const QString &path, bool urgent)
{
    if (m_running.contains(path))
        return;
    m_running.insert(path);
    m_pool.start([this, path, urgent] {
        if (!urgent && !isWanted(path)) {
            // The user has moved on in the meantime.
            QMetaObject::invokeMethod(this, [this, path] {
                m_running.remove(path);
                if (m_requested.contains(path))
                    start(path, true);
            }, Qt::QueuedConnection);
            return;
        }
        const qint64 stamp = fileStamp(path);
        const DecodedImage decoded = ImageDecoder::decode(path);
        QMetaObject::invokeMethod(this, [this, path, decoded, stamp] { finish(path, decoded, stamp); },
                                  Qt::QueuedConnection);
    }, urgent ? 1 : 0);
}

void ImageLoader::finish(const QString &path, const DecodedImage &decoded, qint64 stamp)
{
    m_running.remove(path);
    if (m_requested.contains(path) && stamp != fileStamp(path)) {
        start(path, true); // somebody was still writing the file
        return;
    }
    const bool requested = m_requested.remove(path);
    if (!decoded.isNull()) {
        m_entries.insert(path, {decoded, stamp, ++m_clock});
        trim();
    }
    if (requested)
        emit loaded(path, decoded);
}

void ImageLoader::replace(const QString &path, const QImage &image)
{
    const auto entry = m_entries.find(path);
    if (entry != m_entries.end())
        entry->decoded.image = image;
}

void ImageLoader::refreshStamp(const QString &path)
{
    const auto entry = m_entries.find(path);
    if (entry != m_entries.end())
        entry->stamp = fileStamp(path);
}

void ImageLoader::invalidate(const QString &path)
{
    m_entries.remove(path);
}

bool ImageLoader::isOutdated(const QString &path) const
{
    const auto entry = m_entries.constFind(path);
    return entry != m_entries.cend() && entry->stamp != fileStamp(path);
}

void ImageLoader::rename(const QString &from, const QString &to)
{
    if (m_entries.contains(from))
        m_entries.insert(to, m_entries.take(from));
}

void ImageLoader::trim()
{
    qint64 used = 0;
    for (const Entry &entry : std::as_const(m_entries))
        used += entry.decoded.image.sizeInBytes();
    while (used > MemoryLimit && m_entries.size() > KeepAtLeast) {
        auto oldest = m_entries.begin();
        for (auto it = m_entries.begin(); it != m_entries.end(); ++it) {
            if (it->lastUse < oldest->lastUse)
                oldest = it;
        }
        used -= oldest->decoded.image.sizeInBytes();
        m_entries.erase(oldest);
    }
}
