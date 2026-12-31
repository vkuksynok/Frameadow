#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class PhotoLibrary;

// The sequence of photos being browsed and what can be done with the current one.
class ViewerController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by App")
    Q_PROPERTY(QString path READ path NOTIFY currentChanged)
    Q_PROPERTY(QString fileName READ fileName NOTIFY currentChanged)
    Q_PROPERTY(bool video READ isVideo NOTIFY currentChanged)
    Q_PROPERTY(int index READ index NOTIFY listChanged)
    Q_PROPERTY(int count READ count NOTIFY listChanged)
    Q_PROPERTY(bool hasPrevious READ hasPrevious NOTIFY listChanged)
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY listChanged)
    Q_PROPERTY(bool favorite READ isFavorite NOTIFY favoriteChanged)
    Q_PROPERTY(bool detailsWanted MEMBER m_detailsWanted WRITE setDetailsWanted NOTIFY detailsWantedChanged)
    Q_PROPERTY(QVariantMap details READ details NOTIFY detailsChanged)

public:
    explicit ViewerController(PhotoLibrary *library, QObject *parent = nullptr);
    ~ViewerController() override;

    QString path() const { return m_path; }
    QString fileName() const;
    bool isVideo() const { return m_video; }
    int index() const { return m_index; }
    int count() const { return int(m_paths.size()); }
    bool hasPrevious() const { return m_index > 0; }
    bool hasNext() const { return m_index + 1 < m_paths.size(); }
    bool isFavorite() const;
    QVariantMap details() const { return m_details; }
    void setDetailsWanted(bool wanted);

    // Browse the folder the file is in…
    Q_INVOKABLE void openFile(const QString &path);
    // …or a given selection.
    Q_INVOKABLE void openList(const QStringList &paths, const QString &current);
    Q_INVOKABLE void close();

    Q_INVOKABLE void step(int offset);
    Q_INVOKABLE void goTo(int index);
    Q_INVOKABLE QString pathAt(int index) const { return m_paths.value(index); }
    Q_INVOKABLE bool isVideoAt(int index) const;
    Q_INVOKABLE QStringList paths() const { return m_paths; }

    // Turns a photo clockwise, also in its file. A video is only turned on the screen.
    Q_INVOKABLE void rotate();
    // By how many quarter turns a video is shown clockwise. Remembered until the program ends.
    Q_INVOKABLE int videoTurns(const QString &path) const { return m_videoTurns.value(path.toLower()); }
    Q_INVOKABLE void toggleFavorite();
    Q_INVOKABLE bool rename(const QString &baseName);

    // A video that is being played can't be moved or deleted. The player lets go of the current file if it
    // is among `paths`, and opens it again after returnFile() if it is still there.
    void takeFile(const QStringList &paths);
    void returnFile();

    // Waits until pending changes to files are on the disk.
    void finishWriting() { m_writer.waitForDone(); }
    // Moves on to the next photo when the current one has been deleted.
    void filesRemoved(const QStringList &paths);

    // A file was written by the application, possibly a new copy: show it.
    void showSaved(const QString &path);

    static QStringList imagesIn(const QString &folder);

signals:
    void currentChanged();
    void moved(int direction); // -1, 1, or 0 for a jump
    void renamed();            // the same file under a new name
    void fileTaken();
    void fileReturned();
    void listChanged();
    void favoriteChanged();
    void detailsWantedChanged();
    void detailsChanged();
    void rotated(int quarterTurns);
    void contentReplaced(); // same path, different picture
    void emptied();         // nothing is left to show
    void failed(const QString &message);

private:
    void setCurrent(int index, int direction, bool sameFile = false);
    void setPaths(const QStringList &paths);
    void loadDetails();
    void preloadNeighbours(int direction);
    void refreshFolder();
    void refreshCurrent();

    PhotoLibrary *m_library;
    QStringList m_paths;
    QString m_path;
    int m_index = -1;
    bool m_video = false;
    bool m_taken = false; // the player has let go of the current file
    QHash<QString, int> m_videoTurns; // by lower-case path
    bool m_folderMode = false;
    quint64 m_listing = 0;
    bool m_detailsWanted = false;
    QVariantMap m_details;
    quint64 m_detailsRequest = 0;
    QThreadPool m_writer; // one thread, so that changes to a file happen in order
    int m_writing = 0;    // changes that haven't been reported back yet
    QFileSystemWatcher m_watcher;
    QTimer m_refreshTimer;
};
