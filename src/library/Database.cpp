#include "Database.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QUuid>

namespace {

void run(QSqlQuery &query)
{
    if (!query.exec())
        qWarning() << "Database:" << query.lastError().text() << query.lastQuery();
}

class Transaction
{
public:
    explicit Transaction(QSqlDatabase &db) : m_db(db) { m_db.transaction(); }
    ~Transaction() { m_db.commit(); }

private:
    QSqlDatabase &m_db;
};

} // namespace

Database::Database(const QString &file)
    : m_connection(QUuid::createUuid().toString(QUuid::WithoutBraces))
    , m_db(QSqlDatabase::addDatabase("QSQLITE", m_connection))
{
    m_db.setDatabaseName(file);
    m_db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
    if (!m_db.open()) {
        qWarning() << "Database: cannot open" << file << m_db.lastError().text();
        return;
    }
    for (const char *statement : {
             "PRAGMA journal_mode=WAL",
             "PRAGMA synchronous=NORMAL",
             "PRAGMA foreign_keys=ON",
             "CREATE TABLE IF NOT EXISTS photos (path TEXT PRIMARY KEY COLLATE NOCASE, size INTEGER, "
             "modified INTEGER, taken INTEGER, width INTEGER, height INTEGER, "
             "duration INTEGER NOT NULL DEFAULT -1) WITHOUT ROWID",
             "CREATE TABLE IF NOT EXISTS favorites (path TEXT PRIMARY KEY COLLATE NOCASE) WITHOUT ROWID",
             "CREATE TABLE IF NOT EXISTS albums (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL)",
             "CREATE TABLE IF NOT EXISTS album_photos (album INTEGER NOT NULL REFERENCES albums(id) "
             "ON DELETE CASCADE, path TEXT NOT NULL COLLATE NOCASE, UNIQUE(album, path))",
         }) {
        QSqlQuery query(m_db);
        if (!query.exec(statement))
            qWarning() << "Database:" << query.lastError().text() << statement;
    }
    // Version 1.0 knew only photos.
    if (!m_db.record("photos").contains("duration")) {
        QSqlQuery query(m_db);
        query.prepare("ALTER TABLE photos ADD COLUMN duration INTEGER NOT NULL DEFAULT -1");
        run(query);
    }
}

void Database::replaceIfDamaged(const QString &file)
{
    if (!QFileInfo::exists(file))
        return;
    const QString connection = QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool damaged = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(file);
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
        if (db.open()) {
            QSqlQuery query(db);
            // Only these two mean damage; a locked file, for example, is left alone.
            constexpr auto Corrupt = "11", NotADatabase = "26";
            if (!query.exec("SELECT count(*) FROM sqlite_master") || !query.next()) {
                const QString code = query.lastError().nativeErrorCode();
                damaged = code == QLatin1String(Corrupt) || code == QLatin1String(NotADatabase);
            }
        }
    }
    QSqlDatabase::removeDatabase(connection);
    if (!damaged)
        return;
    const QString suffix = QDateTime::currentDateTime().toString("'.damaged-'yyyyMMdd-HHmmss");
    qWarning() << "Database:" << file << "is damaged and is kept as" << file + suffix;
    for (const char *part : {"", "-wal", "-shm"})
        QFile::rename(file + part, file + part + suffix);
}

Database::~Database()
{
    m_db.close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connection);
}

QList<PhotoInfo> Database::photos()
{
    QList<PhotoInfo> result;
    QSqlQuery query("SELECT path, size, modified, taken, width, height, duration FROM photos", m_db);
    while (query.next()) {
        PhotoInfo photo;
        photo.path = query.value(0).toString();
        const QFileInfo file(photo.path);
        photo.folder = file.path();
        photo.name = file.fileName();
        photo.fileSize = query.value(1).toLongLong();
        photo.modified = query.value(2).toLongLong();
        photo.taken = query.value(3).toLongLong();
        photo.size = {query.value(4).toInt(), query.value(5).toInt()};
        photo.duration = query.value(6).toLongLong();
        result << photo;
    }
    return result;
}

void Database::savePhotos(const QList<PhotoInfo> &photos)
{
    const Transaction transaction(m_db);
    QSqlQuery query(m_db);
    query.prepare("INSERT OR REPLACE INTO photos (path, size, modified, taken, width, height, duration) "
                  "VALUES (?, ?, ?, ?, ?, ?, ?)");
    for (const PhotoInfo &photo : photos) {
        query.bindValue(0, photo.path);
        query.bindValue(1, photo.fileSize);
        query.bindValue(2, photo.modified);
        query.bindValue(3, photo.taken);
        query.bindValue(4, photo.size.width());
        query.bindValue(5, photo.size.height());
        query.bindValue(6, photo.duration);
        run(query);
    }
}

void Database::removePhotos(const QStringList &paths)
{
    const Transaction transaction(m_db);
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM photos WHERE path = ?");
    for (const QString &path : paths) {
        query.bindValue(0, path);
        run(query);
    }
}

QStringList Database::favorites()
{
    QStringList result;
    QSqlQuery query("SELECT path FROM favorites", m_db);
    while (query.next())
        result << query.value(0).toString();
    return result;
}

QStringList Database::asStored(const QString &table, const QStringList &paths)
{
    QSet<QString> wanted;
    for (const QString &path : paths)
        wanted.insert(path.toLower());
    QStringList result;
    QSqlQuery query("SELECT DISTINCT path FROM " + table, m_db);
    while (query.next()) {
        if (const QString path = query.value(0).toString(); wanted.contains(path.toLower()))
            result << path;
    }
    return result;
}

void Database::setFavorite(const QStringList &paths, bool favorite)
{
    const Transaction transaction(m_db);
    const QStringList stored = favorite ? paths : asStored("favorites", paths);
    QSqlQuery query(m_db);
    query.prepare(favorite ? "INSERT OR IGNORE INTO favorites VALUES (?)"
                           : "DELETE FROM favorites WHERE path = ?");
    for (const QString &path : stored) {
        query.bindValue(0, path);
        run(query);
    }
}

QList<Album> Database::albums()
{
    QList<Album> result;
    QSqlQuery query("SELECT id, name FROM albums ORDER BY id DESC", m_db);
    while (query.next())
        result << Album{query.value(0).toLongLong(), query.value(1).toString(), {}};
    for (Album &album : result) {
        QSqlQuery items(m_db);
        items.prepare("SELECT path FROM album_photos WHERE album = ? ORDER BY rowid");
        items.bindValue(0, album.id);
        run(items);
        while (items.next())
            album.paths << items.value(0).toString();
    }
    return result;
}

qint64 Database::createAlbum(const QString &name)
{
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO albums (name) VALUES (?)");
    query.bindValue(0, name);
    run(query);
    return query.lastInsertId().toLongLong();
}

void Database::renameAlbum(qint64 id, const QString &name)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE albums SET name = ? WHERE id = ?");
    query.bindValue(0, name);
    query.bindValue(1, id);
    run(query);
}

void Database::deleteAlbum(qint64 id)
{
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM albums WHERE id = ?");
    query.bindValue(0, id);
    run(query);
}

void Database::addToAlbum(qint64 id, const QStringList &paths)
{
    const Transaction transaction(m_db);
    QSet<QString> present;
    QSqlQuery query(m_db);
    query.prepare("SELECT path FROM album_photos WHERE album = ?");
    query.bindValue(0, id);
    run(query);
    while (query.next())
        present.insert(query.value(0).toString().toLower());
    query.prepare("INSERT OR IGNORE INTO album_photos (album, path) VALUES (?, ?)");
    for (const QString &path : paths) {
        if (present.contains(path.toLower()))
            continue;
        query.bindValue(0, id);
        query.bindValue(1, path);
        run(query);
    }
}

void Database::removeFromAlbum(qint64 id, const QStringList &paths)
{
    const Transaction transaction(m_db);
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM album_photos WHERE album = ? AND path = ?");
    for (const QString &path : asStored("album_photos", paths)) {
        query.bindValue(0, id);
        query.bindValue(1, path);
        run(query);
    }
}

void Database::movePhoto(const QString &from, const QString &to)
{
    const Transaction transaction(m_db);
    for (const QString &table : {QStringLiteral("photos"), QStringLiteral("favorites"), QStringLiteral("album_photos")}) {
        QSqlQuery query(m_db);
        query.prepare("UPDATE OR REPLACE " + table + " SET path = ? WHERE path = ?");
        for (const QString &stored : asStored(table, {from})) {
            query.bindValue(0, to);
            query.bindValue(1, stored);
            run(query);
        }
    }
}
