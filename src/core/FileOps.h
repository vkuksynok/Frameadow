#pragma once

#include <QImage>
#include <QString>
#include <QStringList>

#include <functional>

// File modifications. Every function writes to a temporary file first and replaces the original
// only when that succeeded, so a failure never damages a photo.
namespace FileOps {

struct Result
{
    bool ok = false;
    QString path;  // the file that was written
    QString error; // localised, when !ok
};

// Turns the photo clockwise. JPEG files are not re-encoded: only their orientation tag changes.
Result rotate(const QString &path, int quarterTurns);

// Saves an edited picture. The format follows the suffix of `target`; `original` supplies metadata.
Result save(const QImage &image, const QString &target, const QString &original, int quality = 95);

// Copies a file as it is. An existing target is only replaced once the copy is complete.
Result copy(const QString &source, const QString &target);

// Only the first page of such a picture is shown, so saving over the file would lose the others.
bool hasSeveralPages(const QString &path);

struct Deletion
{
    QStringList removed;    // including files that were gone already
    QStringList failed;
    QStringList withoutBin; // on a drive without a Recycle Bin: these can only be deleted for good
};
Deletion moveToTrash(const QStringList &paths);
Deletion deletePermanently(const QStringList &paths);

// Repeats an operation for up to a second while another reader, often our own background work,
// still has the file open.
bool retryWhileBusy(const std::function<bool()> &operation);

// "photo.jpg" → "photo (2).jpg", or the next free number; adjusts the suffix to a writable format.
QString copyName(const QString &path, bool needsAlpha = false);

} // namespace FileOps
