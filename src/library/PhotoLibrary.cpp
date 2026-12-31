#include "PhotoLibrary.h"
#include "core/Formats.h"
#include "core/ImageDecoder.h"
#include "core/JpegExif.h"
#include "core/Metadata.h"
#include "core/Thumbnailer.h"
#include "core/VideoFile.h"

#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QtConcurrent>

#include <algorithm>
#include <filesystem>

namespace {

constexpr int BatchSize = 64;
constexpr int PublishInterval = 700; // ms between updates while a scan is running
constexpr int MaxWatchedFolders = 512;
constexpr int CoverSide = 288;

QString key(const QString &path) { return path.toLower(); }

bool isInside(const QString &path, const QString &folder)
{
    const QString prefix = folder.endsWith(u'/') ? folder : folder + u'/';
    return path.startsWith(prefix, Qt::CaseInsensitive);
}

QString normalized(const QString &folder) { return QDir::cleanPath(QDir::fromNativeSeparators(folder)); }

// Decides which folders to look into. Junctions may point back to a folder above them, or at each
// other, and would then never end.
class FolderWalk
{
public:
    explicit FolderWalk(const QString &root) : m_unread{root} {}
    bool isFinished() const { return m_unread.isEmpty(); }
    QString next() { return m_unread.takeLast(); }
    void add(const QFileInfo &folder)
    {
        if (folder.isSymLink())
            return;
        if (folder.isJunction()) {
            const QString target = realPath(folder.filePath()), parent = realPath(folder.path());
            if (target.isEmpty() || m_followed.contains(key(target)) || isInside(parent + u'/', target))
                return;
            m_followed.insert(key(target));
        }
        m_unread << folder.filePath();
    }

private:
    // QFileInfo::canonicalFilePath() leaves junctions as they are.
    static QString realPath(const QString &path)
    {
        std::error_code error;
        const auto real = std::filesystem::canonical(path.toStdWString(), error);
        return error ? QString() : QString::fromStdWString(real.generic_wstring());
    }

    QStringList m_unread;
    QSet<QString> m_followed;
};

} // namespace

PhotoLibrary::PhotoLibrary(const QString &databaseFile, const QStringList &sources, QObject *parent)
    : QObject(parent), m_databaseFile(databaseFile), m_sources(sources)
{
    m_pool.setMaxThreadCount(1);
    m_rescanTimer.setSingleShot(true);
    m_rescanTimer.setInterval(1500);
    connect(&m_rescanTimer, &QTimer::timeout, this, &PhotoLibrary::rescan);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_rescanTimer, qOverload<>(&QTimer::start));
}

PhotoLibrary::~PhotoLibrary()
{
    if (m_scan)
        m_scan->cancelled = true;
    m_pool.clear();
    m_pool.waitForDone();
}

Database &PhotoLibrary::database()
{
    if (!m_database) {
        Database::replaceIfDamaged(m_databaseFile);
        m_database = std::make_unique<Database>(m_databaseFile);
        loadUserData();
    }
    return *m_database;
}

void PhotoLibrary::loadUserData()
{
    m_favorites.clear();
    for (const QString &path : m_database->favorites())
        m_favorites.insert(key(path), path);
    m_albums = m_database->albums();
}

// A running scan has already looked at files that the application then changed; what it found would
// bring deleted photos back.
void PhotoLibrary::restartScan()
{
    if (m_scanning)
        rescan();
}

void PhotoLibrary::open()
{
    if (m_opened)
        return;
    m_opened = true;
    database();
    emit favoritesChanged();
    emit albumsChanged();
    rescan();
}

PhotoInfo PhotoLibrary::basicInfo(const QString &path)
{
    const QFileInfo file(path);
    PhotoInfo photo;
    photo.path = path;
    photo.folder = file.path();
    photo.name = file.fileName();
    photo.fileSize = file.size();
    photo.modified = photo.taken = file.lastModified().toMSecsSinceEpoch();
    if (const QDateTime created = file.birthTime(); created.isValid())
        photo.taken = qMin(photo.taken, created.toMSecsSinceEpoch());
    if (Formats::opensAsVideo(path))
        photo.duration = 0;
    return photo;
}

PhotoInfo PhotoLibrary::readInfo(const QString &path)
{
    PhotoInfo photo = basicInfo(path);
    if (ImageDecoder::isCloudOnly(path))
        return photo;
    QDateTime taken;
    if (photo.isVideo()) {
        const VideoInfo video = VideoFile::read(path, VideoFile::Frame::None);
        photo.size = video.size;
        photo.duration = video.duration;
        taken = video.taken;
    } else {
        if (Formats::isJpeg(path)) {
            const JpegExif::Info info = JpegExif::read(path);
            photo.size = info.orientation >= 5 ? info.size.transposed() : info.size;
            taken = info.taken;
        }
        if (photo.size.isEmpty())
            photo.size = ImageDecoder::readSize(path);
        if (!Formats::isJpeg(path))
            taken = Metadata::readTaken(path);
    }
    if (taken.isValid())
        photo.taken = taken.toMSecsSinceEpoch();
    return photo;
}

void PhotoLibrary::rescan()
{
    if (!m_opened)
        return;
    if (m_scan)
        m_scan->cancelled = true;
    const auto scan = std::make_shared<Scan>();
    m_scan = scan;
    if (!m_scanning) {
        m_scanning = true;
        emit scanningChanged();
    }

    m_pool.start([this, scan, databaseFile = m_databaseFile, sources = m_sources] {
        const auto publish = [this, scan](auto function) {
            QMetaObject::invokeMethod(this, [this, scan, function] {
                if (scan == m_scan && !scan->cancelled)
                    function();
            }, Qt::QueuedConnection);
        };

        Database db(databaseFile);
        QHash<QString, PhotoInfo> known;
        QStringList outdated; // entries under a name that isn't spelled this way any more
        for (const PhotoInfo &photo : db.photos()) {
            if (known.contains(key(photo.path)))
                outdated << photo.path;
            else
                known.insert(key(photo.path), photo);
        }

        // Show what the last session knew straight away.
        QList<PhotoInfo> remembered;
        for (const PhotoInfo &photo : std::as_const(known)) {
            if (std::ranges::any_of(sources, [&](const QString &source) { return isInside(photo.path, source); }))
                remembered << photo;
        }
        if (!remembered.isEmpty())
            publish([this, remembered] {
                if (!m_ready)
                    setPhotos(remembered);
            });

        QList<PhotoInfo> current;
        QStringList pending, folders, unavailable;
        QSet<QString> seen;
        for (const QString &source : sources) {
            if (!QFileInfo::exists(source)) {
                unavailable << source;
                continue;
            }
            FolderWalk walk(source);
            while (!walk.isFinished()) {
                folders << walk.next();
                QDirIterator it(folders.last(), QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
                while (it.hasNext()) {
                    if (scan->cancelled)
                        return;
                    const QFileInfo file = it.nextFileInfo();
                    if (file.isDir()) {
                        walk.add(file);
                        continue;
                    }
                    const QString path = file.filePath(), id = key(path);
                    if (seen.contains(id) || !Formats::isSupported(path))
                        continue;
                    seen.insert(id);
                    const auto found = known.constFind(id);
                    // A file without a size couldn't be read. That may have been due to the cloud, or to the
                    // program being closed, so it is tried again.
                    if (found != known.cend() && found->fileSize == file.size()
                        && found->modified == file.lastModified().toMSecsSinceEpoch() && found->path == path
                        && (!found->size.isEmpty() || ImageDecoder::isCloudOnly(path)))
                        current << *found;
                    else
                        pending << path;
                    if (found != known.cend() && found->path != path)
                        outdated << found->path;
                }
            }
        }

        // What is known about a drive that isn't connected right now stays valid.
        QStringList vanished = outdated;
        for (auto it = known.cbegin(); it != known.cend(); ++it) {
            if (!seen.contains(it.key()) && std::ranges::none_of(unavailable, [&](const QString &source) {
                    return isInside(it->path, source);
                }))
                vanished << it->path;
        }
        db.removePhotos(vanished);

        QElapsedTimer sincePublish;
        sincePublish.start();
        for (qsizetype i = 0; i < pending.size(); i += BatchSize) {
            if (scan->cancelled)
                return;
            const QList<PhotoInfo> batch =
                QtConcurrent::blockingMapped(pending.mid(i, BatchSize), &PhotoLibrary::readInfo);
            db.savePhotos(batch);
            current << batch;
            if (sincePublish.elapsed() > PublishInterval) {
                // Those whose turn is still to come stay in sight the way they were.
                QList<PhotoInfo> all = current;
                for (const QString &path : pending.sliced(qMin(i + BatchSize, pending.size()))) {
                    if (const auto found = known.constFind(key(path)); found != known.cend())
                        all << *found;
                }
                publish([this, all] { setPhotos(all); });
                sincePublish.restart();
            }
        }

        publish([this, current, folders] {
            m_ready = true;
            setPhotos(current);
            if (const QStringList watched = m_watcher.directories(); !watched.isEmpty())
                m_watcher.removePaths(watched);
            if (!folders.isEmpty())
                m_watcher.addPaths(folders.first(qMin(folders.size(), qsizetype(MaxWatchedFolders))));
            m_scanning = false;
            emit scanningChanged();
        });
    });
}

void PhotoLibrary::setPhotos(QList<PhotoInfo> photos)
{
    std::sort(photos.begin(), photos.end(), newestFirst);
    m_photos = std::move(photos);
    rebuildIndex();
}

void PhotoLibrary::rebuildIndex()
{
    m_index.clear();
    m_index.reserve(m_photos.size());
    for (qsizetype i = 0; i < m_photos.size(); ++i)
        m_index.insert(key(m_photos[i].path), i);
    ++m_revision;
    emit photosChanged();
}

const PhotoInfo *PhotoLibrary::find(const QString &path) const
{
    const auto it = m_index.constFind(key(path));
    return it == m_index.cend() ? nullptr : &m_photos[*it];
}

bool PhotoLibrary::insideSources(const QString &path) const
{
    return std::ranges::any_of(m_sources, [&](const QString &source) { return isInside(path, source); });
}

void PhotoLibrary::addSource(const QString &folder)
{
    const QString path = normalized(folder);
    if (path.isEmpty() || m_sources.contains(path, Qt::CaseInsensitive))
        return;
    m_sources << path;
    emit sourcesChanged();
    rescan();
}

void PhotoLibrary::removeSource(const QString &folder)
{
    if (!m_sources.removeOne(folder))
        return;
    emit sourcesChanged();
    m_photos.removeIf([this](const PhotoInfo &photo) { return !insideSources(photo.path); });
    rebuildIndex();
    rescan();
}

bool PhotoLibrary::isFavorite(const QString &path) const
{
    // The viewer may ask before the collection has ever been opened.
    const_cast<PhotoLibrary *>(this)->database();
    return m_favorites.contains(key(path));
}

void PhotoLibrary::setFavorite(const QStringList &paths, bool favorite)
{
    database().setFavorite(paths, favorite);
    for (const QString &path : paths) {
        if (favorite)
            m_favorites.insert(key(path), path);
        else
            m_favorites.remove(key(path));
    }
    emit favoritesChanged();
}

QVariantList PhotoLibrary::albumSummaries() const
{
    const_cast<PhotoLibrary *>(this)->database();
    QVariantList result;
    for (const Album &album : m_albums) {
        QVariantList covers;
        int count = 0, videos = 0;
        for (const QString &path : album.paths) {
            const QFileInfo file(path);
            if (!file.exists())
                continue;
            ++count;
            videos += Formats::opensAsVideo(path);
            if (covers.isEmpty())
                covers << ThumbnailProvider::url(path, file.lastModified().toMSecsSinceEpoch(), CoverSide);
        }
        result << QVariantMap{{"id", album.id}, {"name", album.name}, {"count", count}, {"videos", videos}, {"covers", covers}};
    }
    return result;
}

QStringList PhotoLibrary::albumPaths(qint64 id) const
{
    const auto album = std::ranges::find(m_albums, id, &Album::id);
    return album == m_albums.end() ? QStringList() : album->paths;
}

QString PhotoLibrary::albumName(qint64 id) const
{
    const auto album = std::ranges::find(m_albums, id, &Album::id);
    return album == m_albums.end() ? QString() : album->name;
}

qint64 PhotoLibrary::createAlbum(const QString &name, const QStringList &paths)
{
    const qint64 id = database().createAlbum(name);
    database().addToAlbum(id, paths);
    m_albums = database().albums();
    emit albumsChanged();
    return id;
}

void PhotoLibrary::renameAlbum(qint64 id, const QString &name)
{
    database().renameAlbum(id, name);
    m_albums = database().albums();
    emit albumsChanged();
}

void PhotoLibrary::deleteAlbum(qint64 id)
{
    database().deleteAlbum(id);
    m_albums = database().albums();
    emit albumsChanged();
}

void PhotoLibrary::addToAlbum(qint64 id, const QStringList &paths)
{
    database().addToAlbum(id, paths);
    m_albums = database().albums();
    emit albumsChanged();
}

void PhotoLibrary::removeFromAlbum(qint64 id, const QStringList &paths)
{
    database().removeFromAlbum(id, paths);
    m_albums = database().albums();
    emit albumsChanged();
}

QVariantList PhotoLibrary::folders(const QString &parent) const
{
    struct Summary
    {
        QString path;
        int count = 0;
        int videos = 0;
        QVariantList covers;
    };
    QHash<QString, Summary> found;
    QStringList roots;
    if (parent.isEmpty()) {
        roots = m_sources;
        for (const QString &source : m_sources)
            found.insert(key(source), {source, 0, {}});
    }
    for (const PhotoInfo &photo : m_photos) {
        QStringList targets;
        if (parent.isEmpty()) {
            for (const QString &source : std::as_const(roots)) {
                if (isInside(photo.path, source))
                    targets << source;
            }
        } else if (isInside(photo.folder, parent)) {
            const qsizetype start = parent.size() + (parent.endsWith(u'/') ? 0 : 1);
            const qsizetype end = photo.folder.indexOf(u'/', start);
            targets << (end < 0 ? photo.folder : photo.folder.left(end));
        }
        for (const QString &target : std::as_const(targets)) {
            Summary &summary = found[key(target)];
            summary.path = target;
            ++summary.count;
            summary.videos += photo.isVideo();
            if (summary.covers.size() < 4)
                summary.covers << ThumbnailProvider::url(photo.path, photo.modified, CoverSide);
        }
    }

    QList<Summary> sorted = found.values();
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(sorted.begin(), sorted.end(),
              [&](const Summary &a, const Summary &b) { return collator.compare(a.path, b.path) < 0; });

    QVariantList result;
    for (const Summary &summary : std::as_const(sorted)) {
        const QString name = QFileInfo(summary.path).fileName();
        result << QVariantMap{{"path", summary.path},
                              {"name", name.isEmpty() ? QDir::toNativeSeparators(summary.path) : name},
                              {"location", QDir::toNativeSeparators(summary.path)},
                              {"count", summary.count},
                              {"videos", summary.videos},
                              {"covers", summary.covers}};
    }
    return result;
}

void PhotoLibrary::fileChanged(const QString &path)
{
    // A change may be reported after the photo has been deleted or renamed.
    if (!m_opened || !insideSources(path) || !QFileInfo::exists(path))
        return;
    if (Formats::opensAsVideo(path)) // takes too long to let the window wait
        QtConcurrent::run(&PhotoLibrary::readInfo, path).then(this, [this](const PhotoInfo &video) { store(video); });
    else
        store(readInfo(path));
}

void PhotoLibrary::store(const PhotoInfo &photo)
{
    if (!insideSources(photo.path) || !QFileInfo::exists(photo.path))
        return;
    database().savePhotos({photo});
    QList<PhotoInfo> updated = m_photos;
    if (const auto it = m_index.constFind(key(photo.path)); it != m_index.cend())
        updated[*it] = photo;
    else
        updated << photo;
    setPhotos(updated);
    restartScan();
}

void PhotoLibrary::filesRemoved(const QStringList &paths)
{
    if (paths.isEmpty())
        return;
    database().removePhotos(paths);
    setFavorite(paths, false);
    for (const Album &album : std::as_const(m_albums))
        database().removeFromAlbum(album.id, paths);
    m_albums = database().albums();
    emit albumsChanged();

    QSet<QString> gone;
    for (const QString &path : paths)
        gone.insert(key(path));
    m_photos.removeIf([&](const PhotoInfo &photo) { return gone.contains(key(photo.path)); });
    rebuildIndex();
    restartScan();
}

void PhotoLibrary::fileRenamed(const QString &from, const QString &to)
{
    database().movePhoto(from, to);
    loadUserData();
    if (const auto it = m_index.constFind(key(from)); it != m_index.cend()) {
        PhotoInfo &photo = m_photos[*it];
        photo.path = to;
        photo.name = QFileInfo(to).fileName();
        rebuildIndex();
    }
    emit favoritesChanged();
    emit albumsChanged();
    restartScan();
}
