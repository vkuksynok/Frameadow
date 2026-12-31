#include "VideoFile.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QMediaMetaData>
#include <QMediaPlayer>
#include <QScopeGuard>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QVideoFrame>
#include <QVideoSink>

#include <atomic>
#include <memory>
#include <mutex>

#include <dxgi.h>
#include <wrl/client.h>

namespace {

constexpr int Patience = 8000; // ms; network drives may take a while
constexpr qint64 LatestFrame = 5000;

std::atomic_bool stopping = false;

// The decoders have to be loaded on the GUI thread, but only when there is a video at all: that takes
// longer than opening a photo.
bool loadDecoders()
{
    static std::atomic_bool loaded = false;
    static std::once_flag requested;
    const auto load = [] {
        if (!loaded)
            const QMediaPlayer player;
        loaded = true;
    };
    // The GUI thread never waits for the request of another one: it is the thread that has to fulfil it.
    if (QThread::isMainThread())
        load();
    else if (!loaded)
        std::call_once(requested, [&] { QMetaObject::invokeMethod(qApp, load, Qt::QueuedConnection); });
    while (!loaded && !stopping)
        QThread::msleep(10);
    return !stopping;
}

QString codecName(const QMediaMetaData &data, QMediaMetaData::Key key)
{
    static const QHash<QString, QString> names{{"H264", "H.264"}, {"H265", "H.265 (HEVC)"}, {"MotionJPEG", "Motion JPEG"},
                                               {"MPEG1", "MPEG-1"}, {"MPEG2", "MPEG-2"}, {"MPEG4", "MPEG-4"},
                                               {"WindowsMediaAudio", "Windows Media Audio"}, {"Wave", "PCM"},
                                               {"Unspecified", {}}};
    const QString name = data.stringValue(key);
    return names.value(name, name);
}

} // namespace

VideoInfo VideoFile::read(const QString &path, Frame wanted)
{
    VideoInfo info;
    if (!loadDecoders())
        return info;
    if (QThread::isMainThread()) {
        // The event loop below would let the user carry on in the middle of whatever needs the answer.
        const std::unique_ptr<QThread> thread(QThread::create([&] { info = read(path, wanted); }));
        thread->start();
        thread->wait();
        return info;
    }

    // The player opens files on a thread of the global pool. The caller may be one, too, and wait for it.
    QThreadPool::globalInstance()->releaseThread();
    const auto restore = qScopeGuard([] { QThreadPool::globalInstance()->reserveThread(); });

    QEventLoop loop;
    QMediaPlayer player;
    QVideoSink sink;
    bool opened = false, moved = false;
    const auto open = [&] {
        opened = true;
        const QMediaMetaData data = player.metaData();
        info.duration = qMax<qint64>(0, player.duration());
        // The size in the metadata knows nothing of rotation and pixels that aren't square.
        player.setVideoSink(&sink);
        info.size = sink.videoSize();
        info.frameRate = data.value(QMediaMetaData::VideoFrameRate).toDouble();
        info.videoCodec = codecName(data, QMediaMetaData::VideoCodec);
        info.audioCodec = codecName(data, QMediaMetaData::AudioCodec);
        // A date that hasn't been filled in is that of the beginning of an era.
        if (const QDateTime taken = data.value(QMediaMetaData::Date).toDateTime(); taken.date().year() > 1970)
            info.taken = taken.toLocalTime();
        if (!player.hasVideo()) {
            info.size = {};
            info.error = QStringLiteral("no video");
        }
        if (wanted == Frame::None || !player.hasVideo()) {
            loop.quit();
            return;
        }
        if (const qint64 position = qMin(player.duration() / 10, LatestFrame);
            wanted == Frame::Typical && position > 0 && player.isSeekable()) {
            moved = true;
            player.setPosition(position);
        }
        player.pause(); // shows the frame at this position
    };
    QObject::connect(&player, &QMediaPlayer::mediaStatusChanged, &loop, [&](QMediaPlayer::MediaStatus status) {
        if (status == QMediaPlayer::LoadedMedia && !opened)
            open();
        else if (status == QMediaPlayer::EndOfMedia || status == QMediaPlayer::InvalidMedia)
            loop.quit();
    });
    QObject::connect(&player, &QMediaPlayer::errorOccurred, &loop, [&](QMediaPlayer::Error, const QString &text) {
        info.error = text;
        loop.quit();
    });
    QObject::connect(&sink, &QVideoSink::videoFrameChanged, &loop, [&](const QVideoFrame &frame) {
        if (!frame.isValid() || !info.frame.isNull())
            return;
        info.frame = frame.toImage();
        loop.quit();
    });
    QElapsedTimer waited;
    waited.start();
    QTimer check;
    QObject::connect(&check, &QTimer::timeout, &loop, [&] {
        if (stopping || waited.elapsed() > Patience) {
            info.error = QStringLiteral("gave up");
            loop.quit();
        }
    });
    check.start(100);

    player.setSource(QUrl::fromLocalFile(path));
    loop.exec();
    if (moved && info.frame.isNull() && info.error.isEmpty() && !stopping)
        info.frame = read(path, Frame::First).frame; // decoding can't begin at that position
    return info;
}

void VideoFile::start(bool allowHardware)
{
    stopping = false;
    // An empty list of devices. Somebody who has set the variable knows better.
    if (constexpr auto Devices = "QT_FFMPEG_DECODING_HW_DEVICE_TYPES"; !allowHardware && !qEnvironmentVariableIsSet(Devices))
        qputenv(Devices, ",");
}

void VideoFile::stop() { stopping = true; }

bool VideoFile::isHardwareReliable()
{
    // Intel's last driver for the fifth Core generation ("Broadwell") crashes in one out of ten H.265
    // videos. The decoder can only be switched as a whole.
    constexpr UINT Intel = 0x8086, Broadwell = 0x1600;
    static const bool reliable = [] {
        Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
        Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
        DXGI_ADAPTER_DESC description{};
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapters(0, &adapter))
            || FAILED(adapter->GetDesc(&description)))
            return true;
        return description.VendorId != Intel || (description.DeviceId & 0xFF00) != Broadwell;
    }();
    return reliable;
}

QString VideoFile::timeText(qint64 milliseconds)
{
    const qint64 seconds = qMax<qint64>(0, milliseconds) / 1000;
    const QString rest = QStringLiteral("%1:%2").arg(seconds / 60 % 60, seconds < 3600 ? 1 : 2, 10, QChar(u'0'))
                             .arg(seconds % 60, 2, 10, QChar(u'0'));
    return seconds < 3600 ? rest : QStringLiteral("%1:%2").arg(seconds / 3600).arg(rest);
}
