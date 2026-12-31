#pragma once

#include <QDateTime>
#include <QSize>
#include <QString>
#include <QStringList>

struct PhotoDetails
{
    QString path;
    qint64 fileSize = 0;
    QSize size;
    QDateTime taken;    // from metadata
    QDateTime modified;
    QDateTime created;
    QString camera;
    double fNumber = 0;
    double exposure = 0; // seconds
    double focalLength = 0;
    int iso = 0;
    bool hasLocation = false;
    double latitude = 0;
    double longitude = 0;
    // Videos only
    qint64 duration = 0; // ms
    double frameRate = 0;
    QStringList codecs;
};

namespace Metadata {

// Everything the info pane shows. Photos are read through the Windows property system.
PhotoDetails read(const QString &path);

// Capture date only; invalid when the file does not carry one.
QDateTime readTaken(const QString &path);

} // namespace Metadata
