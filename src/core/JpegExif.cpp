#include "JpegExif.h"

#include <QFile>

#include <algorithm>

namespace {

constexpr quint16 TagOrientation = 0x0112;
constexpr quint16 TagDateTime = 0x0132;
constexpr quint16 TagExifIfd = 0x8769;
constexpr quint16 TagDateTimeOriginal = 0x9003;
constexpr quint16 TagDateTimeDigitized = 0x9004;
constexpr int ExifHeaderSize = 6; // "Exif\0\0"
constexpr int MaxSegmentPayload = 65533;

const QByteArray exifHeader("Exif\0\0", ExifHeaderSize);

struct Segment
{
    quint8 marker = 0;
    qsizetype start = 0;   // offset of the 0xFF byte
    qsizetype payload = 0; // offset of the data after the length field
    qsizetype size = 0;    // payload size
};

quint8 byteAt(const QByteArray &data, qsizetype pos)
{
    return static_cast<quint8>(data.at(pos));
}

// Walks the marker segments up to the start of the compressed data.
template<typename Visitor>
bool forEachSegment(const QByteArray &data, Visitor visit)
{
    if (data.size() < 4 || byteAt(data, 0) != 0xFF || byteAt(data, 1) != 0xD8)
        return false;
    qsizetype pos = 2;
    while (pos + 4 <= data.size()) {
        if (byteAt(data, pos) != 0xFF)
            return true;
        const quint8 marker = byteAt(data, pos + 1);
        if (marker == 0xFF) { // fill byte
            ++pos;
            continue;
        }
        if (marker == 0xDA || marker == 0xD9)
            return true;
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
            pos += 2;
            continue;
        }
        const qsizetype length = (byteAt(data, pos + 2) << 8) | byteAt(data, pos + 3);
        if (length < 2)
            return true;
        const Segment segment{marker, pos, pos + 4, length - 2};
        if (!visit(segment))
            return true;
        pos += 2 + length;
    }
    return true;
}

bool isExif(const QByteArray &data, const Segment &segment)
{
    return segment.marker == 0xE1 && segment.size >= ExifHeaderSize + 8
        && segment.payload + segment.size <= data.size()
        && data.mid(segment.payload, ExifHeaderSize) == exifHeader;
}

// Bounds-checked view of a TIFF block. Offsets are relative to the TIFF header.
class Tiff
{
public:
    explicit Tiff(QByteArray &data, qsizetype base) : m_data(data), m_base(base)
    {
        if (!inside(0, 8))
            return;
        const QByteArray order = data.mid(base, 2);
        if (order != "II" && order != "MM")
            return;
        m_little = order == "II";
        m_valid = u16(2) == 42;
    }

    bool valid() const { return m_valid; }
    qsizetype size() const { return m_data.size() - m_base; }
    bool inside(qsizetype pos, qsizetype count) const
    {
        return pos >= 0 && count >= 0 && pos <= size() - count;
    }
    quint16 u16(qsizetype pos) const
    {
        if (!inside(pos, 2))
            return 0;
        const int a = byteAt(m_data, m_base + pos), b = byteAt(m_data, m_base + pos + 1);
        return static_cast<quint16>(m_little ? (b << 8 | a) : (a << 8 | b));
    }
    quint32 u32(qsizetype pos) const
    {
        if (!inside(pos, 4))
            return 0;
        const quint32 a = u16(pos), b = u16(pos + 2);
        return m_little ? (b << 16 | a) : (a << 16 | b);
    }
    void setU16(qsizetype pos, quint16 value)
    {
        if (!inside(pos, 2))
            return;
        const char low = static_cast<char>(value & 0xFF), high = static_cast<char>(value >> 8);
        m_data[m_base + pos] = m_little ? low : high;
        m_data[m_base + pos + 1] = m_little ? high : low;
    }
    void setU32(qsizetype pos, quint32 value)
    {
        const quint16 low = value & 0xFFFF, high = value >> 16;
        setU16(pos, m_little ? low : high);
        setU16(pos + 2, m_little ? high : low);
    }
    quint32 firstIfd() const { return u32(4); }

    // Offset of the 12-byte directory entry, or -1.
    qsizetype findEntry(quint32 ifd, quint16 tag) const
    {
        if (ifd < 8 || !inside(ifd, 2))
            return -1;
        const int count = u16(ifd);
        for (int i = 0; i < count; ++i) {
            const qsizetype entry = qsizetype(ifd) + 2 + i * 12;
            if (!inside(entry, 12))
                return -1;
            if (u16(entry) == tag)
                return entry;
        }
        return -1;
    }
    QByteArray ascii(qsizetype entry) const
    {
        if (entry < 0 || u16(entry + 2) != 2)
            return {};
        const quint32 count = u32(entry + 4);
        if (count == 0 || count > 1024)
            return {};
        const qsizetype pos = count <= 4 ? entry + 8 : qsizetype(u32(entry + 8));
        if (!inside(pos, count))
            return {};
        QByteArray text = m_data.mid(m_base + pos, count);
        const qsizetype end = text.indexOf('\0');
        return end >= 0 ? text.left(end) : text;
    }

private:
    QByteArray &m_data;
    qsizetype m_base = 0;
    bool m_little = true;
    bool m_valid = false;
};

QDateTime parseDate(const QByteArray &text)
{
    const QDateTime date =
        QDateTime::fromString(QString::fromLatin1(text).trimmed().left(19), "yyyy:MM:dd HH:mm:ss");
    return date.isValid() && date.date().year() >= 1900 ? date : QDateTime();
}

void readExif(QByteArray exif, JpegExif::Info &info)
{
    const Tiff tiff(exif, ExifHeaderSize);
    if (!tiff.valid())
        return;
    const quint32 ifd0 = tiff.firstIfd();
    if (const qsizetype entry = tiff.findEntry(ifd0, TagOrientation); entry >= 0) {
        const int value = tiff.u16(entry + 8);
        if (value >= 1 && value <= 8)
            info.orientation = value;
    }
    if (const qsizetype entry = tiff.findEntry(ifd0, TagExifIfd); entry >= 0) {
        const quint32 exifIfd = tiff.u32(entry + 8);
        info.taken = parseDate(tiff.ascii(tiff.findEntry(exifIfd, TagDateTimeOriginal)));
        if (!info.taken.isValid())
            info.taken = parseDate(tiff.ascii(tiff.findEntry(exifIfd, TagDateTimeDigitized)));
    }
    if (!info.taken.isValid())
        info.taken = parseDate(tiff.ascii(tiff.findEntry(ifd0, TagDateTime)));
}

QByteArray app1(const QByteArray &payload)
{
    QByteArray segment;
    segment.reserve(payload.size() + 4);
    const int length = int(payload.size()) + 2;
    segment.append('\xFF').append('\xE1');
    segment.append(static_cast<char>(length >> 8)).append(static_cast<char>(length & 0xFF));
    segment.append(payload);
    return segment;
}

QByteArray minimalExif(int orientation)
{
    QByteArray exif = exifHeader;
    exif.append(QByteArray::fromHex("49492A0008000000" // little-endian header, IFD at 8
                                    "0100"             // one entry
                                    "120103000100000001000000"
                                    "00000000"));
    exif[ExifHeaderSize + 18] = static_cast<char>(orientation);
    return exif;
}

// Rewrites IFD0 at the end of the block with an orientation entry added.
bool addOrientationEntry(QByteArray &exif, int orientation)
{
    const bool little = exif.mid(ExifHeaderSize, 2) == "II";
    quint32 ifd0 = 0;
    int count = 0;
    {
        const Tiff tiff(exif, ExifHeaderSize);
        ifd0 = tiff.firstIfd();
        count = tiff.u16(ifd0);
        if (ifd0 < 8 || !tiff.inside(ifd0, 2 + count * 12 + 4))
            return false;
    }
    const qsizetype source = ExifHeaderSize + qsizetype(ifd0);
    QByteArray entry(12, '\0');
    const auto put16 = [&](int pos, quint16 value) {
        entry[pos] = static_cast<char>(little ? value & 0xFF : value >> 8);
        entry[pos + 1] = static_cast<char>(little ? value >> 8 : value & 0xFF);
    };
    put16(0, TagOrientation);
    put16(2, 3); // SHORT
    put16(little ? 4 : 6, 1);
    put16(8, static_cast<quint16>(orientation));

    if ((exif.size() - ExifHeaderSize) % 2)
        exif.append('\0');
    const quint32 target = quint32(exif.size() - ExifHeaderSize);

    QByteArray directory = exif.mid(source, 2);
    bool inserted = false;
    for (int i = 0; i < count; ++i) {
        const QByteArray current = exif.mid(source + 2 + i * 12, 12);
        const auto high = static_cast<quint8>(current[little ? 1 : 0]);
        const auto low = static_cast<quint8>(current[little ? 0 : 1]);
        if (!inserted && ((high << 8) | low) > TagOrientation) {
            directory.append(entry);
            inserted = true;
        }
        directory.append(current);
    }
    if (!inserted)
        directory.append(entry);
    directory.append(exif.mid(source + 2 + count * 12, 4));

    exif.append(directory);
    Tiff tiff(exif, ExifHeaderSize);
    tiff.setU16(target, static_cast<quint16>(count + 1));
    tiff.setU32(4, target);
    return exif.size() <= MaxSegmentPayload;
}

} // namespace

JpegExif::Info JpegExif::parse(const QByteArray &jpeg)
{
    Info info;
    info.valid = forEachSegment(jpeg, [&](const Segment &segment) {
        if (isExif(jpeg, segment)) {
            readExif(jpeg.mid(segment.payload, segment.size), info);
        } else if (segment.marker >= 0xC0 && segment.marker <= 0xCF && segment.marker != 0xC4
                   && segment.marker != 0xC8 && segment.marker != 0xCC
                   && segment.payload + 5 <= jpeg.size()) {
            info.size = {(byteAt(jpeg, segment.payload + 3) << 8) | byteAt(jpeg, segment.payload + 4),
                         (byteAt(jpeg, segment.payload + 1) << 8) | byteAt(jpeg, segment.payload + 2)};
            return false;
        }
        return true;
    });
    return info;
}

JpegExif::Info JpegExif::read(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    // Large previews in APP segments can push the frame header far into the file.
    Info info;
    for (const qint64 amount : {qint64(128 * 1024), qint64(2 * 1024 * 1024), qint64(16 * 1024 * 1024)}) {
        file.seek(0);
        const QByteArray head = file.read(amount);
        info = parse(head);
        if (!info.valid || info.size.isValid() || head.size() < amount)
            break;
    }
    return info;
}

int JpegExif::rotated(int orientation, int quarterTurns)
{
    static constexpr int next[9] = {6, 6, 7, 8, 5, 2, 3, 4, 1};
    if (orientation < 1 || orientation > 8)
        orientation = 1;
    for (int i = ((quarterTurns % 4) + 4) % 4; i > 0; --i)
        orientation = next[orientation];
    return orientation;
}

QByteArray JpegExif::extractExif(const QByteArray &jpeg)
{
    QByteArray exif;
    forEachSegment(jpeg, [&](const Segment &segment) {
        if (!isExif(jpeg, segment))
            return true;
        exif = jpeg.mid(segment.payload, segment.size);
        return false;
    });
    return exif;
}

bool JpegExif::setOrientation(QByteArray &jpeg, int orientation)
{
    if (orientation < 1 || orientation > 8)
        return false;
    Segment found;
    qsizetype insertAt = 2;
    const bool valid = forEachSegment(jpeg, [&](const Segment &segment) {
        if (isExif(jpeg, segment)) {
            found = segment;
            return false;
        }
        if (segment.marker == 0xE0) // keep JFIF first
            insertAt = segment.payload + segment.size;
        return true;
    });
    if (!valid || insertAt > jpeg.size())
        return false;
    if (!found.size) {
        if (orientation != 1)
            jpeg.insert(insertAt, app1(minimalExif(orientation)));
        return true;
    }

    QByteArray exif = jpeg.mid(found.payload, found.size);
    Tiff tiff(exif, ExifHeaderSize);
    if (!tiff.valid())
        return false;
    if (const qsizetype entry = tiff.findEntry(tiff.firstIfd(), TagOrientation); entry >= 0) {
        tiff.setU16(entry + 2, 3);
        tiff.setU32(entry + 4, 1);
        tiff.setU16(entry + 8, static_cast<quint16>(orientation));
        tiff.setU16(entry + 10, 0);
    } else if (!addOrientationEntry(exif, orientation)) {
        return false;
    }
    jpeg.replace(found.start, found.size + 4, app1(exif));
    return true;
}

QByteArray JpegExif::normalizedExif(QByteArray exif)
{
    if (exif.isEmpty())
        return exif;
    Tiff tiff(exif, ExifHeaderSize);
    if (!tiff.valid())
        return {};
    const quint32 ifd0 = tiff.firstIfd();
    if (const qsizetype entry = tiff.findEntry(ifd0, TagOrientation); entry >= 0) {
        tiff.setU16(entry + 2, 3);
        tiff.setU32(entry + 4, 1);
        tiff.setU16(entry + 8, 1);
        tiff.setU16(entry + 10, 0);
    }
    // Dropping the link to IFD1 detaches the embedded thumbnail of the unedited picture.
    tiff.setU32(qsizetype(ifd0) + 2 + tiff.u16(ifd0) * 12, 0);
    return exif;
}

QByteArray JpegExif::withExif(const QByteArray &jpeg, const QByteArray &exif)
{
    if (exif.isEmpty() || exif.size() > MaxSegmentPayload)
        return jpeg;
    qsizetype insertAt = 2;
    const bool valid = forEachSegment(jpeg, [&](const Segment &segment) {
        if (segment.marker == 0xE0)
            insertAt = segment.payload + segment.size;
        return segment.marker == 0xE0;
    });
    if (!valid)
        return jpeg;
    QByteArray result = jpeg;
    result.insert(insertAt, app1(exif));
    return result;
}
