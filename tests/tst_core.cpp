#include "app/App.h"
#include "core/Adjustments.h"
#include "core/CropGeometry.h"
#include "core/FileOps.h"
#include "core/Formats.h"
#include "core/ImageDecoder.h"
#include "core/JpegExif.h"
#include "core/Thumbnailer.h"
#include "core/VideoFile.h"
#include "library/Database.h"
#include "library/PhotoLibrary.h"
#include "platform/Shell.h"
#include "samples.h"

#include <QBuffer>
#include <QElapsedTimer>
#include <QImageReader>
#include <QProcess>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QtConcurrent>
#include <QtTest>

#include <cmath>

#include <windows.h>

namespace {

// Left half red, right half blue, with a green top-left corner: every orientation looks different.
QImage sample(int width = 160, int height = 96)
{
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(Qt::blue);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width / 2; ++x)
            image.setPixel(x, y, x < width / 4 && y < height / 4 ? qRgb(0, 255, 0) : qRgb(255, 0, 0));
    }
    return image;
}

QByteArray jpegOf(const QImage &image)
{
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "jpeg", 98);
    return data;
}

QByteArray be16(int value) { return QByteArray(1, char(value >> 8)) + QByteArray(1, char(value & 0xFF)); }
QByteArray be32(quint32 value) { return be16(int(value >> 16)) + be16(int(value & 0xFFFF)); }

// Big-endian EXIF with a capture date but no orientation tag.
QByteArray exifWithDate()
{
    const QByteArray make = "ACME\0\0";
    QByteArray tiff = "MM" + be16(42) + be32(8);
    const quint32 makeAt = 8 + 2 + 2 * 12 + 4, exifAt = makeAt + quint32(make.size());
    tiff += be16(2);
    tiff += be16(0x010F) + be16(2) + be32(quint32(make.size())) + be32(makeAt);
    tiff += be16(0x8769) + be16(4) + be32(1) + be32(exifAt);
    tiff += be32(0) + make;
    tiff += be16(1) + be16(0x9003) + be16(2) + be32(20) + be32(exifAt + 2 + 12 + 4) + be32(0);
    tiff += QByteArray("2021:07:15 18:30:05\0", 20);
    return QByteArray("Exif\0\0", 6) + tiff;
}

bool similar(const QImage &a, const QImage &b, int tolerance = 60)
{
    if (a.size() != b.size())
        return false;
    // Compare away from the hard edges, where JPEG artefacts live.
    for (int y = a.height() / 8; y < a.height(); y += a.height() / 4) {
        for (int x = a.width() / 8; x < a.width(); x += a.width() / 4) {
            const QColor p = a.pixelColor(x, y), q = b.pixelColor(x, y);
            if (std::abs(p.red() - q.red()) > tolerance || std::abs(p.green() - q.green()) > tolerance
                || std::abs(p.blue() - q.blue()) > tolerance)
                return false;
        }
    }
    return true;
}

} // namespace

class CoreTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        VideoFile::start(false);
        Samples::writeFilm(film(), {320, 180}, 3);
    }

    // Albums and settings survive the change of the program's name from imageView to Frameadow.
    void languageIsChosen()
    {
        QCOMPARE(App::languageFor({"system", "uk_UA", "en-US"}), "uk");
        QCOMPARE(App::languageFor({"ja", "uk_UA", "en-US"}), "ja");
        QCOMPARE(App::languageFor({"system", "pt_BR"}), "pt");
        QCOMPARE(App::languageFor({"system", "pl_PL", "pl", "de-AT", "en-US"}), "de");
        QCOMPARE(App::languageFor({"system", "pl_PL", "pl"}), "en");
        QCOMPARE(App::languageFor({"", "C"}), "en");
    }

    void everythingIsTranslated()
    {
        static const QRegularExpression message("<message.*?</message>", QRegularExpression::DotMatchesEverythingOption);
        static const QRegularExpression source("<source>(.*?)</source>", QRegularExpression::DotMatchesEverythingOption);
        static const QRegularExpression form("<(translation|numerusform)>([^<]*\\S[^<]*)</\\1>");
        static const QRegularExpression place("%[n1-9]");
        qsizetype expected = 0;
        for (const QVariant &language : App::languages()) {
            const QString key = language.toMap().value("key").toString();
            if (key == "en") // only has the plural forms
                continue;
            QFile file(QStringLiteral(I18N_FOLDER "/Frameadow_%1.ts").arg(key));
            QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.fileName()));
            const QString text = QString::fromUtf8(file.readAll());
            QVERIFY2(!text.contains("unfinished"), qPrintable(key));
            qsizetype count = 0;
            for (const QRegularExpressionMatch &found : message.globalMatch(text)) {
                ++count;
                const QString original = source.match(found.captured()).captured(1);
                qsizetype forms = 0;
                for (const QRegularExpressionMatch &translated : form.globalMatch(found.captured())) {
                    ++forms;
                    for (const QRegularExpressionMatch &part : place.globalMatch(original))
                        QVERIFY2(translated.captured(2).contains(part.captured()), qPrintable(key + ": " + original));
                }
                const qsizetype needed = !original.contains("%n") || key == "ja" ? 1 : key == "uk" ? 3 : 2;
                QVERIFY2(forms == needed, qPrintable(key + ": " + original));
            }
            if (!expected)
                expected = count;
            QVERIFY(count > 300);
            QCOMPARE(count, expected);
        }
    }

    void dataOfTheFormerNameIsKept()
    {
        const QTemporaryDir parent;
        const QDir dir(parent.path());
        const QString folder = dir.filePath("Frameadow"), former = dir.filePath("imageView");
        const auto write = [&](const QString &name, const QByteArray &data) {
            QDir().mkpath(QFileInfo(dir.filePath(name)).path());
            QFile file(dir.filePath(name));
            return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
        };
        const auto read = [&](const QString &name) {
            QFile file(dir.filePath(name));
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        QCOMPARE(App::dataFolderIn(parent.path()), folder);
        QVERIFY(dir.isEmpty());

        QVERIFY(write("imageView/library.db", "albums") && write("imageView/settings.ini", "settings"));
        QVERIFY(write("Frameadow/cache/shaders", "made by Qt"));
        {
            QFile used(dir.filePath("imageView/library.db")); // by the former program
            QVERIFY(used.open(QIODevice::ReadWrite));
            QCOMPARE(App::dataFolderIn(parent.path()), former);
            QCOMPARE(read("imageView/settings.ini"), QByteArray("settings"));
        }
        QVERIFY(write("Frameadow/cache/shaders", "made by Qt"));
        QCOMPARE(App::dataFolderIn(parent.path()), folder);
        QCOMPARE(read("Frameadow/library.db"), QByteArray("albums"));
        QCOMPARE(read("Frameadow/settings.ini"), QByteArray("settings"));
        QVERIFY(!dir.exists("imageView"));

        // What the program has under its present name is never replaced.
        QVERIFY(write("imageView/library.db", "older"));
        QCOMPARE(App::dataFolderIn(parent.path()), folder);
        QCOMPARE(read("Frameadow/library.db"), QByteArray("albums"));
        QCOMPARE(read("imageView/library.db"), QByteArray("older"));
    }

    // --- EXIF ---

    void orientationIsAddedAndRead_data()
    {
        QTest::addColumn<QByteArray>("exif");
        QTest::newRow("no exif") << QByteArray();
        QTest::newRow("exif without the tag") << exifWithDate();
    }
    void orientationIsAddedAndRead()
    {
        QFETCH(QByteArray, exif);
        QByteArray jpeg = JpegExif::withExif(jpegOf(sample()), exif);
        QCOMPARE(JpegExif::parse(jpeg).orientation, 1);
        for (int orientation = 1; orientation <= 8; ++orientation) {
            QVERIFY(JpegExif::setOrientation(jpeg, orientation));
            const JpegExif::Info info = JpegExif::parse(jpeg);
            QCOMPARE(info.orientation, orientation);
            QCOMPARE(info.size, QSize(160, 96));
            if (!exif.isEmpty())
                QCOMPARE(info.taken, QDateTime(QDate(2021, 7, 15), QTime(18, 30, 5)));
            QVERIFY(!QImage::fromData(jpeg).isNull());
        }
    }
    void damagedExifIsHarmless()
    {
        const QByteArray good = JpegExif::withExif(jpegOf(sample()), exifWithDate());
        // Flip every byte of the metadata in turn; nothing may crash or read out of bounds.
        for (int i = 2; i < 160; ++i) {
            for (const char value : {'\0', '\x7F', '\xFF'}) {
                QByteArray bad = good;
                bad[i] = value;
                JpegExif::parse(bad);
                JpegExif::setOrientation(bad, 6);
                JpegExif::normalizedExif(JpegExif::extractExif(bad));
                JpegExif::parse(bad.left(i));
            }
        }
    }
    void rotatingJpegIsLossless()
    {
        const QString path = m_dir.filePath("turn.jpg");
        const QByteArray original = JpegExif::withExif(jpegOf(sample()), exifWithDate());
        write(path, original);
        const QImage before = ImageDecoder::decode(path).image;
        QImage expected = before;
        for (int i = 0; i < 4; ++i) {
            const FileOps::Result result = FileOps::rotate(path, 1);
            QVERIFY2(result.ok, qPrintable(result.error));
            expected = expected.transformed(QTransform().rotate(90));
            QCOMPARE(ImageDecoder::decode(path).image, expected);
            QCOMPARE(ImageDecoder::readSize(path), expected.size());
        }
        QCOMPARE(ImageDecoder::decode(path).image, before);
        QCOMPARE(JpegExif::read(path).taken, QDateTime(QDate(2021, 7, 15), QTime(18, 30, 5)));
    }
    void rotatingMirroredJpeg()
    {
        for (const int orientation : {2, 4, 5, 7}) {
            const QString path = m_dir.filePath(QString("mirror%1.jpg").arg(orientation));
            QByteArray jpeg = jpegOf(sample());
            JpegExif::setOrientation(jpeg, orientation);
            write(path, jpeg);
            const QImage expected = ImageDecoder::decode(path).image.transformed(QTransform().rotate(90));
            QVERIFY(FileOps::rotate(path, 1).ok);
            QCOMPARE(ImageDecoder::decode(path).image, expected);
        }
    }

    // --- Files ---

    void rotatingPng()
    {
        const QString path = m_dir.filePath("turn.png");
        QVERIFY(sample().save(path));
        QVERIFY(FileOps::rotate(path, 1).ok);
        QCOMPARE(ImageDecoder::decode(path).image,
                 ImageDecoder::toDisplayFormat(sample().transformed(QTransform().rotate(90))));
    }
    void savingKeepsMetadataButNotOrientation()
    {
        const QString path = m_dir.filePath("edited.jpg");
        QByteArray jpeg = JpegExif::withExif(jpegOf(sample()), exifWithDate());
        QVERIFY(JpegExif::setOrientation(jpeg, 6));
        write(path, jpeg);
        const QImage shown = ImageDecoder::decode(path).image;
        const QString copy = FileOps::copyName(path);
        QCOMPARE(QFileInfo(copy).fileName(), QString("edited (2).jpg"));
        QVERIFY(FileOps::save(shown, copy, path).ok);
        const JpegExif::Info info = JpegExif::read(copy);
        QCOMPARE(info.orientation, 1);
        QCOMPARE(info.taken, QDateTime(QDate(2021, 7, 15), QTime(18, 30, 5)));
        QVERIFY(similar(ImageDecoder::decode(copy).image, shown));
        QCOMPARE(QFileInfo(FileOps::copyName(copy)).fileName(), QString("edited (3).jpg"));
    }
    void failedSaveLeavesTheOriginal()
    {
        const QString path = m_dir.filePath("locked.jpg");
        const QByteArray original = jpegOf(sample());
        write(path, original);
        QFile::setPermissions(path, QFile::ReadOwner | QFile::ReadUser);
        const FileOps::Result result = FileOps::rotate(path, 1);
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), original);
    }
    void brokenFilesDecodeToNothing()
    {
        const QString path = m_dir.filePath("broken.jpg");
        write(path, "this is not a picture");
        QVERIFY(ImageDecoder::decode(path).isNull());
        QVERIFY(ImageDecoder::readSize(path).isEmpty());
        QVERIFY(!FileOps::rotate(path, 1).ok);
    }

    void copyNeverLosesTheTarget()
    {
        const QString source = m_dir.filePath("copy-source.jpg"), target = m_dir.filePath("copy-target.jpg");
        write(source, jpegOf(sample()));
        write(target, "old");
        const QDateTime modified = QDateTime(QDate(2020, 5, 4), QTime(3, 2, 1));
        {
            QFile file(source);
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(modified, QFileDevice::FileModificationTime));
        }
        QVERIFY(FileOps::copy(source, target).ok);
        QCOMPARE(read(target), read(source));
        QCOMPARE(QFileInfo(target).lastModified(), modified);

        // Larger than what is held in memory at a time.
        QByteArray large(9'000'001, Qt::Uninitialized);
        for (qsizetype i = 0; i < large.size(); ++i)
            large[i] = char(i * 31 >> 7);
        const QString film = m_dir.filePath("large.avi");
        write(film, large);
        QVERIFY(FileOps::copy(film, target).ok);
        QVERIFY(read(target) == large);

        // A target that can't be replaced stays as it was, without leftovers next to it.
        write(target, "old");
        const auto files = [&] { return QDir(m_dir.path()).entryList({"copy-*"}, QDir::Files | QDir::Hidden).size(); };
        const auto before = files();
        const HANDLE lock = CreateFileW(reinterpret_cast<LPCWSTR>(target.utf16()), GENERIC_READ, FILE_SHARE_READ,
                                        nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(lock != INVALID_HANDLE_VALUE);
        const FileOps::Result result = FileOps::copy(source, target);
        CloseHandle(lock);
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
        QCOMPARE(read(target), QByteArray("old"));
        QCOMPARE(files(), before);

        QVERIFY(!FileOps::copy(m_dir.filePath("missing.jpg"), target).ok);
        QCOMPARE(read(target), QByteArray("old"));

        // The same file under another name.
        QDir(m_dir.path()).mkpath("real");
        write(m_dir.filePath("real/a.jpg"), jpegOf(sample()));
        QVERIFY(junction(m_dir.filePath("alias"), m_dir.filePath("real")));
        QVERIFY(FileOps::copy(m_dir.filePath("real/a.jpg"), m_dir.filePath("alias/a.jpg")).ok);
        QCOMPARE(read(m_dir.filePath("real/a.jpg")), jpegOf(sample()));
        QVERIFY(QDir().rmdir(m_dir.filePath("alias")));
    }
    void severalPagesAreRecognised()
    {
        const QString path = m_dir.filePath("pages.tif"), single = m_dir.filePath("page.tif");
        const QByteArray data = Samples::twoPageTiff(sample());
        write(path, data);
        QVERIFY(sample().save(single));
        QCOMPARE(ImageDecoder::decode(path).image.size(), sample().size());
        QVERIFY(FileOps::hasSeveralPages(path));
        QVERIFY(!FileOps::hasSeveralPages(single));
        QVERIFY(!FileOps::rotate(path, 1).ok);
        QCOMPARE(read(path), data);
    }
    void deletingBusyFilesDoesNotTakeForever()
    {
        QStringList busy;
        QList<HANDLE> locks;
        for (int i = 0; i < 8; ++i) {
            busy << m_dir.filePath(QString("busy%1.jpg").arg(i));
            write(busy.last(), "x");
            locks << CreateFileW(reinterpret_cast<LPCWSTR>(busy.last().utf16()), GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            QVERIFY(locks.last() != INVALID_HANDLE_VALUE);
        }
        const QString free = m_dir.filePath("free.jpg"), missing = m_dir.filePath("missing.jpg");
        write(free, "x");
        QElapsedTimer timer;
        timer.start();
        const FileOps::Deletion result = FileOps::deletePermanently(busy + QStringList{free, missing});
        QVERIFY2(timer.elapsed() < 3000, qPrintable(QString::number(timer.elapsed())));
        for (const HANDLE lock : std::as_const(locks))
            CloseHandle(lock);
        QCOMPARE(result.failed, busy);
        QCOMPARE(result.removed, QStringList({free, missing}));
        QVERIFY(result.withoutBin.isEmpty());
        QVERIFY(!QFileInfo::exists(free));
        // Nobody can tell whether a file on a missing drive is gone.
        QCOMPARE(FileOps::deletePermanently({m_dir.filePath("no folder/a.jpg")}).failed.size(), 1);
    }
    void networkFoldersHaveNoRecycleBin()
    {
        const QString local = m_dir.filePath("shared.jpg");
        const QString path = Samples::networkPath(local);
        write(local, "x");
        if (!QFileInfo::exists(path))
            QSKIP("The administrative share isn't available.");
        const FileOps::Deletion result = FileOps::moveToTrash({path});
        QCOMPARE(result.withoutBin, QStringList(path));
        QVERIFY(result.removed.isEmpty() && result.failed.isEmpty());
        QVERIFY(QFileInfo::exists(local));
        QCOMPARE(FileOps::deletePermanently({path}).removed.size(), 1);
        QVERIFY(!QFileInfo::exists(local));
    }

    // --- Collection ---

    void damagedDatabaseIsReplaced()
    {
        QDir directory(m_dir.path());
        directory.mkpath("damaged/photos");
        directory.cd("damaged");
        write(directory.filePath("photos/a.jpg"), jpegOf(sample()));
        const QByteArray garbage(5000, 'x');
        write(directory.filePath("library.db"), garbage);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("is damaged and is kept as"));
        {
            PhotoLibrary library(directory.filePath("library.db"), {directory.filePath("photos")});
            library.open();
            QTRY_VERIFY(library.isReady());
            QCOMPARE(library.count(), 1);
            QVERIFY(library.createAlbum("Album", {directory.filePath("photos/a.jpg")}) > 0);
            QCOMPARE(library.albumSummaries().size(), 1);
        }
        {
            PhotoLibrary library(directory.filePath("library.db"), {directory.filePath("photos")});
            QCOMPARE(library.albumSummaries().size(), 1); // survives a restart
        }
        const QStringList kept = directory.entryList({"library.db.damaged-*"}, QDir::Files);
        QCOMPARE(kept.size(), 1);
        QCOMPARE(read(directory.filePath(kept.first())), garbage);
    }
    void changesDuringAScanAreKept()
    {
        QDir directory(m_dir.path());
        directory.mkpath("scan");
        directory.cd("scan");
        const QByteArray jpeg = jpegOf(sample());
        for (int i = 0; i < 800; ++i)
            write(directory.filePath(QString("%1.jpg").arg(i)), jpeg);
        const QString deleted = directory.filePath("0.jpg"), old = directory.filePath("1.jpg"),
                      renamed = directory.filePath("new.jpg");
        PhotoLibrary library(m_dir.filePath("scan.db"), {directory.path()});
        library.open();
        QTest::qSleep(60); // the list of files has been read by now, the files haven't
        QVERIFY(library.isScanning());
        QVERIFY(QFile::remove(deleted));
        library.filesRemoved({deleted});
        QVERIFY(QFile::rename(old, renamed));
        library.fileRenamed(old, renamed);
        library.fileChanged(deleted); // e.g. a rotation that was still being reported
        QTRY_VERIFY_WITH_TIMEOUT(!library.isScanning(), 30000);
        QCOMPARE(library.count(), 799);
        QVERIFY(!library.find(deleted));
        QVERIFY(!library.find(old));
        QVERIFY(library.find(renamed));
        library.fileChanged(deleted);
        QCOMPARE(library.count(), 799);
    }
    void junctionsNeverRepeatPhotos()
    {
        QDir directory(m_dir.path());
        directory.mkpath("loop/inner");
        directory.mkpath("elsewhere");
        const QByteArray jpeg = jpegOf(sample());
        write(m_dir.filePath("loop/a.jpg"), jpeg);
        write(m_dir.filePath("loop/inner/b.jpg"), jpeg);
        write(m_dir.filePath("elsewhere/c.jpg"), jpeg);
        const QStringList links{m_dir.filePath("loop/inner/up"), m_dir.filePath("loop/other")};
        QVERIFY(junction(links[0], m_dir.filePath("loop")));
        QVERIFY(junction(links[1], m_dir.filePath("elsewhere")));
        PhotoLibrary library(m_dir.filePath("loop.db"), {m_dir.filePath("loop")});
        library.open();
        QTRY_VERIFY(library.isReady());
        for (const QString &link : links)
            QVERIFY(QDir().rmdir(link)); // before anything cleans up through them
        QCOMPARE(library.count(), 3); // a junction to another folder is followed
        QVERIFY(library.find(m_dir.filePath("loop/other/c.jpg")));
    }

    // --- Videos ---

    void quittingDoesNotWaitForVideos()
    {
        // The first video needs the GUI thread, which in turn waits for the reader when the program ends.
        const std::unique_ptr<QThread> reader(QThread::create([this] { VideoFile::read(film(), VideoFile::Frame::Typical); }));
        reader->start();
        QThread::msleep(50);
        VideoFile::stop();
        QElapsedTimer timer;
        timer.start();
        reader->wait();
        QVERIFY2(timer.elapsed() < 1000, qPrintable(QString::number(timer.elapsed())));
        VideoFile::start(false);
        // The request of that reader is still waiting for the GUI thread, which mustn't wait for it as well.
        QCOMPARE(VideoFile::read(film(), VideoFile::Frame::None).duration, 3000);
    }
    void videosAreRecognised()
    {
        QByteArray stream(188 * 30, '\0');
        for (int i = 0; i < stream.size(); i += 188)
            stream[i] = 0x47;
        const QDir directory(m_dir.path());
        write(directory.filePath("stream.ts"), stream);
        write(directory.filePath("camera.mts"), QByteArray(4, '\0') + stream);
        write(directory.filePath("source.ts"), QByteArray("export const GRID = 47; // GGG\n").repeated(200));
        write(directory.filePath("translation.ts"), "<?xml version=\"1.0\"?><!DOCTYPE TS><TS/>");
        write(directory.filePath("empty.ts"), {});
        write(directory.filePath("no suffix"), QByteArray("RIFF\0\0\0\0AVI LIST", 16) + QByteArray(100, ' '));
        write(directory.filePath("iphone.unknown"), QByteArray("\0\0\0\x14" "ftypqt  \0\0\0\0qt  ", 20) + QByteArray(100, '\0'));
        write(directory.filePath("photo.unknown"), QByteArray("\0\0\0\x14" "ftypheic\0\0\0\0mif1", 20) + QByteArray(100, '\0'));
        write(directory.filePath("text.unknown"), "Hello");
        for (const char *name : {"stream.ts", "camera.mts", "a.mp4", "a.MKV", "a.webm", "a.flv", "a.rmvb", "a.vob"})
            QVERIFY2(Formats::isVideo(directory.filePath(name)) && Formats::isSupported(directory.filePath(name)), name);
        for (const char *name : {"source.ts", "translation.ts", "empty.ts", "missing.ts", "a.jpg", "a.gif", "a.mp3", "a.txt"})
            QVERIFY2(!Formats::isVideo(directory.filePath(name)) && !Formats::opensAsVideo(directory.filePath(name)), name);
        for (const char *name : {"no suffix", "iphone.unknown"})
            QVERIFY2(!Formats::isSupported(directory.filePath(name)) && Formats::opensAsVideo(directory.filePath(name)), name);
        for (const char *name : {"photo.unknown", "text.unknown"})
            QVERIFY2(!Formats::opensAsVideo(directory.filePath(name)), name);
    }
    void videoIsRead()
    {
        const VideoInfo info = VideoFile::read(film(), VideoFile::Frame::Typical);
        QVERIFY2(info.error.isEmpty(), qPrintable(info.error));
        QCOMPARE(info.size, QSize(320, 180));
        QCOMPARE(info.duration, 3000);
        QCOMPARE(info.frameRate, 25.0);
        QVERIFY2(!info.videoCodec.isEmpty() && !info.audioCodec.isEmpty(), qPrintable(info.videoCodec + '/' + info.audioCodec));
        QCOMPARE(info.frame.size(), QSize(320, 180));
        QVERIFY(!info.frame.allGray());
        // A name that says nothing about the content.
        const QString other = m_dir.filePath(QString::fromUtf8("Фільм #1 100%.mp4"));
        QVERIFY(QFile::copy(film(), other));
        QCOMPARE(VideoFile::read(other, VideoFile::Frame::None).duration, 3000);
    }
    void videosWithoutLengthOrSquarePixels()
    {
        const QString recording = m_dir.filePath("recording.webm");
        Samples::writeRecording(recording, {160, 120}, 25, 40, {240, 120});
        for (const auto wanted : {VideoFile::Frame::None, VideoFile::Frame::Typical}) {
            const VideoInfo info = VideoFile::read(recording, wanted);
            QVERIFY2(info.error.isEmpty(), qPrintable(info.error));
            QCOMPARE(info.duration, 0);
            QCOMPARE(info.size, QSize(240, 120)); // as it is shown
            QCOMPARE(info.frame.isNull(), wanted == VideoFile::Frame::None);
        }
    }
    void closingDuringAScanLosesNothing()
    {
        QDir directory(m_dir.path());
        directory.mkpath("films");
        constexpr int Count = 60;
        for (int i = 0; i < Count; ++i)
            QVERIFY(QFile::copy(film(), directory.filePath(QString("films/%1.avi").arg(i))));
        const QString file = directory.filePath("films.db");
        {
            PhotoLibrary library(file, {directory.filePath("films")});
            library.open();
            QTest::qWait(150);
            QVERIFY(library.isScanning());
            VideoFile::stop();
        }
        VideoFile::start(false);
        PhotoLibrary library(file, {directory.filePath("films")});
        library.open();
        QTRY_VERIFY_WITH_TIMEOUT(library.isReady() && !library.isScanning(), 20000);
        QCOMPARE(library.count(), Count);
        for (const PhotoInfo &video : library.photos())
            QVERIFY2(video.duration == 3000 && video.size == QSize(320, 180), qPrintable(video.path));

        // A video that has been replaced is read without holding up the caller.
        const QString changed = directory.filePath("films/7.avi");
        Samples::writeFilm(changed, {160, 90}, 1);
        library.fileChanged(changed);
        QTRY_COMPARE(library.find(changed)->duration, 1000);
        QCOMPARE(library.find(changed)->size, QSize(160, 90));
    }
    void videosAreReadSideBySide()
    {
        // The player itself needs a thread of the global pool, which must not run out of them.
        QElapsedTimer timer;
        timer.start();
        const QList<int> results = QtConcurrent::blockingMapped(QList<int>(40, 0), [this](int) {
            return int(VideoFile::read(film(), VideoFile::Frame::None).duration);
        });
        QCOMPARE(results, QList<int>(40, 3000));
        QVERIFY2(timer.elapsed() < 6000, qPrintable(QString::number(timer.elapsed())));
    }
    void brokenVideosAreHarmless()
    {
        const QByteArray whole = read(film());
        write(m_dir.filePath("text.mp4"), "This is not a video.");
        write(m_dir.filePath("empty.mkv"), {});
        write(m_dir.filePath("cut.avi"), whole.left(whole.size() / 3));
        QByteArray damaged = whole;
        for (qsizetype i = 6000; i < damaged.size(); i += 97)
            damaged[i] = char(i);
        write(m_dir.filePath("damaged.avi"), damaged);
        for (const char *name : {"text.mp4", "empty.mkv", "missing.mp4"}) {
            const VideoInfo info = VideoFile::read(m_dir.filePath(name), VideoFile::Frame::Typical);
            QVERIFY2(!info.error.isEmpty() && info.frame.isNull() && info.size.isEmpty(), name);
        }
        QCOMPARE(VideoFile::read(m_dir.filePath("cut.avi"), VideoFile::Frame::Typical).size, QSize(320, 180));
        VideoFile::read(m_dir.filePath("damaged.avi"), VideoFile::Frame::Typical);
    }
    void timesAreReadable()
    {
        QCOMPARE(VideoFile::timeText(-5), "0:00");
        QCOMPARE(VideoFile::timeText(7999), "0:07");
        QCOMPARE(VideoFile::timeText(754000), "12:34");
        QCOMPARE(VideoFile::timeText(3600000), "1:00:00");
        QCOMPARE(VideoFile::timeText(37230000), "10:20:30");
    }
    void indexOfTheFirstVersionIsExtended()
    {
        QDir directory(m_dir.path());
        directory.mkpath("mixed");
        const QString photo = directory.filePath("mixed/a.jpg"), video = directory.filePath("mixed/b.avi");
        write(photo, jpegOf(sample()));
        QVERIFY(QFile::copy(film(), video));
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "old");
            db.setDatabaseName(directory.filePath("old.db"));
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec("CREATE TABLE photos (path TEXT PRIMARY KEY COLLATE NOCASE, size INTEGER, modified INTEGER, "
                               "taken INTEGER, width INTEGER, height INTEGER) WITHOUT ROWID"));
            query.prepare("INSERT INTO photos (path, size, modified, taken, width, height) VALUES (?, ?, ?, 5, 160, 96)");
            query.addBindValue(photo);
            query.addBindValue(QFileInfo(photo).size());
            query.addBindValue(QFileInfo(photo).lastModified().toMSecsSinceEpoch());
            QVERIFY(query.exec());
        }
        QSqlDatabase::removeDatabase("old");
        for (int start = 0; start < 2; ++start) {
            PhotoLibrary library(directory.filePath("old.db"), {directory.filePath("mixed")});
            library.open();
            QTRY_VERIFY(library.isReady());
            QCOMPARE(library.count(), 2);
            QCOMPARE(library.find(photo)->taken, 5); // the entry was used, the file wasn't read again
            QVERIFY(!library.find(photo)->isVideo());
            QCOMPARE(library.find(video)->duration, 3000);
            QCOMPARE(library.find(video)->size, QSize(320, 180));
            const QVariantMap folder = library.folders({}).first().toMap();
            QCOMPARE(folder["count"].toInt(), 2);
            QCOMPARE(folder["videos"].toInt(), 1);
        }
    }

    // --- Index ---

    void indexOfADisconnectedDriveIsKept()
    {
        QDir directory(m_dir.path());
        directory.mkpath("drive");
        write(directory.filePath("drive/a.jpg"), jpegOf(sample()));
        const QString file = directory.filePath("drive.db");
        const auto scan = [&] {
            PhotoLibrary library(file, {directory.filePath("drive")});
            library.open();
            if (!QTest::qWaitFor([&] { return library.isReady() && !library.isScanning(); }))
                return -1;
            return int(library.count());
        };
        QCOMPARE(scan(), 1);
        QVERIFY(directory.rename("drive", "unplugged"));
        QCOMPARE(scan(), 0);
        QCOMPARE(Database(file).photos().size(), 1);
        QVERIFY(directory.rename("unplugged", "drive"));
        QCOMPARE(scan(), 1);
        QVERIFY(QFile::remove(directory.filePath("drive/a.jpg")));
        QCOMPARE(scan(), 0);
        QCOMPARE(Database(file).photos().size(), 0);
    }

    // --- Crop ---

    // SQLite ignores the case of Latin letters only.
    void caseOfForeignLettersIsIgnored()
    {
        QDir directory(m_dir.path());
        directory.mkpath("case");
        const QString file = directory.filePath("case.db"), photos = directory.filePath("case");
        const QString summer = photos + QString::fromUtf8("/Літо.jpg"), shouted = photos + QString::fromUtf8("/ЛІТО.jpg"),
                      winter = photos + QString::fromUtf8("/Зима.jpg"), whispered = photos + QString::fromUtf8("/зима.jpg");
        write(summer, jpegOf(sample()));
        {
            PhotoLibrary library(file, {photos});
            library.open();
            library.setFavorite({summer}, true);
            const qint64 album = library.createAlbum("A", {summer});
            library.addToAlbum(album, {shouted});
            QCOMPARE(library.albumPaths(album), QStringList{summer});
            library.setFavorite({shouted}, false);
            QVERIFY(!library.isFavorite(summer));
            QTRY_VERIFY(library.isReady() && !library.isScanning());
        }
        {
            PhotoLibrary library(file, {photos});
            QVERIFY(!library.isFavorite(summer)); // also after a restart
            const qint64 album = library.albumSummaries().first().toMap()["id"].toLongLong();
            library.setFavorite({summer}, true);
            library.fileRenamed(shouted, winter);
            QVERIFY(library.isFavorite(winter));
            QVERIFY(!library.isFavorite(summer));
            QCOMPARE(library.albumPaths(album), QStringList{winter});
            library.removeFromAlbum(album, {whispered});
            QCOMPARE(library.albumPaths(album), QStringList());
        }
        // Another program changes nothing but the case.
        const auto scan = [&] {
            PhotoLibrary library(file, {photos});
            library.open();
            QTRY_VERIFY(library.isReady() && !library.isScanning());
        };
        scan();
        QVERIFY(QFile::rename(summer, shouted));
        scan();
        const QList<PhotoInfo> known = Database(file).photos();
        QCOMPARE(known.size(), 1);
        QCOMPARE(known.first().path, shouted);
    }
    void changedPhotosStayDuringAScan()
    {
        QDir directory(m_dir.path());
        directory.mkpath("touched");
        constexpr int Count = 260;
        const QString file = directory.filePath("touched.db");
        QList<PhotoInfo> known;
        for (int i = 0; i < Count; ++i) {
            const QString path = directory.filePath(QString("touched/%1.avi").arg(i));
            QVERIFY(QFile::copy(film(), path));
            known << PhotoLibrary::basicInfo(path);
            known.last().size = {320, 180};
            known.last().modified -= 60000;
        }
        Database(file).savePhotos(known);
        PhotoLibrary library(file, {directory.filePath("touched")});
        QList<qsizetype> counts;
        connect(&library, &PhotoLibrary::photosChanged, this, [&] { counts << library.count(); });
        library.open();
        QTRY_VERIFY_WITH_TIMEOUT(library.isReady() && !library.isScanning(), 30000);
        QVERIFY(counts.size() > 2); // first what was known, then at least one intermediate result
        QCOMPARE(QSet<qsizetype>(counts.cbegin(), counts.cend()), QSet<qsizetype>{Count});
        for (const PhotoInfo &video : library.photos())
            QCOMPARE(video.duration, 3000);
    }
    // Photos that only Windows can read are saved as something that everybody can.
    void opaquePicturesFromWindows()
    {
        const QString opaque = m_dir.filePath("opaque.jxr"), translucent = m_dir.filePath("translucent.jxr");
        QVERIFY(Samples::writeWithWindows(opaque, sample()));
        const QImage read = ImageDecoder::decode(opaque).image;
        QVERIFY(similar(read, sample()));
        QVERIFY(!read.hasAlphaChannel());
        QCOMPARE(QFileInfo(FileOps::copyName(opaque, read.hasAlphaChannel())).fileName(), "opaque (2).jpg");

        QImage hole = sample().convertToFormat(QImage::Format_ARGB32);
        hole.setPixelColor(hole.width() - 1, hole.height() - 1, Qt::transparent);
        QVERIFY(Samples::writeWithWindows(translucent, hole));
        QVERIFY(ImageDecoder::decode(translucent).image.hasAlphaChannel());
    }
    void rotatingKeepsALosslessPicture()
    {
        const QString path = m_dir.filePath("lossless.webp");
        const QImage picture = Samples::landscape({200, 120}, 3);
        QVERIFY(picture.save(path, "webp", 100));
        QCOMPARE(ImageDecoder::decode(path).image, ImageDecoder::toDisplayFormat(picture));
        for (int i = 0; i < 4; ++i)
            QVERIFY(FileOps::rotate(path, 1).ok);
        QCOMPARE(ImageDecoder::decode(path).image, ImageDecoder::toDisplayFormat(picture));
        // Others must not grow to many times their size.
        QVERIFY(Samples::landscape({1200, 800}, 3).save(path, "webp", 80));
        const qint64 before = QFileInfo(path).size();
        QVERIFY(FileOps::rotate(path, 1).ok);
        QVERIFY(QFileInfo(path).size() < before * 4);
    }
    // The viewer recognises videos by what is in them, so everything else has to as well.
    void videosWithUnusualNames()
    {
        const QString path = m_dir.filePath("film.recording");
        QVERIFY(QFile::copy(film(), path));
        QVERIFY(Formats::opensAsVideo(path));
        const PhotoInfo info = PhotoLibrary::readInfo(path);
        QVERIFY(info.isVideo());
        QCOMPARE(info.duration, 3000);
        QVERIFY(!Thumbnailer::create(path, 192).isNull());
    }
    void cropStaysInsideThePicture()
    {
        CropGeometry crop(QSizeF(4000, 3000));
        QVERIFY(crop.isFull());
        for (double angle = -45; angle <= 45; angle += 7.5) {
            crop.setAngle(angle);
            QVERIFY(crop.contains(crop.rect()));
            QVERIFY(crop.rect().width() > 500);
        }
        crop.setAngle(0);
        QVERIFY(crop.isFull()); // straightening back restores the frame

        crop.setAngle(12);
        for (int i = 0; i < 200; ++i) {
            crop.resize(1 + i % 15, std::sin(i) * 700, std::cos(i * 1.7) * 700);
            crop.move(std::cos(i) * 500, std::sin(i * 2.3) * 500);
            QVERIFY(crop.contains(crop.rect()));
            QVERIFY(crop.rect().width() > 1 && crop.rect().height() > 1);
        }
    }
    void aspectRatioIsKept()
    {
        CropGeometry crop(QSizeF(4000, 3000));
        crop.setAspect(1);
        QVERIFY(std::abs(crop.rect().width() - 3000) < 0.01 && std::abs(crop.rect().height() - 3000) < 0.01);
        crop.resize(CropGeometry::Right | CropGeometry::Bottom, -500, -100);
        QVERIFY(std::abs(crop.rect().width() - crop.rect().height()) < 0.01);
        QVERIFY(QLineF(crop.rect().topLeft(), QPointF(-1500, -1500)).length() < 0.01);
        crop.setAspect(16.0 / 9);
        crop.rotateClockwise();
        QVERIFY(std::abs(crop.rect().height() / crop.rect().width() - 16.0 / 9) < 0.001);
        QCOMPARE(crop.pictureSize(), QSizeF(3000, 4000));
    }
    void fourRotationsRestoreTheCrop()
    {
        CropGeometry crop(QSizeF(400, 300));
        crop.resize(CropGeometry::Left | CropGeometry::Top, 50, 20);
        const CropGeometry before = crop;
        for (int i = 0; i < 4; ++i)
            crop.rotateClockwise();
        QCOMPARE(crop.rect(), before.rect());
        crop.flipHorizontally();
        crop.flipHorizontally();
        QCOMPARE(crop.rect(), before.rect());
    }

    // --- Adjustments ---

    void neutralSettingsChangeNothing()
    {
        const QImage image = sample();
        QCOMPARE(Adjustments::apply(image, {}, {}), image);
    }
    void tonesMoveInTheRightDirection()
    {
        QImage grey(64, 64, QImage::Format_RGB32);
        grey.fill(QColor(110, 110, 110));
        const auto applied = [&](auto set) {
            ToneSettings settings;
            set(settings);
            return Adjustments::apply(grey, settings, {}).pixelColor(32, 32);
        };
        QVERIFY(applied([](ToneSettings &s) { s.light = 0.5; }).value() > 120);
        QVERIFY(applied([](ToneSettings &s) { s.light = -0.5; }).value() < 100);
        QVERIFY(applied([](ToneSettings &s) { s.exposure = 0.5; }).value() > 120);
        QVERIFY(applied([](ToneSettings &s) { s.shadows = 1; }).value() > 112);
        const QColor warm = applied([](ToneSettings &s) { s.warmth = 1; });
        QVERIFY(warm.red() > warm.blue() + 20);
        const QColor magenta = applied([](ToneSettings &s) { s.tint = 1; });
        QVERIFY(magenta.green() < magenta.red());
    }
    void blackAndWhiteFilterRemovesColour()
    {
        ToneSettings settings;
        settings.filter = int(Adjustments::filterNames().indexOf("Noir"));
        QVERIFY(settings.filter > 0);
        const QImage result = Adjustments::apply(sample(), settings, {});
        for (const QPoint point : {QPoint(5, 5), QPoint(60, 60), QPoint(130, 60)})
            QVERIFY(result.pixelColor(point).saturation() <= 2);
    }
    void vignetteDarkensOnlyTheCorners()
    {
        QImage grey(200, 200, QImage::Format_RGB32);
        grey.fill(QColor(150, 150, 150));
        ToneSettings settings;
        settings.vignette = 1;
        const QImage result = Adjustments::apply(grey, settings, {});
        QCOMPARE(result.pixelColor(100, 100).value(), 150);
        QVERIFY(result.pixelColor(2, 2).value() < 80);
    }
    void spotIsReplacedByItsSurroundings()
    {
        QImage image(200, 200, QImage::Format_RGB32);
        image.fill(QColor(180, 160, 140));
        for (int y = 95; y < 106; ++y) {
            for (int x = 95; x < 106; ++x)
                image.setPixelColor(x, y, Qt::black);
        }
        const QImage result = Adjustments::retouched(image, {{Retouch::SpotFix, {100.5, 100.5}, 14}});
        QCOMPARE(result.pixelColor(100, 100), QColor(180, 160, 140));
        QCOMPARE(result.pixelColor(20, 20), QColor(180, 160, 140));
    }
    void spotInATranslucentPicture()
    {
        QImage image(200, 200, QImage::Format_ARGB32);
        image.fill(QColor(200, 100, 40, 128));
        for (int y = 95; y < 106; ++y) {
            for (int x = 95; x < 106; ++x)
                image.setPixelColor(x, y, QColor(0, 0, 0, 128));
        }
        const QImage premultiplied = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        const QImage result = Adjustments::retouched(premultiplied, {{Retouch::SpotFix, {100.5, 100.5}, 14}});
        QCOMPARE(result.pixel(100, 100), result.pixel(20, 20));
        QCOMPARE(result.pixel(20, 20), premultiplied.pixel(20, 20));
    }
    void redEyeTurnsDark()
    {
        QImage image(60, 60, QImage::Format_RGB32);
        image.fill(QColor(210, 170, 150));
        for (int y = 20; y < 40; ++y) {
            for (int x = 20; x < 40; ++x)
                image.setPixelColor(x, y, QColor(200, 30, 40));
        }
        const QImage result = Adjustments::retouched(image, {{Retouch::RedEye, {30, 30}, 16}});
        QVERIFY(result.pixelColor(30, 30).red() < 60);
        QCOMPARE(result.pixelColor(30, 17), QColor(210, 170, 150)); // skin stays
    }

    // In a package from the Microsoft Store the manifest says which files the program opens.
    void packageDeclaresTheFormats()
    {
        QFile file(QStringLiteral(PACKAGE_FOLDER "/AppxManifest.xml"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QHash<QString, QSet<QString>> declared;
        QString group;
        QXmlStreamReader xml(&file);
        while (!xml.atEnd()) {
            if (xml.readNext() != QXmlStreamReader::StartElement)
                continue;
            if (xml.name() == u"FileTypeAssociation")
                group = xml.attributes().value("Name").toString();
            if (xml.name() != u"FileType")
                continue;
            const QString suffix = xml.readElementText();
            QVERIFY2(suffix.startsWith('.') && suffix == suffix.toLower(), qPrintable(suffix));
            QVERIFY2(!declared[group].contains(suffix.mid(1)), qPrintable(suffix + " twice"));
            declared[group].insert(suffix.mid(1));
        }
        QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));

        const auto listed = [](const QSet<QString> &set) { return QStringList(set.begin(), set.end()).join(' '); };
        const QSet<QString> pictures = declared.value("picture"), videos = declared.value("video");
        QCOMPARE(listed(Formats::videos() - videos), QString());
        QCOMPARE(listed(videos - Formats::videos()), QString());
        // Installed codecs add more pictures than those that Windows and Qt open everywhere.
        QSet<QString> everywhere;
        for (const QByteArray &format : QImageReader::supportedImageFormats())
            everywhere.insert(QString::fromLatin1(format).toLower());
        QCOMPARE(listed((Formats::pictures() & everywhere) - pictures), QString());
        QCOMPARE(listed(pictures & videos), QString());
        QVERIFY(WindowsShell::packageDataFolder().isEmpty()); // the test isn't in a package
        if (const QSet<QString> more = Formats::pictures() - pictures; !more.isEmpty())
            qInfo() << "Only on this computer:" << listed(more);
        if (const QSet<QString> missing = pictures - Formats::pictures(); !missing.isEmpty())
            qInfo() << "Needs a codec that isn't installed here:" << listed(missing);
    }

private:
    static void write(const QString &path, const QByteArray &data)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(data);
    }
    QString film() const { return m_dir.filePath("film.avi"); }
    static QByteArray read(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    static bool junction(const QString &link, const QString &target)
    {
        QProcess process;
        process.start("cmd", {"/c", "mklink", "/J", QDir::toNativeSeparators(link), QDir::toNativeSeparators(target)});
        return process.waitForFinished() && process.exitCode() == 0;
    }

    QTemporaryDir m_dir;
};

QTEST_MAIN(CoreTest)
#include "tst_core.moc"
