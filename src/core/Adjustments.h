#pragma once

#include <QImage>
#include <QList>
#include <QPointF>
#include <QString>

// Tone and colour controls. All amounts are in [-1, 1] unless noted; 0 means unchanged.
struct ToneSettings
{
    double light = 0;
    double contrast = 0;
    double exposure = 0;
    double highlights = 0;
    double shadows = 0;
    double color = 0;
    double tint = 0;
    double warmth = 0;
    double clarity = 0;
    double vignette = 0;

    double enhance = 0; // strength of the automatic correction, 0…1
    int filter = 0;     // index into Adjustments::filterNames()
    double filterStrength = 1;

    bool operator==(const ToneSettings &) const = default;
    bool isNeutral() const;
};

// Correction derived once from a picture's histogram.
struct AutoLevels
{
    double black = 0;
    double white = 1;
    double gamma = 1;
    double saturation = 0;
};

struct Retouch
{
    enum Kind { SpotFix, RedEye };
    Kind kind = SpotFix;
    QPointF center;    // in source pixels
    double radius = 0; // in source pixels

    bool operator==(const Retouch &) const = default;
};

namespace Adjustments {

QStringList filterNames(); // untranslated; the first one is "Original"

AutoLevels analyze(const QImage &image);
QImage apply(const QImage &image, const ToneSettings &settings, const AutoLevels &levels);
QImage retouched(QImage image, const QList<Retouch> &operations);

} // namespace Adjustments
