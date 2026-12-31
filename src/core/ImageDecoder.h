#pragma once

#include <QImage>
#include <QString>

struct DecodedImage
{
    // sRGB, RGB32 or ARGB32_Premultiplied, with the orientation already applied.
    QImage image;
    bool animated = false;

    bool isNull() const { return image.isNull(); }
};

namespace ImageDecoder {

DecodedImage decode(const QString &path);

// Size as displayed (orientation applied); reads the header only.
QSize readSize(const QString &path);

// Converts any image to the layout promised by DecodedImage.
QImage toDisplayFormat(QImage image);

// True for files kept in the cloud only: reading them would trigger a download.
bool isCloudOnly(const QString &path);

} // namespace ImageDecoder
