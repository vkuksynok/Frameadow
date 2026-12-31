#include "Adjustments.h"

#include <QColorSpace>
#include <QtConcurrent>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <vector>

namespace {

struct FilterPreset
{
    const char *name;
    double exposure;
    double contrast;
    double saturation; // -1 removes all colour
    double warmth;
    double tint;
    double fade;       // lifts the blacks, 0…1
    double shadowTone[3];
    double highlightTone[3];
    double vignette;
};

constexpr FilterPreset presets[] = {
    {QT_TRANSLATE_NOOP("Filters", "Original"),  0.00,  0.00,  0.00,  0.00,  0.00, 0.00, {0, 0, 0}, {0, 0, 0}, 0},
    {QT_TRANSLATE_NOOP("Filters", "Sauna"),     0.05,  0.10,  0.05,  0.45,  0.08, 0.06, {.05, .01, -.03}, {.05, .02, -.05}, 0},
    {QT_TRANSLATE_NOOP("Filters", "Golden"),    0.08,  0.05,  0.15,  0.35, -0.05, 0.00, {.02, .01, -.04}, {.07, .05, -.08}, 0},
    {QT_TRANSLATE_NOOP("Filters", "Sunscreen"), 0.15, -0.05,  0.10,  0.20,  0.00, 0.10, {.03, .02, .00}, {.05, .04, -.02}, 0},
    {QT_TRANSLATE_NOOP("Filters", "Vanilla"),   0.10, -0.12, -0.15,  0.15,  0.02, 0.16, {.04, .03, .02}, {.03, .02, -.03}, 0},
    {QT_TRANSLATE_NOOP("Filters", "Rose"),      0.06, -0.05, -0.05,  0.10,  0.25, 0.10, {.04, .00, .03}, {.05, -.01, .02}, 0},
    {QT_TRANSLATE_NOOP("Filters", "Arctic"),    0.06,  0.08, -0.15, -0.45,  0.00, 0.04, {-.03, .01, .05}, {-.03, .01, .05}, 0},
    {QT_TRANSLATE_NOOP("Filters", "Denim"),     0.00,  0.10, -0.10, -0.25,  0.05, 0.08, {-.02, .01, .09}, {.03, .02, -.03}, 0},
    {QT_TRANSLATE_NOOP("Filters", "Lagoon"),    0.02,  0.08,  0.10, -0.15, -0.12, 0.05, {-.04, .05, .06}, {.05, .03, -.04}, 0},
    {QT_TRANSLATE_NOOP("Filters", "Forest"),    0.00,  0.15,  0.05, -0.05, -0.20, 0.04, {-.02, .04, .00}, {.03, .03, -.05}, .15},
    {QT_TRANSLATE_NOOP("Filters", "Vivid"),     0.03,  0.20,  0.40,  0.05,  0.00, 0.00, {0, 0, 0}, {0, 0, 0}, 0},
    {QT_TRANSLATE_NOOP("Filters", "Film"),      0.00,  0.12, -0.20,  0.08,  0.00, 0.14, {.00, .03, .05}, {.06, .03, -.04}, .20},
    {QT_TRANSLATE_NOOP("Filters", "Sepia"),     0.02,  0.02, -1.00,  0.00,  0.00, 0.08, {.09, .03, -.05}, {.10, .04, -.08}, .10},
    {QT_TRANSLATE_NOOP("Filters", "Slate"),     0.00,  0.05, -0.75, -0.15,  0.00, 0.10, {-.01, .00, .03}, {.00, .00, .01}, 0},
    {QT_TRANSLATE_NOOP("Filters", "Silver"),    0.08,  0.02, -1.00,  0.00,  0.00, 0.10, {0, 0, 0}, {0, 0, 0}, 0},
    {QT_TRANSLATE_NOOP("Filters", "Noir"),     -0.04,  0.40, -1.00,  0.00,  0.00, 0.00, {0, 0, 0}, {0, 0, 0}, .30},
};

float clamp01(float value) { return std::clamp(value, 0.0f, 1.0f); }

float smoothstep(float low, float high, float x)
{
    const float t = clamp01((x - low) / (high - low));
    return t * t * (3 - 2 * t);
}

double toLinear(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
double toGamma(double v) { return v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }

// Exposure in linear light with a soft shoulder, so that bright areas roll off instead of clipping.
double expose(double v, double stops)
{
    if (stops == 0)
        return v;
    double linear = toLinear(std::clamp(v, 0.0, 1.0)) * std::exp2(stops);
    if (stops > 0) {
        constexpr double knee = 0.7;
        if (linear > knee)
            linear = knee + (1 - knee) * (1 - std::exp(-(linear - knee) / (1 - knee)));
    }
    return toGamma(std::min(linear, 1.0));
}

double addContrast(double v, double amount)
{
    if (amount == 0)
        return v;
    v = std::clamp(v, 0.0, 1.0);
    if (amount < 0)
        return 0.5 + (v - 0.5) * (1 + amount * 0.6);
    const double curve = v < 0.5 ? 2 * v * v : 1 - 2 * (1 - v) * (1 - v);
    return v + (curve - v) * amount;
}

using Curve = std::array<float, 256>;

template<typename Function>
Curve makeCurve(Function function)
{
    Curve curve;
    for (int i = 0; i < 256; ++i)
        curve[size_t(i)] = float(function(i / 255.0));
    return curve;
}

float lookup(const Curve &curve, float v)
{
    const float position = clamp01(v) * 255.0f;
    const int index = std::min(int(position), 254);
    const float fraction = position - float(index);
    return curve[size_t(index)] + (curve[size_t(index) + 1] - curve[size_t(index)]) * fraction;
}

float luminance(float r, float g, float b) { return 0.299f * r + 0.587f * g + 0.114f * b; }

template<typename Function>
void forEachBand(int height, Function function)
{
    const int bands = std::min(height, QThread::idealThreadCount() * 2);
    if (bands <= 1 || height < 64) {
        function(0, height);
        return;
    }
    QList<int> indexes(bands);
    std::iota(indexes.begin(), indexes.end(), 0);
    QtConcurrent::blockingMap(indexes, [&](int i) {
        function(int(qint64(height) * i / bands), int(qint64(height) * (i + 1) / bands));
    });
}

// Two box passes along each axis approximate a wide Gaussian in constant time per pixel.
std::vector<float> blurredLuminance(const QImage &image, int radius)
{
    const int width = image.width(), height = image.height();
    std::vector<float> plane(size_t(width) * size_t(height));
    forEachBand(height, [&](int from, int to) {
        for (int y = from; y < to; ++y) {
            const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
            float *out = plane.data() + size_t(y) * size_t(width);
            for (int x = 0; x < width; ++x)
                out[x] = luminance(float(qRed(line[x])), float(qGreen(line[x])), float(qBlue(line[x]))) / 255.0f;
        }
    });

    const auto blurLine = [radius](const float *in, float *out, int count, int stride) {
        const float scale = 1.0f / float(2 * radius + 1);
        const auto at = [&](int i) { return in[size_t(std::clamp(i, 0, count - 1))]; };
        double sum = 0;
        for (int i = -radius; i <= radius; ++i)
            sum += at(i);
        for (int i = 0; i < count; ++i) {
            out[size_t(i) * size_t(stride)] = float(sum) * scale;
            sum += at(i + radius + 1) - at(i - radius);
        }
    };
    // Each pass writes the transposed plane, so rows and columns are both read sequentially.
    std::vector<float> other(plane.size());
    int w = width, h = height;
    for (int pass = 0; pass < 4; ++pass) {
        forEachBand(h, [&](int from, int to) {
            for (int y = from; y < to; ++y)
                blurLine(plane.data() + size_t(y) * size_t(w), other.data() + y, w, h);
        });
        plane.swap(other);
        std::swap(w, h);
    }
    return plane;
}

void fixRedEye(QImage &image, const Retouch &operation)
{
    const double radius = std::max(1.0, operation.radius);
    const QRect area = QRectF(operation.center.x() - radius, operation.center.y() - radius,
                              2 * radius, 2 * radius).toAlignedRect().intersected(image.rect());
    for (int y = area.top(); y <= area.bottom(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = area.left(); x <= area.right(); ++x) {
            const double distance =
                std::hypot(x + 0.5 - operation.center.x(), y + 0.5 - operation.center.y()) / radius;
            if (distance >= 1)
                continue;
            const int r = qRed(line[x]), g = qGreen(line[x]), b = qBlue(line[x]);
            const double other = std::max(1.0, (g + b) / 2.0);
            const float redness = smoothstep(1.5f, 2.1f, float(r / other));
            const float mask = redness * (1 - smoothstep(0.8f, 1.0f, float(distance)));
            if (mask <= 0)
                continue;
            // A pupil is close to neutral and dark.
            const double target = other * 0.75;
            line[x] = qRgba(int(r + (target - r) * mask), int(g + (target - g) * mask * 0.6),
                            int(b + (target - b) * mask * 0.6), qAlpha(line[x]));
        }
    }
}

// Replaces a spot with the best matching patch nearby, shifted to the colour of its surroundings.
void fixSpot(QImage &image, const Retouch &operation)
{
    const int radius = std::max(2, int(std::ceil(operation.radius)));
    const QPoint center = operation.center.toPoint();
    const int border = std::max(2, radius / 4);
    const int outer = radius + border;
    const QImage source = image.copy(); // patches must come from untouched pixels
    const QRect bounds = source.rect();
    if (!bounds.contains(center))
        return;
    // Unlike QImage::pixel() this leaves premultiplied colours as they are stored.
    const auto pixelAt = [&source](const QPoint &point) {
        return reinterpret_cast<const QRgb *>(source.constScanLine(point.y()))[point.x()];
    };

    QList<QPoint> ring;
    const int samples = std::clamp(outer * 4, 24, 256);
    for (int i = 0; i < samples; ++i) {
        const double angle = 2 * std::numbers::pi * i / samples;
        for (const double r : {radius + border * 0.3, double(outer)})
            ring << QPoint(qRound(std::cos(angle) * r), qRound(std::sin(angle) * r));
    }

    const auto difference = [&](QPoint candidate, double mean[3]) {
        double sum[3] = {}, squares = 0;
        int count = 0;
        for (const QPoint &offset : std::as_const(ring)) {
            const QPoint a = center + offset, b = candidate + offset;
            if (!bounds.contains(a))
                continue;
            if (!bounds.contains(b))
                return std::numeric_limits<double>::max();
            const QRgb p = pixelAt(a), q = pixelAt(b);
            const double d[3] = {double(qRed(p) - qRed(q)), double(qGreen(p) - qGreen(q)),
                                 double(qBlue(p) - qBlue(q))};
            for (int c = 0; c < 3; ++c) {
                sum[c] += d[c];
                squares += d[c] * d[c];
            }
            ++count;
        }
        if (!count)
            return std::numeric_limits<double>::max();
        double offsetCost = 0;
        for (int c = 0; c < 3; ++c) {
            mean[c] = sum[c] / count;
            offsetCost += mean[c] * mean[c];
        }
        return squares / count + offsetCost; // prefer patches that need little correction
    };

    QPoint best;
    double bestCost = std::numeric_limits<double>::max(), shift[3] = {};
    for (const double distance : {2.2, 2.8, 3.6, 4.6}) {
        for (int i = 0; i < 24; ++i) {
            const double angle = 2 * std::numbers::pi * i / 24;
            const QPoint candidate = center
                + QPoint(qRound(std::cos(angle) * distance * outer), qRound(std::sin(angle) * distance * outer));
            double mean[3] = {};
            if (const double cost = difference(candidate, mean); cost < bestCost) {
                bestCost = cost;
                best = candidate;
                std::copy(mean, mean + 3, shift);
            }
        }
    }
    if (bestCost == std::numeric_limits<double>::max())
        return;

    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
            const QPoint target = center + QPoint(dx, dy), from = best + QPoint(dx, dy);
            if (!bounds.contains(target) || !bounds.contains(from))
                continue;
            const float weight = 1 - smoothstep(0.7f, 1.0f, float(std::hypot(dx, dy) / radius));
            if (weight <= 0)
                continue;
            const QRgb old = pixelAt(target), patch = pixelAt(from);
            const int limit = source.hasAlphaChannel() ? qAlpha(old) : 255;
            const auto mix = [weight, limit](int a, double b) {
                return std::clamp(int(a + (b - a) * weight + 0.5), 0, limit);
            };
            reinterpret_cast<QRgb *>(image.scanLine(target.y()))[target.x()] =
                qRgba(mix(qRed(old), qRed(patch) + shift[0]), mix(qGreen(old), qGreen(patch) + shift[1]),
                      mix(qBlue(old), qBlue(patch) + shift[2]), qAlpha(old));
        }
    }
}

} // namespace

bool ToneSettings::isNeutral() const
{
    ToneSettings neutral;
    neutral.filterStrength = filterStrength;
    ToneSettings self = *this;
    if (filterStrength == 0)
        self.filter = 0;
    return self == neutral;
}

QStringList Adjustments::filterNames()
{
    QStringList names;
    for (const FilterPreset &preset : presets)
        names << QString::fromLatin1(preset.name);
    return names;
}

AutoLevels Adjustments::analyze(const QImage &source)
{
    AutoLevels levels;
    if (source.isNull())
        return levels;
    const QImage image = source.scaled(QSize(320, 320).boundedTo(source.size()), Qt::KeepAspectRatio,
                                       Qt::FastTransformation).convertToFormat(QImage::Format_RGB32);
    std::array<int, 256> histogram{};
    double sum = 0, saturation = 0;
    for (int y = 0; y < image.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const int r = qRed(line[x]), g = qGreen(line[x]), b = qBlue(line[x]);
            const float l = luminance(float(r), float(g), float(b));
            ++histogram[size_t(std::clamp(int(l + 0.5f), 0, 255))];
            sum += l / 255.0;
            const int high = std::max({r, g, b}), low = std::min({r, g, b});
            saturation += high ? double(high - low) / high : 0;
        }
    }
    const double total = double(image.width()) * image.height();
    const auto percentile = [&](double share) {
        double seen = 0;
        for (int i = 0; i < 256; ++i) {
            seen += histogram[size_t(i)];
            if (seen >= share * total)
                return i / 255.0;
        }
        return 1.0;
    };
    levels.black = std::min(percentile(0.005), 0.25);
    levels.white = std::max(percentile(0.995), 0.6);
    const double mean = std::clamp((sum / total - levels.black) / (levels.white - levels.black), 0.05, 0.95);
    // Move the average a good part of the way towards a pleasant mid-tone.
    levels.gamma = std::clamp(std::pow(std::log(0.47) / std::log(mean), 0.55), 0.6, 1.5);
    levels.saturation = std::clamp(0.45 - saturation / total, 0.0, 0.35) * 0.7;
    return levels;
}

QImage Adjustments::apply(const QImage &source, const ToneSettings &s, const AutoLevels &levels)
{
    if (source.isNull() || s.isNeutral())
        return source;

    const FilterPreset &filter = presets[size_t(std::clamp<int>(s.filter, 0, int(std::size(presets)) - 1))];
    const double f = std::clamp(s.filterStrength, 0.0, 1.0);

    // Everything that depends on a single channel value collapses into one curve.
    const Curve tone = makeCurve([&](double v) {
        if (s.enhance > 0) {
            const double level = std::clamp((v - levels.black) / (levels.white - levels.black), 0.0, 1.0);
            v += (std::pow(level, levels.gamma) - v) * s.enhance;
        }
        v = expose(v, s.exposure * 1.6);
        v = std::pow(std::clamp(v, 0.0, 1.0), std::exp2(-s.light * 0.9));
        v = addContrast(v, s.contrast);
        v = expose(v, filter.exposure * 1.6 * f);
        v = addContrast(v, filter.contrast * f);
        return v + (1 - v) * filter.fade * 0.6 * f * (1 - v);
    });
    // Highlights and shadows work on luminance to keep hues intact.
    const Curve zones = makeCurve([&](double l) {
        const double high = smoothstep(0.35f, 0.95f, float(l)), low = 1 - smoothstep(0.05f, 0.65f, float(l));
        const double result = l + s.highlights * high * 0.28 * (1 - 0.35 * l) + s.shadows * low * 0.35 * std::sqrt(l);
        return std::clamp(result, 0.0, 1.0);
    });
    const bool useZones = s.highlights != 0 || s.shadows != 0;

    const auto saturation = float((1 + (s.color < 0 ? s.color : s.color * 1.2)) * (1 + levels.saturation * s.enhance)
                                  * (1 + filter.saturation * f));
    const double warmth = s.warmth + filter.warmth * f, tint = s.tint + filter.tint * f;
    const auto gainR = float(1 + 0.18 * warmth + 0.05 * tint);
    const auto gainG = float(1 + 0.02 * warmth - 0.13 * tint);
    const auto gainB = float(1 - 0.20 * warmth + 0.05 * tint);
    float shadowTone[3], highlightTone[3];
    bool useSplitTone = false;
    for (int c = 0; c < 3; ++c) {
        shadowTone[c] = float(filter.shadowTone[c] * f);
        highlightTone[c] = float(filter.highlightTone[c] * f);
        useSplitTone = useSplitTone || shadowTone[c] != 0 || highlightTone[c] != 0;
    }

    const int width = source.width(), height = source.height();
    const auto clarity = float(s.clarity);
    std::vector<float> blurred;
    if (clarity != 0) {
        try {
            blurred = blurredLuminance(source, std::max(2, std::max(width, height) / 60));
        } catch (const std::bad_alloc &) {
            return {};
        }
    }

    const auto vignette = float(s.vignette + filter.vignette * f);
    const bool premultiplied = source.format() == QImage::Format_ARGB32_Premultiplied;
    QImage result = source.convertToFormat(premultiplied ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    result.detach();
    if (result.isNull()) // out of memory
        return {};
    uchar *const bits = result.bits();
    const qsizetype stride = result.bytesPerLine();

    forEachBand(height, [&](int from, int to) {
        for (int y = from; y < to; ++y) {
            auto *line = reinterpret_cast<QRgb *>(bits + y * stride);
            const float ny = (float(y) + 0.5f) / float(height) * 2 - 1;
            for (int x = 0; x < width; ++x) {
                const QRgb pixel = line[x];
                float r = tone[size_t(qRed(pixel))], g = tone[size_t(qGreen(pixel))], b = tone[size_t(qBlue(pixel))];

                if (clarity != 0) {
                    const float original = luminance(float(qRed(pixel)), float(qGreen(pixel)), float(qBlue(pixel))) / 255.0f;
                    const float detail = original - blurred[size_t(y) * size_t(width) + size_t(x)];
                    const float midtones = 1 - std::abs(2 * original - 1) * 0.6f;
                    const float boost = detail * clarity * 0.9f * midtones;
                    r += boost;
                    g += boost;
                    b += boost;
                }
                if (useZones) {
                    const float l = clamp01(luminance(r, g, b));
                    const float target = lookup(zones, l);
                    if (l > 0.02f) {
                        const float gain = target / l;
                        r *= gain;
                        g *= gain;
                        b *= gain;
                    } else {
                        r += target - l;
                        g += target - l;
                        b += target - l;
                    }
                }

                r *= gainR;
                g *= gainG;
                b *= gainB;
                float l = luminance(r, g, b);
                r = l + (r - l) * saturation;
                g = l + (g - l) * saturation;
                b = l + (b - l) * saturation;

                if (useSplitTone) {
                    l = clamp01(l);
                    const float low = (1 - l) * (1 - l), high = l * l;
                    r += shadowTone[0] * low + highlightTone[0] * high;
                    g += shadowTone[1] * low + highlightTone[1] * high;
                    b += shadowTone[2] * low + highlightTone[2] * high;
                }
                if (vignette != 0) {
                    const float nx = (float(x) + 0.5f) / float(width) * 2 - 1;
                    const float edge = smoothstep(0.35f, 1.35f, std::sqrt(nx * nx + ny * ny));
                    if (vignette > 0) {
                        const float gain = 1 - vignette * 0.85f * edge;
                        r *= gain;
                        g *= gain;
                        b *= gain;
                    } else {
                        const float mix = -vignette * 0.85f * edge;
                        r += (1 - r) * mix;
                        g += (1 - g) * mix;
                        b += (1 - b) * mix;
                    }
                }
                line[x] = qRgba(int(clamp01(r) * 255 + 0.5f), int(clamp01(g) * 255 + 0.5f),
                                int(clamp01(b) * 255 + 0.5f), qAlpha(pixel));
            }
        }
    });
    if (premultiplied)
        result.convertTo(QImage::Format_ARGB32_Premultiplied);
    result.setColorSpace(source.colorSpace());
    return result;
}

QImage Adjustments::retouched(QImage image, const QList<Retouch> &operations)
{
    for (const Retouch &operation : operations) {
        if (operation.kind == Retouch::RedEye)
            fixRedEye(image, operation);
        else
            fixSpot(image, operation);
    }
    return image;
}
