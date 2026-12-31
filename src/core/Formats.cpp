#include "Formats.h"
#include "Com.h"
#include "ImageDecoder.h"

#include <QFile>
#include <QFileInfo>
#include <QImageReader>

#include <algorithm>

#include <wincodec.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace {

QSet<QString> windowsCodecSuffixes()
{
    QSet<QString> result;
    ensureCom();
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))))
        return result;
    ComPtr<IEnumUnknown> components;
    if (FAILED(factory->CreateComponentEnumerator(WICDecoder, WICComponentEnumerateDefault,
                                                  &components)))
        return result;

    ComPtr<IUnknown> item;
    ULONG fetched = 0;
    while (components->Next(1, item.ReleaseAndGetAddressOf(), &fetched) == S_OK && fetched == 1) {
        ComPtr<IWICBitmapDecoderInfo> info;
        if (FAILED(item.As(&info)))
            continue;
        UINT length = 0;
        if (FAILED(info->GetFileExtensions(0, nullptr, &length)) || length < 2)
            continue;
        std::wstring buffer(length, L'\0');
        if (FAILED(info->GetFileExtensions(length, buffer.data(), &length)))
            continue;
        const QString list = QString::fromWCharArray(buffer.c_str()).toLower();
        for (QString suffix : list.split(u',', Qt::SkipEmptyParts)) {
            suffix = suffix.trimmed();
            if (suffix.startsWith(u'.'))
                suffix.remove(0, 1);
            if (!suffix.isEmpty())
                result.insert(suffix);
        }
    }
    return result;
}

QString suffixOf(const QString &path) { return QFileInfo(path).suffix().toLower(); }

// Transport streams have no header, only packets that all begin with the same byte.
bool isTransportStream(const QByteArray &head)
{
    constexpr char Sync = 0x47;
    for (const int packet : {188, 192, 204}) {
        for (int start = 0; start < packet; ++start) {
            int at = start, found = 0;
            while (at < head.size() && head[at] == Sync) {
                at += packet;
                ++found;
            }
            if (at >= head.size() && found >= 5)
                return true;
        }
    }
    return false;
}

bool hasVideoContent(const QString &path)
{
    QFile file(path);
    if (ImageDecoder::isCloudOnly(path) || !file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray head = file.read(4096);
    struct Signature
    {
        int offset;
        QByteArray bytes;
    };
    static const Signature signatures[] = {
        {0, QByteArray::fromHex("1a45dfa3")},         // Matroska, WebM
        {8, "AVI "},
        {0, QByteArray::fromHex("3026b2758e66cf11")}, // ASF, i.e. WMV
        {0, "FLV\x01"},
        {0, "OggS"},
        {0, ".RMF"},
        {0, QByteArray::fromHex("000001ba")},         // MPEG program stream
        {0, QByteArray::fromHex("000001b3")},         // MPEG video
        {4, "moov"},
        {4, "mdat"},
        {4, "wide"},
    };
    if (std::ranges::any_of(signatures, [&](const Signature &signature) {
            return head.mid(signature.offset, signature.bytes.size()) == signature.bytes;
        }))
        return true;
    if (head.mid(4, 4) == "ftyp") { // MP4 and QuickTime, but also some pictures
        static const QSet<QByteArray> pictures{"heic", "heix", "heim", "heis", "hevc", "hevx", "mif1", "msf1",
                                               "avif", "avis", "crx ", "jxl "};
        return !pictures.contains(head.mid(8, 4));
    }
    return isTransportStream(head);
}

} // namespace

const QSet<QString> &Formats::pictures()
{
    static const QSet<QString> suffixes = [] {
        QSet<QString> set;
        for (const QByteArray &format : QImageReader::supportedImageFormats())
            set.insert(QString::fromLatin1(format).toLower());
        set.unite({"jpg", "jpeg", "jpe", "jfif", "png", "bmp", "dib", "gif", "tif", "tiff"});
        set.unite(windowsCodecSuffixes());
        set.subtract({"pdf", "cur", "xbm", "xpm", "pbm", "pgm", "ppm"});
        return set;
    }();
    return suffixes;
}

const QSet<QString> &Formats::videos()
{
    // What VLC lists, without sound-only formats and those whose suffix usually means something else.
    static const QSet<QString> suffixes{
        "3g2",  "3gp",  "3gp2", "3gpp",  "amv",   "asf",  "avi",   "bik",   "divx",  "dv",  "f4v",  "flv", "gvi",
        "gxf",  "ivf",  "m1v",  "m2t",   "m2ts",  "m2v",  "m4v",   "mkv",   "mov",   "mp2v", "mp4", "mp4v", "mpe",
        "mpeg", "mpeg1", "mpeg2", "mpeg4", "mpg", "mpv2", "mts",   "mtv",   "mxf",   "nsv", "nuv",  "ogm", "ogv",
        "ogx",  "qt",   "rm",   "rmvb",  "thp",   "tod",  "tp",    "trp",   "ts",    "tts", "vob",  "vro", "webm",
        "wm",   "wmv",  "wtv",  "xesc",  "y4m"};
    return suffixes;
}

bool Formats::isSupported(const QString &path)
{
    return pictures().contains(suffixOf(path)) || isVideo(path);
}

bool Formats::isVideo(const QString &path)
{
    static const QSet<QString> ambiguous{"ts", "mts"}; // TypeScript, Qt translations
    const QString suffix = suffixOf(path);
    return videos().contains(suffix) && (!ambiguous.contains(suffix) || hasVideoContent(path));
}

bool Formats::opensAsVideo(const QString &path)
{
    const QString suffix = suffixOf(path);
    return !pictures().contains(suffix) && (isVideo(path) || (!videos().contains(suffix) && hasVideoContent(path)));
}

bool Formats::isJpeg(const QString &path)
{
    static const QSet<QString> suffixes{"jpg", "jpeg", "jpe", "jfif"};
    return suffixes.contains(suffixOf(path));
}

bool Formats::isWritable(const QString &path)
{
    static const QSet<QString> suffixes{"png", "bmp", "dib", "tif", "tiff", "webp"};
    return isJpeg(path) || suffixes.contains(suffixOf(path));
}

bool Formats::canHaveAlpha(const QString &path)
{
    const QString suffix = suffixOf(path);
    return !isJpeg(path) && suffix != "bmp" && suffix != "dib";
}

QStringList Formats::nameFilters(const QSet<QString> &suffixes)
{
    QStringList filters;
    for (const QString &suffix : suffixes)
        filters << "*." + suffix;
    filters.sort();
    return filters;
}
