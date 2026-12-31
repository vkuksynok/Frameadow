#pragma once

#include <QDateTime>
#include <QSize>
#include <QString>

struct PhotoInfo
{
    QString path;
    QString folder;
    QString name;
    qint64 fileSize = 0;
    qint64 modified = 0; // ms since the epoch
    qint64 taken = 0;    // ms since the epoch; falls back to the file dates
    QSize size;          // as displayed; empty when unknown
    qint64 duration = -1; // ms; 0 when unknown, -1 for photos

    bool isVideo() const { return duration >= 0; }
};

inline bool newestFirst(const PhotoInfo &a, const PhotoInfo &b)
{
    return a.taken != b.taken ? a.taken > b.taken : a.path < b.path;
}
