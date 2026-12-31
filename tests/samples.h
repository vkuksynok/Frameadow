#pragma once

#include "core/JpegExif.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QtEndian>

#include <cmath>
#include <functional>

#include <wincodec.h>
#include <wrl/client.h>

// Generated test pictures, so that the tests don't depend on anybody's photos.
namespace Samples {

inline QImage landscape(const QSize &size, int seed)
{
    QRandomGenerator random(static_cast<quint32>(seed * 7919 + 13));
    const double hue = random.generateDouble();
    QImage image(size, QImage::Format_RGB32);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient sky(0, 0, 0, size.height());
    sky.setColorAt(0, QColor::fromHsvF(float(hue), 0.65f, 0.75f));
    sky.setColorAt(0.7, QColor::fromHsvF(float(std::fmod(hue + 0.08, 1)), 0.35f, 0.98f));
    painter.fillRect(image.rect(), sky);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 246, 214));
    const double sun = size.height() * 0.09;
    painter.drawEllipse(QPointF(size.width() * (0.2 + 0.6 * random.generateDouble()), size.height() * 0.3), sun, sun);
    for (int layer = 0; layer < 4; ++layer) {
        const double base = size.height() * (0.5 + layer * 0.13), phase = random.generateDouble() * 7;
        QPainterPath hills(QPointF(0, size.height()));
        for (int x = 0; x <= size.width() + 8; x += 8) {
            const double t = double(x) / size.width() * 6;
            hills.lineTo(x, base + size.height() * 0.07 * (std::sin(t + phase) + 0.4 * std::sin(2.7 * t + phase * 2)));
        }
        hills.lineTo(size.width(), size.height());
        painter.setBrush(QColor::fromHsvF(float(std::fmod(hue + 0.45, 1)), 0.45f, float(0.62 - layer * 0.13)));
        painter.drawPath(hills);
    }
    return image;
}

inline QByteArray exifFor(const QDateTime &taken, const QByteArray &camera = "Test Camera X1")
{
    const auto le16 = [](int v) { return QByteArray(1, char(v & 0xFF)) + QByteArray(1, char(v >> 8)); };
    const auto le32 = [&](int v) { return le16(v & 0xFFFF) + le16(v >> 16); };
    const QByteArray model = camera + QByteArray(2 - camera.size() % 2, '\0');
    QByteArray tiff = "II" + le16(42) + le32(8) + le16(2);
    const int modelAt = 8 + 2 + 24 + 4, exifAt = modelAt + int(model.size());
    tiff += le16(0x0110) + le16(2) + le32(int(model.size())) + le32(modelAt);
    tiff += le16(0x8769) + le16(4) + le32(1) + le32(exifAt) + le32(0) + model;
    const int valuesAt = exifAt + 2 + 4 * 12 + 4;
    tiff += le16(4);
    tiff += le16(0x829A) + le16(5) + le32(1) + le32(valuesAt + 20);     // exposure time
    tiff += le16(0x8827) + le16(3) + le32(1) + le32(200);               // ISO
    tiff += le16(0x9003) + le16(2) + le32(20) + le32(valuesAt);         // capture date
    tiff += le16(0x920A) + le16(5) + le32(1) + le32(valuesAt + 28);     // focal length
    tiff += le32(0) + taken.toString("yyyy:MM:dd HH:mm:ss").toLatin1() + '\0';
    tiff += le32(1) + le32(250) + le32(1200) + le32(1);
    return QByteArray("Exif\0\0", 6) + tiff;
}

inline void writeJpeg(const QString &path, const QImage &image, const QDateTime &taken = {},
                      const QByteArray &camera = "Test Camera X1")
{
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "jpeg", 92);
    if (taken.isValid())
        data = JpegExif::withExif(data, exifFor(taken, camera));
    QFile file(path);
    if (file.open(QIODevice::WriteOnly))
        file.write(data);
}

// A JPEG XR file. Only Windows can read it, as is the case with HEIC and raw photos.
inline bool writeWithWindows(const QString &path, QImage image)
{
    using Microsoft::WRL::ComPtr;
    const bool alpha = image.hasAlphaChannel();
    image.convertTo(alpha ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    WICPixelFormatGUID format = alpha ? GUID_WICPixelFormat32bppBGRA : GUID_WICPixelFormat32bppBGR;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))
        && SUCCEEDED(factory->CreateStream(&stream))
        && SUCCEEDED(stream->InitializeFromFilename(QDir::toNativeSeparators(path).toStdWString().c_str(), GENERIC_WRITE))
        && SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatWmp, nullptr, &encoder))
        && SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))
        && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr))
        && SUCCEEDED(frame->SetSize(UINT(image.width()), UINT(image.height()))) && SUCCEEDED(frame->SetPixelFormat(&format))
        && SUCCEEDED(frame->WritePixels(UINT(image.height()), UINT(image.bytesPerLine()), UINT(image.sizeInBytes()), image.bits()))
        && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

// A looping three-frame GIF, 24×24: red, green, blue. Qt can't write GIFs.
inline QByteArray animatedGif()
{
    QByteArray gif = "GIF89a" + QByteArray::fromHex("18001800910000ff000000ff000000ffffffff"
                                                    "21ff0b") + "NETSCAPE2.0" + QByteArray::fromHex("0301000000");
    for (int frame = 0; frame < 3; ++frame) {
        gif += QByteArray::fromHex("21f904000a0000002c000000001800180000" "02");
        // Uncompressed-style LZW: a clear code before every two pixels keeps codes 3 bits wide.
        QByteArray bits;
        int buffer = 0, used = 0;
        const auto put = [&](int code) {
            buffer |= code << used;
            used += 3;
            while (used >= 8) {
                bits += char(buffer & 0xFF);
                buffer >>= 8;
                used -= 8;
            }
        };
        for (int i = 0; i < 24 * 24; ++i) {
            if (i % 2 == 0)
                put(4);
            put(frame);
        }
        put(5);
        bits += char(buffer & 0xFF);
        for (qsizetype i = 0; i < bits.size(); i += 255) {
            const QByteArray block = bits.mid(i, 255);
            gif += char(block.size());
            gif += block;
        }
        gif += '\0';
    }
    return gif + ';';
}

// Qt writes single pages only, so a second directory entry pointing to the same pixels is appended.
inline QByteArray twoPageTiff(const QImage &image)
{
    QByteArray tiff;
    QBuffer buffer(&tiff);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "tiff");
    const auto read32 = [&](qsizetype at) { return qFromLittleEndian<quint32>(tiff.constData() + at); };
    const qsizetype first = read32(4);
    const qsizetype length = 2 + 12 * qsizetype(qFromLittleEndian<quint16>(tiff.constData() + first));
    if (tiff.size() % 2)
        tiff += '\0';
    const auto second = quint32(tiff.size());
    tiff += tiff.mid(first, length) + QByteArray(4, '\0');
    qToLittleEndian(second, tiff.data() + first + length);
    return tiff;
}

// Part `t` (0…1) of a test film: the background runs through the colours from red to blue while a ball
// crosses the picture.
inline QColor filmColor(double t) { return QColor::fromHsvF(float(t * 2 / 3), 0.8f, 0.8f); }
inline QImage filmFrame(const QSize &size, double t)
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(filmColor(t));
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(Qt::white);
    painter.drawEllipse(QPointF(size.width() * (0.1 + 0.8 * t), size.height() * 0.8), size.height() / 12.0, size.height() / 12.0);
    return image;
}

// An AVI file with Motion JPEG pictures and a silent sound track, which needs no encoder.
inline void writeFilm(const QString &path, const QSize &size, int seconds, int rate = 25, bool sound = true,
                      const std::function<QImage(const QSize &, double)> &picture = filmFrame)
{
    const auto le16 = [](int v) { return QByteArray(1, char(v & 0xFF)) + QByteArray(1, char(v >> 8)); };
    const auto le32 = [&](qsizetype v) { return le16(int(v & 0xFFFF)) + le16(int(v >> 16)); };
    const auto chunk = [&](const char *id, const QByteArray &data) {
        return id + le32(data.size()) + data + QByteArray(data.size() % 2, '\0');
    };
    const auto list = [&](const char *type, const QByteArray &data) { return chunk("LIST", type + data); };
    constexpr int SampleRate = 16000;
    const int frames = seconds * rate, blockBytes = SampleRate / rate * 2;

    QByteArray movie, index;
    const auto add = [&](const char *id, const QByteArray &data) {
        index += id + le32(0x10) + le32(movie.size() + 4) + le32(data.size());
        movie += chunk(id, data);
    };
    for (int i = 0; i < frames; ++i) {
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        buffer.open(QIODevice::WriteOnly);
        picture(size, double(i) / frames).save(&buffer, "jpeg", 85);
        add("00dc", jpeg);
        if (sound)
            add("01wb", QByteArray(blockBytes, '\0'));
    }
    const QByteArray header = le32(1000000 / rate) + le32(movie.size() / seconds) + le32(0) + le32(0x10) + le32(frames)
        + le32(0) + le32(sound ? 2 : 1) + le32(1 << 20) + le32(size.width()) + le32(size.height()) + QByteArray(16, '\0');
    const QByteArray video = chunk("strh", "vidsMJPG" + QByteArray(12, '\0') + le32(1) + le32(rate) + le32(0) + le32(frames)
                                       + le32(1 << 20) + le32(-1) + le32(0) + le16(0) + le16(0) + le16(size.width()) + le16(size.height()))
        + chunk("strf", le32(40) + le32(size.width()) + le32(size.height()) + le16(1) + le16(24) + "MJPG"
                            + le32(qsizetype(size.width()) * size.height() * 3) + QByteArray(16, '\0'));
    const QByteArray audio = chunk("strh", "auds" + QByteArray(16, '\0') + le32(2) + le32(SampleRate * 2) + le32(0)
                                       + le32(qsizetype(frames) * blockBytes / 2) + le32(blockBytes) + le32(-1) + le32(2) + QByteArray(8, '\0'))
        + chunk("strf", le16(1) + le16(1) + le32(SampleRate) + le32(SampleRate * 2) + le16(2) + le16(16));
    const QByteArray file = "AVI " + list("hdrl", chunk("avih", header) + list("strl", video) + (sound ? list("strl", audio) : QByteArray()))
        + list("movi", movie) + chunk("idx1", index);
    QFile out(path);
    if (out.open(QIODevice::WriteOnly))
        out.write(chunk("RIFF", file));
}

// A Matroska file the way browsers record it: nothing in it tells how long it is. There is a picture every
// `step` milliseconds. `shape` is the size on the screen if the pixels aren't square. With `gap` the first
// picture is damaged and the others come that much later. Without pictures the only track is one of subtitles.
inline void writeRecording(const QString &path, const QSize &size, int pictures, int step = 40, const QSize &shape = {},
                           int gap = 0, bool sound = false)
{
    constexpr int SampleRate = 8000;
    const auto number = [](quint64 value, int bytes) {
        QByteArray data;
        for (int i = bytes - 1; i >= 0; --i)
            data += char(value >> (8 * i));
        return data;
    };
    const auto element = [&](const char *id, const QByteArray &data) {
        return QByteArray::fromHex(id) + '\x01' + number(quint64(data.size()), 7) + data;
    };
    QByteArray picture = element("b0", number(size.width(), 2)) + element("ba", number(size.height(), 2));
    if (shape.isValid())
        picture += element("54b0", number(shape.width(), 2)) + element("54ba", number(shape.height(), 2));
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(element("1a45dfa3", element("4286", number(1, 1)) + element("42f7", number(1, 1)) + element("42f2", number(4, 1))
                                      + element("42f3", number(8, 1)) + element("4282", "matroska")
                                      + element("4287", number(4, 1)) + element("4285", number(2, 1)))
              + QByteArray::fromHex("1853806701ffffffffffffff") // goes on until the end of the file
              + element("1549a966", element("2ad7b1", number(1000000, 4)) + element("4d80", "test") + element("5741", "test"))
              + element("1654ae6b", element("ae", element("d7", number(1, 1)) + element("73c5", number(1, 1))
                                                      + element("83", number(pictures ? 1 : 17, 1)) + element("86", "V_MJPEG")
                                                      + element("e0", picture))
                                        + (sound ? element("ae", element("d7", number(2, 1)) + element("73c5", number(2, 1))
                                                               + element("83", number(2, 1)) + element("86", "A_PCM/INT/LIT")
                                                               + element("e1", element("b5", QByteArray::fromHex("45fa0000")) // 8000 as a float
                                                                                   + element("9f", number(1, 1)) + element("6264", number(16, 1))))
                                                 : QByteArray())));
    for (int i = 0; i < pictures; ++i) {
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        buffer.open(QIODevice::WriteOnly);
        filmFrame(size, double(i) / pictures).save(&buffer, "jpeg", 85);
        if (gap && i == 0)
            jpeg = "damaged";
        QByteArray blocks = element("a3", QByteArray::fromHex("81000080") + jpeg);
        for (int at = 0; sound && at < step; at += 1000)
            blocks += element("a3", '\x82' + number(at, 2) + '\x80' + QByteArray(SampleRate / 1000 * 2 * qMin(1000, step - at), '\0'));
        out.write(element("1f43b675", element("e7", number(quint64((i ? gap : 0) + i * step), 4)) + blocks));
    }
}

// The same file seen through the network, where there is no Recycle Bin. Only administrators have access.
inline QString networkPath(const QString &path)
{
    const QString absolute = QFileInfo(path).absoluteFilePath();
    return QStringLiteral("//127.0.0.1/%1$%2").arg(absolute[0]).arg(absolute.mid(2));
}

// Twenty-four photos over fourteen months in two folders, plus some special cases.
inline void createCollection(const QString &folder)
{
    QDir directory(folder);
    directory.mkpath("Trip/Day 2");
    const QSize sizes[] = {{1500, 1000}, {1000, 1500}, {1600, 900}, {1200, 1200}, {2400, 800}};
    for (int i = 0; i < 24; ++i) {
        const QDateTime taken(QDate(2025, 3, 5).addDays(i * 18), QTime(9 + i % 10, 15));
        const QString place = i % 4 == 3 ? QStringLiteral("Trip/") : i % 8 == 6 ? QStringLiteral("Trip/Day 2/") : QString();
        writeJpeg(directory.filePath(QStringLiteral("%1IMG_%2.jpg").arg(place).arg(i + 1)),
                  landscape(sizes[i % 5], i), taken);
    }
}

} // namespace Samples
