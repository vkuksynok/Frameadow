#pragma once

#include <QSet>
#include <QString>
#include <QStringList>

namespace Formats {

// Lower-case suffixes of all pictures that Qt or an installed Windows codec (HEIC, AVIF, RAW…) can open.
const QSet<QString> &pictures();
// Suffixes of videos. The decoders come with the program, so the list doesn't depend on the computer.
const QSet<QString> &videos();

bool isSupported(const QString &path);
// Like VLC, looks into the file where the name says too little: ".ts" is also used for source code.
bool isVideo(const QString &path);
// The same for a file that was opened explicitly; its name may have an unknown suffix or none.
bool opensAsVideo(const QString &path);

// Formats that can be written back in place without surprising the user.
bool isWritable(const QString &path);
bool isJpeg(const QString &path);
bool canHaveAlpha(const QString &path);

QStringList nameFilters(const QSet<QString> &suffixes); // "*.jpg", "*.png", …

} // namespace Formats
