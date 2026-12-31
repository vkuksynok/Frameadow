#include "FileOps.h"
#include "Formats.h"
#include "JpegExif.h"

#include <QBuffer>
#include <QColorSpace>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThread>
#include <QtEndian>

#include <filesystem>

#include <windows.h>

namespace {

struct Text
{
    Q_DECLARE_TR_FUNCTIONS(FileOps)
};

FileOps::Result failure(const QString &message) { return {false, {}, message}; }

QByteArray writerFormat(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (Formats::isJpeg(path))
        return "jpeg";
    if (suffix == "dib")
        return "bmp";
    if (suffix == "tif")
        return "tiff";
    return suffix.toLatin1();
}

FileOps::Result writeFile(const QString &path, const std::function<bool(QFileDevice &)> &write)
{
    // The collection falls back to the creation date, which has to survive the replacement.
    const QDateTime created = QFileInfo(path).birthTime();
    const QFileInfo target(path);
    if (target.exists() && !target.isWritable())
        return failure(Text::tr("\"%1\" is read-only.").arg(target.fileName()));
    QString error;
    bool written = false;
    FileOps::retryWhileBusy([&] {
        QSaveFile file(path);
        const bool opened = file.open(QIODevice::WriteOnly), complete = opened && write(file);
        written = complete && file.commit();
        if (!written)
            error = file.errorString();
        return written || (opened && !complete); // a full disk doesn't become empty by waiting
    });
    if (!written)
        return failure(Text::tr("Couldn't save \"%1\": %2").arg(target.fileName(), error));
    if (created.isValid()) {
        QFile file(path);
        if (file.open(QIODevice::ReadWrite | QIODevice::ExistingOnly))
            file.setFileTime(created, QFileDevice::FileBirthTime);
    }
    return {true, path, {}};
}

FileOps::Result writeFile(const QString &path, const QByteArray &data)
{
    return writeFile(path, [&](QFileDevice &file) { return file.write(data) == data.size(); });
}

bool isLosslessWebp(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.read(4) != "RIFF" || !file.seek(8) || file.read(4) != "WEBP")
        return false;
    // The picture is one of the first chunks, after the colour profile for example.
    for (int i = 0; i < 16; ++i) {
        const QByteArray header = file.read(8);
        if (header.size() < 8 || header.startsWith("VP8 "))
            return false;
        if (header.startsWith("VP8L"))
            return true;
        const quint32 size = qFromLittleEndian<quint32>(header.constData() + 4);
        if (!file.seek(file.pos() + size + size % 2))
            return false;
    }
    return false;
}

// Whether the file itself could be deleted right now, i.e. nothing holds it open or protects it.
bool isDeletable(const QString &path)
{
    const std::wstring native = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()).toStdWString();
    const HANDLE file = CreateFileW(native.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    CloseHandle(file);
    return true;
}

// Memory cards, USB sticks and network folders have none.
bool isOnFixedDrive(const QString &path)
{
    const std::wstring native = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()).toStdWString();
    wchar_t root[MAX_PATH + 1] = {};
    return !GetVolumePathNameW(native.c_str(), root, MAX_PATH) || GetDriveTypeW(root) == DRIVE_FIXED;
}

// Files may be busy for a moment. All of them share the time that is spent on waiting, so that
// a hundred locked files don't take a hundred times as long as one.
FileOps::Deletion deleteFiles(const QStringList &paths, const std::function<bool(const QString &)> &remove,
                              bool toTrash)
{
    constexpr int Patience = 1000; // ms
    FileOps::Deletion result;
    QStringList left;
    for (const QString &path : paths) {
        if (remove(path) || (!QFileInfo::exists(path) && QFileInfo::exists(QFileInfo(path).absolutePath())))
            result.removed << path;
        else if (toTrash && isDeletable(path) && !isOnFixedDrive(path))
            result.withoutBin << path;
        else
            left << path;
    }
    QElapsedTimer waiting;
    waiting.start();
    while (!left.isEmpty() && waiting.elapsed() < Patience) {
        QThread::msleep(80);
        left.removeIf([&](const QString &path) {
            if (waiting.elapsed() >= Patience || !isDeletable(path) || !remove(path))
                return false;
            result.removed << path;
            return true;
        });
    }
    for (const QString &path : std::as_const(left))
        (toTrash && isDeletable(path) ? result.withoutBin : result.failed) << path;
    return result;
}

} // namespace

FileOps::Deletion FileOps::moveToTrash(const QStringList &paths)
{
    return deleteFiles(paths, [](const QString &path) { return QFile::moveToTrash(path); }, true);
}

FileOps::Deletion FileOps::deletePermanently(const QStringList &paths)
{
    return deleteFiles(paths, [](const QString &path) { return QFile::remove(path); }, false);
}

FileOps::Result FileOps::copy(const QString &source, const QString &target)
{
    // The same file under another name, e.g. through a link.
    std::error_code ignored;
    if (std::filesystem::equivalent(QFileInfo(source).filesystemFilePath(), QFileInfo(target).filesystemFilePath(), ignored))
        return {true, target, {}};
    QFile file(source);
    const auto unreadable = [&] {
        return failure(Text::tr("Couldn't open \"%1\": %2").arg(QFileInfo(source).fileName(), file.errorString()));
    };
    if (!file.open(QIODevice::ReadOnly))
        return unreadable();
    const QDateTime modified = file.fileTime(QFileDevice::FileModificationTime);
    // Before a long copy is made in vain.
    if (QFileInfo::exists(target) && !retryWhileBusy([&] { return isDeletable(target); }))
        return failure(Text::tr("Couldn't save \"%1\": %2")
                           .arg(QFileInfo(target).fileName(), qt_error_string(ERROR_SHARING_VIOLATION).trimmed()));
    // A video may be larger than the memory.
    const Result result = writeFile(target, [&](QFileDevice &copy) {
        QByteArray part(4 << 20, Qt::Uninitialized);
        qint64 count = 0;
        file.seek(0);
        while ((count = file.read(part.data(), part.size())) > 0) {
            if (copy.write(part.constData(), count) != count)
                return false;
        }
        return count == 0;
    });
    if (!result.ok && file.error() != QFileDevice::NoError)
        return unreadable();
    if (result.ok && modified.isValid()) {
        QFile copy(target);
        if (copy.open(QIODevice::ReadWrite | QIODevice::ExistingOnly))
            copy.setFileTime(modified, QFileDevice::FileModificationTime);
    }
    return result;
}

bool FileOps::hasSeveralPages(const QString &path)
{
    QImageReader reader(path);
    reader.setDecideFormatFromContent(true);
    return reader.imageCount() > 1;
}

bool FileOps::retryWhileBusy(const std::function<bool()> &operation)
{
    for (int attempt = 0; attempt < 12; ++attempt) {
        if (operation())
            return true;
        QThread::msleep(80);
    }
    return false;
}

FileOps::Result FileOps::rotate(const QString &path, int quarterTurns)
{
    const QString name = QFileInfo(path).fileName();
    if (Formats::isJpeg(path)) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return failure(Text::tr("Couldn't open \"%1\": %2").arg(name, file.errorString()));
        QByteArray data = file.readAll();
        file.close();
        const int current = JpegExif::parse(data).orientation;
        if (JpegExif::setOrientation(data, JpegExif::rotated(current, quarterTurns)))
            return writeFile(path, data);
        // Not a real JPEG or damaged metadata: fall through and re-encode.
    }

    QImage image;
    {
        QImageReader reader(path); // keeps the file open, so it has to be gone before saving
        reader.setAutoTransform(true);
        reader.setDecideFormatFromContent(true);
        if (reader.imageCount() > 1)
            return failure(Text::tr("\"%1\" contains several pages and can't be rotated.").arg(name));
        image = reader.read();
        if (image.isNull())
            return failure(Text::tr("Couldn't open \"%1\": %2").arg(name, reader.errorString()));
    }
    return save(image.transformed(QTransform().rotate(90 * quarterTurns)), path, path);
}

FileOps::Result FileOps::save(const QImage &image, const QString &target, const QString &original,
                              int quality)
{
    const QByteArray format = writerFormat(target);
    if (!QImageWriter::supportedImageFormats().contains(format))
        return failure(Text::tr("Files of type \"%1\" can't be saved.").arg(QFileInfo(target).suffix()));

    QImage picture = image;
    if (format == "jpeg" && picture.hasAlphaChannel()) {
        QImage opaque(picture.size(), QImage::Format_RGB32);
        opaque.fill(Qt::white);
        QPainter painter(&opaque);
        painter.drawImage(0, 0, picture);
        painter.end();
        opaque.setColorSpace(picture.colorSpace());
        picture = opaque;
    }

    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, format);
    if (format == "jpeg" || format == "webp")
        writer.setQuality(format == "webp" && isLosslessWebp(original) ? 100 : quality); // 100 stands for lossless
    if (format == "jpeg")
        writer.setOptimizedWrite(true);
    if (format == "tiff")
        writer.setCompression(1); // LZW
    if (!writer.write(picture))
        return failure(Text::tr("Couldn't save \"%1\": %2").arg(QFileInfo(target).fileName(), writer.errorString()));
    buffer.close();

    if (format == "jpeg" && Formats::isJpeg(original)) {
        QFile source(original);
        if (source.open(QIODevice::ReadOnly))
            data = JpegExif::withExif(data, JpegExif::normalizedExif(JpegExif::extractExif(source.readAll())));
    }
    return writeFile(target, data);
}

QString FileOps::copyName(const QString &path, bool needsAlpha)
{
    const QFileInfo file(path);
    static const QRegularExpression numbered(QStringLiteral(R"(^(.*) \(\d+\)$)"));
    QString base = file.completeBaseName();
    if (const auto match = numbered.match(base); match.hasMatch())
        base = match.captured(1);
    QString suffix = file.suffix();
    if (!Formats::isWritable(path))
        suffix = needsAlpha ? "png" : "jpg";

    const QDir directory = file.absoluteDir();
    for (int number = 2;; ++number) {
        const QString candidate =
            directory.filePath(QStringLiteral("%1 (%2).%3").arg(base).arg(number).arg(suffix));
        if (!QFileInfo::exists(candidate))
            return candidate;
    }
}
