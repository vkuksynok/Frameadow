#pragma once

#include "PhotoInfo.h"

#include <QHash>
#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

struct Album
{
    qint64 id = 0;
    QString name;
    QStringList paths; // in the order they were added
};

// SQLite storage for the photo index, favourites and albums. One instance per thread.
class Database
{
public:
    explicit Database(const QString &file);
    ~Database();
    Q_DISABLE_COPY_MOVE(Database)

    // Moves a file that SQLite can't read out of the way, so that a new one can take its place.
    static void replaceIfDamaged(const QString &file);

    QList<PhotoInfo> photos();
    void savePhotos(const QList<PhotoInfo> &photos);
    void removePhotos(const QStringList &paths);

    QStringList favorites();
    void setFavorite(const QStringList &paths, bool favorite);

    QList<Album> albums();
    qint64 createAlbum(const QString &name);
    void renameAlbum(qint64 id, const QString &name);
    void deleteAlbum(qint64 id);
    void addToAlbum(qint64 id, const QStringList &paths);
    void removeFromAlbum(qint64 id, const QStringList &paths);

    // Keeps the photo's index entry, favourite mark and albums when its file is renamed.
    void movePhoto(const QString &from, const QString &to);

private:
    // The given paths the way they are written in a table. SQLite ignores the case of Latin letters only.
    QStringList asStored(const QString &table, const QStringList &paths);

    QString m_connection;
    QSqlDatabase m_db;
};
