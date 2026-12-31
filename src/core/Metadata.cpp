#include "Metadata.h"
#include "Com.h"
#include "ImageDecoder.h"
#include "JpegExif.h"
#include "Formats.h"
#include "VideoFile.h"

#include <QDir>
#include <QFileInfo>
#include <QTimeZone>

#include <propkey.h>
#include <propsys.h>
#include <propvarutil.h>
#include <shobjidl_core.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace {

class Properties
{
public:
    explicit Properties(const QString &path)
    {
        ensureCom();
        const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
        SHGetPropertyStoreFromParsingName(native.c_str(), nullptr, GPS_DEFAULT, IID_PPV_ARGS(&m_store));
    }

    QString text(REFPROPERTYKEY key) const
    {
        QString result;
        with(key, [&](const PROPVARIANT &value) {
            wchar_t buffer[256] = {};
            if (SUCCEEDED(PropVariantToString(value, buffer, 256)))
                result = QString::fromWCharArray(buffer).trimmed();
        });
        return result;
    }
    double number(REFPROPERTYKEY key) const
    {
        double result = 0;
        with(key, [&](const PROPVARIANT &value) { PropVariantToDouble(value, &result); });
        return result;
    }
    QDateTime date(REFPROPERTYKEY key) const
    {
        QDateTime result;
        with(key, [&](const PROPVARIANT &value) {
            FILETIME time{};
            if (FAILED(PropVariantToFileTime(value, PSTF_UTC, &time)))
                return;
            const quint64 ticks = quint64(time.dwHighDateTime) << 32 | time.dwLowDateTime;
            constexpr quint64 unixEpoch = 116444736000000000ULL;
            if (ticks > unixEpoch)
                result = QDateTime::fromMSecsSinceEpoch(qint64((ticks - unixEpoch) / 10000));
        });
        return result;
    }

private:
    template<typename Reader>
    void with(REFPROPERTYKEY key, Reader reader) const
    {
        PROPVARIANT value;
        PropVariantInit(&value);
        if (m_store && SUCCEEDED(m_store->GetValue(key, &value)) && value.vt != VT_EMPTY)
            reader(value);
        PropVariantClear(&value);
    }

    ComPtr<IPropertyStore> m_store;
};

QString cameraName(const QString &maker, const QString &model)
{
    if (model.isEmpty() || model.startsWith(maker, Qt::CaseInsensitive))
        return model.isEmpty() ? maker : model;
    return maker.isEmpty() ? model : maker + u' ' + model;
}

} // namespace

QDateTime Metadata::readTaken(const QString &path)
{
    if (Formats::isJpeg(path))
        return JpegExif::read(path).taken;
    return Properties(path).date(PKEY_Photo_DateTaken);
}

PhotoDetails Metadata::read(const QString &path)
{
    PhotoDetails details;
    const QFileInfo file(path);
    details.path = path;
    details.fileSize = file.size();
    details.modified = file.lastModified();
    details.created = file.birthTime();
    if (ImageDecoder::isCloudOnly(path))
        return details;
    if (Formats::opensAsVideo(path)) {
        const VideoInfo video = VideoFile::read(path, VideoFile::Frame::None);
        details.size = video.size;
        details.taken = video.taken;
        details.duration = video.duration;
        details.frameRate = video.frameRate;
        for (const QString &codec : {video.videoCodec, video.audioCodec}) {
            if (!codec.isEmpty())
                details.codecs << codec;
        }
        return details;
    }

    details.size = ImageDecoder::readSize(path);
    const Properties properties(path);
    details.taken = readTaken(path);
    details.camera = cameraName(properties.text(PKEY_Photo_CameraManufacturer),
                                properties.text(PKEY_Photo_CameraModel));
    details.fNumber = properties.number(PKEY_Photo_FNumber);
    details.exposure = properties.number(PKEY_Photo_ExposureTime);
    details.focalLength = properties.number(PKEY_Photo_FocalLength);
    details.iso = int(properties.number(PKEY_Photo_ISOSpeed));
    details.latitude = properties.number(PKEY_GPS_LatitudeDecimal);
    details.longitude = properties.number(PKEY_GPS_LongitudeDecimal);
    details.hasLocation = details.latitude != 0 || details.longitude != 0;
    return details;
}
