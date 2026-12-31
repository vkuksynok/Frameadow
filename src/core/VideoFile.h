#pragma once

#include <QDateTime>
#include <QImage>
#include <QSize>
#include <QString>

struct VideoInfo
{
    QSize size;          // as displayed
    qint64 duration = 0; // ms; 0 when unknown
    double frameRate = 0;
    QString videoCodec;
    QString audioCodec;
    QDateTime taken;
    QImage frame;
    QString error; // for the log
};

// Looks into videos with the decoders that come with the program. As in VLC, the format is recognised by
// the content, and nothing depends on what is installed in Windows.
namespace VideoFile {

enum class Frame { None, First, Typical }; // many films begin with black, which isn't typical

// Blocks until the file has been read. Can be called on any thread that Qt has started. Others never get
// rid of the graphics device that turns a frame into a picture, and the next one then waits forever.
VideoInfo read(const QString &path, Frame frame);

// Whether the graphics card decodes videos can only be decided before the first one is opened.
void start(bool allowHardware);
// Ends reading that is still going on; called when the program is closed.
void stop();
// Some graphics drivers crash while decoding.
bool isHardwareReliable();

QString timeText(qint64 milliseconds); // "4:07", "1:02:03"

} // namespace VideoFile
