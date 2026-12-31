#pragma once

#include "ImageDecoder.h"

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QThreadPool>

// Decodes photos in the background and keeps the most recent ones in memory.
class ImageLoader : public QObject
{
    Q_OBJECT

public:
    explicit ImageLoader(QObject *parent = nullptr);
    ~ImageLoader() override;

    static ImageLoader *instance() { return s_instance; }

    // Delivers loaded() asynchronously, preceded by previewReady() when Windows has a thumbnail.
    void request(const QString &path);
    // Decodes neighbours of the current photo; requests that are no longer wanted are dropped.
    void preload(const QStringList &paths);

    // Null when the photo isn't in memory or its file has changed since.
    DecodedImage cached(const QString &path);
    void replace(const QString &path, const QImage &image);
    void refreshStamp(const QString &path);
    void invalidate(const QString &path);
    // The picture in memory no longer matches its file.
    bool isOutdated(const QString &path) const;
    // The file has got a new name; its picture stays in memory.
    void rename(const QString &from, const QString &to);

signals:
    void previewReady(const QString &path, const QImage &preview, const QSize &size);
    void loaded(const QString &path, const DecodedImage &image);

private:
    struct Entry
    {
        DecodedImage decoded;
        qint64 stamp = 0;
        quint64 lastUse = 0;
    };

    void start(const QString &path, bool urgent);
    void finish(const QString &path, const DecodedImage &decoded, qint64 stamp);
    bool isWanted(const QString &path) const;
    void trim();

    static ImageLoader *s_instance;

    QThreadPool m_pool;
    QThreadPool m_previewPool;
    QHash<QString, Entry> m_entries;
    QSet<QString> m_running;
    QSet<QString> m_requested;
    mutable QMutex m_wantedMutex;
    QStringList m_wanted; // guarded by m_wantedMutex: what background decodes are still for
    quint64 m_clock = 0;
};
