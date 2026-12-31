#include "ViewerController.h"
#include "app/App.h"
#include "core/FileOps.h"
#include "core/Formats.h"
#include "core/ImageLoader.h"
#include "core/Metadata.h"
#include "core/VideoFile.h"
#include "library/PhotoLibrary.h"

#include <QCollator>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace {

// Three digits at most, without trailing zeros: "1.8", "35", "1200".
QString shortNumber(double value)
{
    QString text = QString::number(value, 'f', value < 10 ? 2 : value < 100 ? 1 : 0);
    if (text.contains(u'.')) {
        while (text.endsWith(u'0'))
            text.chop(1);
        if (text.endsWith(u'.'))
            text.chop(1);
    }
    return text;
}

QString exposureText(double seconds)
{
    return seconds < 0.4 ? QStringLiteral("1/%1").arg(qRound(1 / seconds)) : shortNumber(seconds);
}

} // namespace

ViewerController::ViewerController(PhotoLibrary *library, QObject *parent) : QObject(parent), m_library(library)
{
    m_writer.setMaxThreadCount(1);
    connect(library, &PhotoLibrary::favoritesChanged, this, &ViewerController::favoriteChanged);
    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(400);
    connect(&m_refreshTimer, &QTimer::timeout, this, &ViewerController::refreshFolder);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_refreshTimer, qOverload<>(&QTimer::start));
    // The user may have edited the photo in another program.
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive)
            m_folderMode ? refreshFolder() : refreshCurrent();
    });
}

ViewerController::~ViewerController() { m_writer.waitForDone(); }

QString ViewerController::fileName() const { return QFileInfo(m_path).fileName(); }

bool ViewerController::isFavorite() const { return !m_path.isEmpty() && m_library->isFavorite(m_path); }

QStringList ViewerController::imagesIn(const QString &folder)
{
    const QDir directory(folder);
    QStringList names;
    for (const QString &name : directory.entryList(QDir::Files, QDir::Unsorted)) {
        if (Formats::isSupported(directory.filePath(name)))
            names << name;
    }
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(names.begin(), names.end(), collator);
    for (QString &name : names)
        name = directory.filePath(name);
    return names;
}

void ViewerController::setPaths(const QStringList &paths)
{
    m_paths = paths;
    emit listChanged();
}

void ViewerController::openFile(const QString &path)
{
    const QFileInfo file(path);
    const QString absolute = QDir::cleanPath(file.absoluteFilePath());
    const QString folder = file.absolutePath();
    m_folderMode = true;
    m_index = 0;
    m_path.clear();
    setPaths({absolute});
    setCurrent(0, 0);

    if (const QStringList watched = m_watcher.directories(); !watched.isEmpty())
        m_watcher.removePaths(watched);
    m_watcher.addPath(folder);
    // The photo shows at once; its neighbours follow when the folder has been read.
    refreshFolder();
}

void ViewerController::refreshFolder()
{
    if (!m_folderMode || m_path.isEmpty())
        return;
    const quint64 listing = ++m_listing;
    const QString folder = QFileInfo(m_path).absolutePath();
    QThreadPool::globalInstance()->start([this, listing, folder] {
        const QStringList paths = imagesIn(folder);
        QMetaObject::invokeMethod(this, [this, listing, paths] {
            if (listing != m_listing || !m_folderMode)
                return;
            const auto position = [&](const QString &path) {
                return int(std::ranges::find_if(paths, [&](const QString &other) {
                    return other.compare(path, Qt::CaseInsensitive) == 0;
                }) - paths.begin());
            };
            int index = position(m_path);
            if (index < paths.size()) {
                m_index = index;
                setPaths(paths);
                refreshCurrent();
                preloadNeighbours(1);
            } else if (QFileInfo::exists(m_path)) {
                // An unusual suffix: keep it in front of its supported neighbours.
                m_index = 0;
                setPaths(QStringList{m_path} + paths);
            } else if (paths.isEmpty()) {
                emit emptied();
            } else {
                // Deleted or renamed by another program.
                index = qMin(m_index, int(paths.size()) - 1);
                setPaths(paths);
                setCurrent(index, 0);
            }
        }, Qt::QueuedConnection);
    });
}

void ViewerController::refreshCurrent()
{
    // While the application itself is writing, the picture in memory is ahead of the file.
    if (m_path.isEmpty() || m_writing > 0 || !ImageLoader::instance()->isOutdated(m_path))
        return;
    m_library->fileChanged(m_path);
    loadDetails();
    emit contentReplaced();
}

void ViewerController::openList(const QStringList &paths, const QString &current)
{
    m_folderMode = false;
    ++m_listing;
    if (const QStringList watched = m_watcher.directories(); !watched.isEmpty())
        m_watcher.removePaths(watched);
    const int index = qMax(0, int(paths.indexOf(current)));
    m_path.clear();
    m_index = index;
    setPaths(paths);
    setCurrent(index, 0);
}

void ViewerController::close()
{
    m_folderMode = false;
    ++m_listing;
    if (const QStringList watched = m_watcher.directories(); !watched.isEmpty())
        m_watcher.removePaths(watched);
    m_index = -1;
    m_path.clear();
    m_video = false;
    setPaths({});
    emit currentChanged();
    emit moved(0);
}

bool ViewerController::isVideoAt(int index) const { return Formats::opensAsVideo(pathAt(index)); }

void ViewerController::setCurrent(int index, int direction, bool sameFile)
{
    m_index = index;
    const QString path = m_paths.value(index);
    const bool changed = path != m_path;
    if (changed) {
        m_video = Formats::opensAsVideo(path);
        m_taken = false;
    }
    m_path = path;
    emit listChanged();
    if (!changed)
        return;
    emit currentChanged();
    if (sameFile)
        emit renamed();
    else
        emit moved(direction);
    emit favoriteChanged();
    loadDetails();
    preloadNeighbours(direction);
}

void ViewerController::takeFile(const QStringList &paths)
{
    if (!m_video || !paths.contains(m_path, Qt::CaseInsensitive))
        return;
    m_taken = true;
    emit fileTaken();
    // A player that was still opening the file has it in an event that hasn't been delivered yet.
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
}

void ViewerController::returnFile()
{
    if (std::exchange(m_taken, false))
        emit fileReturned();
}

void ViewerController::goTo(int index)
{
    if (index < 0 || index >= m_paths.size() || index == m_index)
        return;
    setCurrent(index, index == m_index + 1 ? 1 : index == m_index - 1 ? -1 : 0);
}

void ViewerController::step(int offset) { goTo(m_index + offset); }

void ViewerController::preloadNeighbours(int direction)
{
    QStringList wanted{m_path};
    // Look further ahead in the direction the user is moving.
    for (const int offset : direction < 0 ? std::initializer_list<int>{-1, 1, -2} : std::initializer_list<int>{1, -1, 2}) {
        if (const QString path = m_paths.value(m_index + offset); !path.isEmpty())
            wanted << path;
    }
    wanted.removeIf([](const QString &path) { return Formats::opensAsVideo(path); });
    ImageLoader::instance()->preload(wanted);
}

void ViewerController::rotate()
{
    if (m_path.isEmpty())
        return;
    const QString path = m_path;
    if (m_video) {
        int &turns = m_videoTurns[path.toLower()];
        turns = (turns + 1) % 4;
        emit rotated(1);
        return;
    }
    ImageLoader *loader = ImageLoader::instance();
    const DecodedImage cached = loader->cached(path);
    if (cached.isNull() || cached.animated)
        return;
    loader->replace(path, cached.image.transformed(QTransform().rotate(90)));
    emit rotated(1);
    if (!Formats::isWritable(path))
        return; // turned on screen only

    ++m_writing;
    m_writer.start([this, path] {
        const FileOps::Result result = FileOps::rotate(path, 1);
        QMetaObject::invokeMethod(this, [this, path, result] {
            --m_writing;
            if (result.ok) {
                ImageLoader::instance()->refreshStamp(path);
                m_library->fileChanged(path);
                if (path == m_path)
                    loadDetails();
            } else {
                ImageLoader::instance()->invalidate(path);
                emit failed(result.error);
                if (path == m_path)
                    emit contentReplaced();
            }
        }, Qt::QueuedConnection);
    });
}

void ViewerController::toggleFavorite()
{
    if (!m_path.isEmpty())
        m_library->setFavorite({m_path}, !isFavorite());
}

void ViewerController::filesRemoved(const QStringList &paths)
{
    QSet<QString> gone;
    for (const QString &path : paths)
        gone.insert(path.toLower());
    const auto isGone = [&](const QString &path) { return gone.contains(path.toLower()); };
    QStringList remaining;
    int next = 0; // position of the first photo after the current one that is left
    for (int i = 0; i < m_paths.size(); ++i) {
        if (isGone(m_paths[i]))
            continue;
        remaining << m_paths[i];
        next += i < m_index;
    }
    if (m_path.isEmpty() || remaining.size() == m_paths.size())
        return;
    ++m_listing;
    if (remaining.isEmpty()) {
        emit emptied();
        return;
    }
    const bool currentIsGone = isGone(m_path), wasLast = next >= remaining.size();
    m_index = wasLast ? int(remaining.size()) - 1 : next;
    setPaths(remaining);
    if (currentIsGone)
        setCurrent(m_index, wasLast ? -1 : 1);
}

bool ViewerController::rename(const QString &baseName)
{
    static const QRegularExpression forbidden(QStringLiteral(R"([\\/:*?"<>|\x00-\x1f])"));
    static const QRegularExpression reserved(QStringLiteral(R"(^(con|prn|aux|nul|com\d|lpt\d)\s*(\..*)?$)"),
                                             QRegularExpression::CaseInsensitiveOption);
    const QString name = baseName.trimmed();
    const QFileInfo file(m_path);
    if (name.isEmpty() || name == file.completeBaseName())
        return false;
    if (name.contains(forbidden)) {
        emit failed(tr("A file name can't contain any of these characters: %1").arg(R"(\ / : * ? " < > |)"));
        return false;
    }
    if (reserved.match(name).hasMatch()) {
        emit failed(tr("\"%1\" is reserved by Windows. Choose another name.").arg(name));
        return false;
    }
    const QString target = file.dir().filePath(file.suffix().isEmpty() ? name : name + u'.' + file.suffix());
    const bool onlyCase = target.compare(m_path, Qt::CaseInsensitive) == 0;
    m_writer.waitForDone();
    const QString path = m_path;
    takeFile({path});
    if (path != m_path)
        return false; // it has just vanished
    if ((!onlyCase && QFileInfo::exists(target))
        || !FileOps::retryWhileBusy([&] { return QFile::rename(m_path, target); })) {
        returnFile();
        emit failed(tr("Couldn't rename the file: the name is taken or the file is in use."));
        return false;
    }
    ImageLoader::instance()->rename(m_path, target);
    if (const int turns = m_videoTurns.take(m_path.toLower()))
        m_videoTurns.insert(target.toLower(), turns);
    m_library->fileRenamed(m_path, target);
    m_paths[m_index] = target;
    setCurrent(m_index, 0, true);
    // A listing that is being read right now may still contain the old name.
    ++m_listing;
    if (m_folderMode)
        m_refreshTimer.start();
    return true;
}

void ViewerController::showSaved(const QString &path)
{
    ImageLoader::instance()->invalidate(path);
    m_library->fileChanged(path);
    if (path.compare(m_path, Qt::CaseInsensitive) == 0) {
        emit contentReplaced();
        loadDetails();
        return;
    }
    if (!m_paths.contains(path)) {
        m_paths.insert(m_index + 1, path);
        emit listChanged();
    }
    setCurrent(int(m_paths.indexOf(path)), 0);
    if (m_folderMode)
        m_refreshTimer.start();
}

void ViewerController::setDetailsWanted(bool wanted)
{
    if (m_detailsWanted == wanted)
        return;
    m_detailsWanted = wanted;
    emit detailsWantedChanged();
    loadDetails();
}

void ViewerController::loadDetails()
{
    if (!m_detailsWanted || m_path.isEmpty())
        return;
    const quint64 request = ++m_detailsRequest;
    // The name can be edited, so it has to belong to the current photo from the first moment on.
    const QFileInfo current(m_path);
    m_details["baseName"] = current.completeBaseName();
    m_details["suffix"] = current.suffix();
    emit detailsChanged();
    QThreadPool::globalInstance()->start([this, request, path = m_path] {
        const PhotoDetails details = Metadata::read(path);
        QMetaObject::invokeMethod(this, [this, request, details] {
            if (request != m_detailsRequest)
                return;
            const QLocale locale = App::instance()->locale();
            const QDateTime date = details.taken.isValid() ? details.taken : details.modified;
            const QFileInfo file(details.path);
            QStringList exposure;
            if (details.fNumber > 0)
                exposure << QStringLiteral("f/%1").arg(shortNumber(details.fNumber));
            if (details.exposure > 0)
                exposure << tr("%1 sec").arg(exposureText(details.exposure));
            if (details.focalLength > 0)
                exposure << tr("%1 mm").arg(shortNumber(details.focalLength));
            if (details.iso > 0)
                exposure << QStringLiteral("ISO %1").arg(details.iso);
            const double megapixels = double(details.size.width()) * details.size.height() / 1e6;
            const bool video = Formats::opensAsVideo(details.path);
            m_details = {
                {"baseName", file.completeBaseName()},
                {"suffix", file.suffix()},
                {"date", locale.toString(date.date(), QLocale::LongFormat)},
                {"time", locale.toString(date.time(), QLocale::ShortFormat)},
                {"fileSize", locale.formattedDataSize(details.fileSize, 1, QLocale::DataSizeTraditionalFormat)},
                {"dimensions", details.size.isEmpty()
                     ? QString() : QStringLiteral("%1 × %2").arg(details.size.width()).arg(details.size.height())},
                {"megapixels", megapixels >= 0.1 && !video
                     ? tr("%1 MP").arg(locale.toString(megapixels, 'f', 1)) : QString()},
                {"duration", details.duration > 0 ? VideoFile::timeText(details.duration) : QString()},
                {"frameRate", details.frameRate > 0
                     ? tr("%1 frames/s").arg(locale.toString(qRound(details.frameRate * 100) / 100.0)) : QString()},
                {"codecs", details.codecs.join(QStringLiteral(", "))},
                {"camera", details.camera},
                {"exposure", exposure.join(QStringLiteral("   "))},
                {"folder", QDir::toNativeSeparators(file.path())},
                {"location", details.hasLocation
                     ? QStringLiteral("%1, %2").arg(details.latitude, 0, 'f', 5).arg(details.longitude, 0, 'f', 5)
                     : QString()},
            };
            emit detailsChanged();
        }, Qt::QueuedConnection);
    });
}
