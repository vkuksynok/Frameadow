#pragma once

#include "Database.h"
#include "PhotoInfo.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <memory>

// The indexed collection: photos from the source folders, favourites and albums.
class PhotoLibrary : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by App")
    Q_PROPERTY(int count READ count NOTIFY photosChanged)
    Q_PROPERTY(bool scanning READ isScanning NOTIFY scanningChanged)
    Q_PROPERTY(bool ready READ isReady NOTIFY photosChanged)
    Q_PROPERTY(QStringList sources READ sources NOTIFY sourcesChanged)
    Q_PROPERTY(QVariantList albums READ albumSummaries NOTIFY albumsChanged)
    Q_PROPERTY(int revision READ revision NOTIFY photosChanged)

public:
    PhotoLibrary(const QString &databaseFile, const QStringList &sources, QObject *parent = nullptr);
    ~PhotoLibrary() override;

    // Loads the index and looks for changes on disk. Called when the collection is first shown.
    Q_INVOKABLE void open();
    Q_INVOKABLE void rescan();

    int count() const { return int(m_photos.size()); }
    bool isScanning() const { return m_scanning; }
    bool isReady() const { return m_ready; }
    int revision() const { return m_revision; }
    const QList<PhotoInfo> &photos() const { return m_photos; } // newest first
    const PhotoInfo *find(const QString &path) const;

    QStringList sources() const { return m_sources; }
    Q_INVOKABLE void addSource(const QString &folder);
    Q_INVOKABLE void removeSource(const QString &folder);

    Q_INVOKABLE bool isFavorite(const QString &path) const;
    QStringList favoritePaths() const { return m_favorites.values(); }
    Q_INVOKABLE void setFavorite(const QStringList &paths, bool favorite);

    QVariantList albumSummaries() const;
    QStringList albumPaths(qint64 id) const;
    Q_INVOKABLE QString albumName(qint64 id) const;
    Q_INVOKABLE qint64 createAlbum(const QString &name, const QStringList &paths);
    Q_INVOKABLE void renameAlbum(qint64 id, const QString &name);
    Q_INVOKABLE void deleteAlbum(qint64 id);
    Q_INVOKABLE void addToAlbum(qint64 id, const QStringList &paths);
    Q_INVOKABLE void removeFromAlbum(qint64 id, const QStringList &paths);

    // Sub-folders of `parent` that contain photos; the source folders themselves for "".
    Q_INVOKABLE QVariantList folders(const QString &parent) const;

    // Keep the index in step with changes made by the application itself.
    void fileChanged(const QString &path);
    void filesRemoved(const QStringList &paths);
    void fileRenamed(const QString &from, const QString &to);

    static PhotoInfo readInfo(const QString &path);
    static PhotoInfo basicInfo(const QString &path); // only what the file system knows, but at once

signals:
    void photosChanged();
    void scanningChanged();
    void sourcesChanged();
    void favoritesChanged();
    void albumsChanged();

private:
    struct Scan
    {
        std::atomic_bool cancelled = false;
    };

    Database &database();
    void setPhotos(QList<PhotoInfo> photos);
    void store(const PhotoInfo &photo);
    void rebuildIndex();
    void loadUserData();
    void restartScan();
    bool insideSources(const QString &path) const;

    QString m_databaseFile;
    std::unique_ptr<Database> m_database;
    QStringList m_sources;
    QList<PhotoInfo> m_photos;
    QHash<QString, qsizetype> m_index; // lower-case path → position
    QHash<QString, QString> m_favorites; // lower-case path → path
    QList<Album> m_albums;
    QThreadPool m_pool;
    std::shared_ptr<Scan> m_scan;
    QFileSystemWatcher m_watcher;
    QTimer m_rescanTimer;
    bool m_opened = false;
    bool m_ready = false;
    bool m_scanning = false;
    int m_revision = 0;
};
