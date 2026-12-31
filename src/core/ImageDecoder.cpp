#include "ImageDecoder.h"
#include "Com.h"
#include "Formats.h"

#include <QColorSpace>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>

#include <algorithm>

#include <wincodec.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace {

constexpr int VectorRenderSize = 3072;

ComPtr<IWICImagingFactory> wicFactory()
{
    ensureCom();
    ComPtr<IWICImagingFactory> factory;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    return factory;
}

ComPtr<IWICBitmapFrameDecode> wicFrame(IWICImagingFactory *factory, const QString &path,
                                       int *orientation)
{
    ComPtr<IWICBitmapDecoder> decoder;
    const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
    if (!factory
        || FAILED(factory->CreateDecoderFromFilename(native.c_str(), nullptr, GENERIC_READ,
                                                     WICDecodeMetadataCacheOnDemand, &decoder)))
        return {};
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame)))
        return {};

    *orientation = 1;
    GUID container{};
    decoder->GetContainerFormat(&container);
    // HEIF decoders apply the rotation stored in the container themselves.
    if (container != GUID_ContainerFormatHeif) {
        ComPtr<IWICMetadataQueryReader> metadata;
        if (SUCCEEDED(frame->GetMetadataQueryReader(&metadata))) {
            PROPVARIANT value;
            PropVariantInit(&value);
            if (SUCCEEDED(metadata->GetMetadataByName(L"System.Photo.Orientation", &value))
                && value.vt == VT_UI2 && value.uiVal >= 1 && value.uiVal <= 8)
                *orientation = value.uiVal;
            PropVariantClear(&value);
        }
    }
    return frame;
}

bool isOpaque(const QImage &image)
{
    for (int y = 0; y < image.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        if (!std::all_of(line, line + image.width(), [](QRgb pixel) { return qAlpha(pixel) == 255; }))
            return false;
    }
    return true;
}

QImage applyOrientation(const QImage &image, int orientation)
{
    const auto turned = [&](qreal angle) { return image.transformed(QTransform().rotate(angle)); };
    switch (orientation) {
    case 2: return image.flipped(Qt::Horizontal);
    case 3: return image.flipped(Qt::Horizontal | Qt::Vertical);
    case 4: return image.flipped(Qt::Vertical);
    case 5: return turned(90).flipped(Qt::Horizontal);
    case 6: return turned(90);
    case 7: return turned(90).flipped(Qt::Vertical);
    case 8: return turned(270);
    default: return image;
    }
}

QImage decodeWithWindows(const QString &path)
{
    const auto factory = wicFactory();
    int orientation = 1;
    const auto frame = wicFrame(factory.Get(), path, &orientation);
    if (!frame)
        return {};

    ComPtr<IWICFormatConverter> converter;
    UINT width = 0, height = 0;
    if (FAILED(factory->CreateFormatConverter(&converter))
        || FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
                                        WICBitmapDitherTypeNone, nullptr, 0.0,
                                        WICBitmapPaletteTypeCustom))
        || FAILED(converter->GetSize(&width, &height)) || !width || !height)
        return {};

    QImage image(int(width), int(height), QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()
        || FAILED(converter->CopyPixels(nullptr, UINT(image.bytesPerLine()),
                                        UINT(image.sizeInBytes()), image.bits())))
        return {};
    // A photo that claims to be translucent would be saved in a format for drawings.
    if (isOpaque(image))
        image.reinterpretAsFormat(QImage::Format_RGB32);

    ComPtr<IWICColorContext> context;
    UINT count = 0;
    if (SUCCEEDED(factory->CreateColorContext(&context))
        && SUCCEEDED(frame->GetColorContexts(1, context.GetAddressOf(), &count)) && count > 0) {
        WICColorContextType type = WICColorContextUninitialized;
        UINT size = 0;
        if (SUCCEEDED(context->GetType(&type)) && type == WICColorContextProfile
            && SUCCEEDED(context->GetProfileBytes(0, nullptr, &size)) && size > 0) {
            QByteArray profile(int(size), Qt::Uninitialized);
            if (SUCCEEDED(context->GetProfileBytes(size, reinterpret_cast<BYTE *>(profile.data()),
                                                   &size)))
                image.setColorSpace(QColorSpace::fromIccProfile(profile));
        }
    }
    return applyOrientation(image, orientation);
}

void selectLargestIcon(QImageReader &reader)
{
    int best = 0;
    qint64 bestArea = -1;
    for (int i = 0; i < reader.imageCount(); ++i) {
        if (!reader.jumpToImage(i))
            continue;
        const QSize size = reader.size();
        if (const qint64 area = qint64(size.width()) * size.height(); area > bestArea) {
            bestArea = area;
            best = i;
        }
    }
    reader.jumpToImage(best);
}

} // namespace

QImage ImageDecoder::toDisplayFormat(QImage image)
{
    if (image.isNull())
        return image;
    const auto format = image.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied
                                                : QImage::Format_RGB32;
    const QColorSpace srgb(QColorSpace::SRgb);
    if (image.colorSpace().isValid() && image.colorSpace() != srgb) {
        const QImage converted = image.convertedToColorSpace(srgb, format);
        if (!converted.isNull())
            image = converted;
    }
    if (image.format() != format)
        image.convertTo(format);
    image.setColorSpace(srgb);
    image.setDevicePixelRatio(1);
    return image;
}

DecodedImage ImageDecoder::decode(const QString &path)
{
    DecodedImage result;
    QImageReader reader(path);
    reader.setAutoTransform(true);
    reader.setDecideFormatFromContent(true);
    if (!reader.canRead()) {
        reader.setDecideFormatFromContent(false); // e.g. TGA has no signature to detect
        reader.setFileName(path);
    }

    if (reader.canRead()) {
        const QByteArray format = reader.format();
        if (format == "ico") {
            selectLargestIcon(reader);
        } else if (format.startsWith("svg")) {
            const QSize size = reader.size();
            reader.setScaledSize((size.isEmpty() ? QSize(1, 1) : size)
                                     .scaled(VectorRenderSize, VectorRenderSize, Qt::KeepAspectRatio));
        }
        result.animated = reader.supportsAnimation() && reader.imageCount() != 1;
        result.image = toDisplayFormat(reader.read());
    }
    if (result.image.isNull()) {
        result.animated = false;
        result.image = toDisplayFormat(decodeWithWindows(path));
    }
    return result;
}

QSize ImageDecoder::readSize(const QString &path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (!size.isEmpty())
        return reader.transformation() & QImageIOHandler::TransformationRotate90 ? size.transposed()
                                                                                : size;
    int orientation = 1;
    const auto factory = wicFactory();
    const auto frame = wicFrame(factory.Get(), path, &orientation);
    UINT width = 0, height = 0;
    if (!frame || FAILED(frame->GetSize(&width, &height)))
        return {};
    const QSize stored(static_cast<int>(width), static_cast<int>(height));
    return orientation >= 5 ? stored.transposed() : stored;
}

bool ImageDecoder::isCloudOnly(const QString &path)
{
    const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
    const DWORD attributes = GetFileAttributesW(native.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES
        && (attributes & (FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_RECALL_ON_OPEN
                          | FILE_ATTRIBUTE_OFFLINE));
}
