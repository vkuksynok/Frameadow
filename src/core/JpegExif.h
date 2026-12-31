#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QSize>
#include <QString>

// Minimal EXIF access for JPEG files: enough to rotate a photo without re-encoding it,
// to read the capture date quickly, and to carry metadata over to edited copies.
namespace JpegExif {

struct Info
{
    bool valid = false;  // the file is a readable JPEG
    QSize size;          // stored size, before orientation is applied
    int orientation = 1; // EXIF orientation, 1…8
    QDateTime taken;     // local time without a zone, as cameras write it
};

Info read(const QString &path);
Info parse(const QByteArray &jpeg);

// Sets the orientation tag, adding an EXIF block or tag when there is none.
bool setOrientation(QByteArray &jpeg, int orientation);

// Orientation that results from turning the displayed picture 90° clockwise `quarterTurns` times.
int rotated(int orientation, int quarterTurns);

// APP1 payload ("Exif\0\0" + TIFF data), or an empty array.
QByteArray extractExif(const QByteArray &jpeg);
// The payload made fit for an edited copy: upright orientation and no stale thumbnail.
QByteArray normalizedExif(QByteArray exif);
QByteArray withExif(const QByteArray &jpeg, const QByteArray &exif);

} // namespace JpegExif
