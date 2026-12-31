#include "EditController.h"
#include "core/FileOps.h"
#include "core/Formats.h"
#include "core/ImageDecoder.h"
#include "core/ImageLoader.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QColorSpace>
#include <QPainter>

#include <cmath>
#include <functional>

namespace {

constexpr int PreviewSide = 1800;
constexpr int FilterThumbnailSide = 220;

struct ToneField
{
    const char *name;
    double ToneSettings::*member;
};

constexpr ToneField toneFields[] = {
    {"light", &ToneSettings::light},           {"contrast", &ToneSettings::contrast},
    {"exposure", &ToneSettings::exposure},     {"highlights", &ToneSettings::highlights},
    {"shadows", &ToneSettings::shadows},       {"color", &ToneSettings::color},
    {"tint", &ToneSettings::tint},             {"warmth", &ToneSettings::warmth},
    {"clarity", &ToneSettings::clarity},       {"vignette", &ToneSettings::vignette},
    {"enhance", &ToneSettings::enhance},       {"filterStrength", &ToneSettings::filterStrength},
};

QImage reduced(const QImage &image, int side)
{
    return qMax(image.width(), image.height()) <= side
        ? image : image.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

} // namespace

EditController::EditController(QObject *parent) : QObject(parent) { m_pool.setMaxThreadCount(2); }

EditController::~EditController() { m_pool.waitForDone(); }

bool EditController::isOverwritable() const { return Formats::isWritable(m_path) && !m_severalPages; }

void EditController::open(const QString &path, Mode mode)
{
    close();
    const quint64 session = ++m_session;
    m_path = path;
    m_mode = mode;
    m_loading = true;
    emit pathChanged();
    emit modeChanged();
    emit loadingChanged();

    const QImage cached = ImageLoader::instance()->cached(path).image;
    m_pool.start([this, session, path, cached] {
        const QImage full = cached.isNull() ? ImageDecoder::decode(path).image : cached;
        const QImage preview = reduced(full, PreviewSide);
        const AutoLevels levels = Adjustments::analyze(preview);
        const bool severalPages = FileOps::hasSeveralPages(path);
        QMetaObject::invokeMethod(this, [this, session, full, preview, levels, severalPages] {
            if (session != m_session)
                return;
            m_loading = false;
            emit loadingChanged();
            if (full.isNull()) {
                emit failed(tr("This file can't be edited."));
                return;
            }
            m_severalPages = severalPages;
            m_full = full;
            m_preview = preview;
            m_retouched = preview;
            m_levels = levels;
            m_state = {};
            m_state.crop = CropGeometry(full.size());
            m_original = m_state;
            stateChanged();
        }, Qt::QueuedConnection);

        const QImage small = reduced(preview, FilterThumbnailSide);
        QVariantList filters;
        const QStringList names = Adjustments::filterNames();
        for (int i = 0; i < names.size(); ++i) {
            ToneSettings settings;
            settings.filter = i;
            filters << QVariantMap{{"name", QCoreApplication::translate("Filters", names[i].toLatin1())},
                                   {"image", Adjustments::apply(small, settings, levels)}};
        }
        QMetaObject::invokeMethod(this, [this, session, filters] {
            if (session != m_session)
                return;
            m_filters = filters;
            emit filtersChanged();
        }, Qt::QueuedConnection);
    });
}

void EditController::close()
{
    ++m_session;
    m_path.clear();
    m_severalPages = false;
    if (m_loading) {
        m_loading = false;
        emit loadingChanged();
    }
    m_full = m_preview = m_retouched = m_cropImage = m_resultImage = {};
    m_retouchedWith.clear();
    m_filters.clear();
    m_state = m_original = {};
    m_undo.clear();
    m_redo.clear();
    m_inGesture = false;
    emit cropImageChanged();
    emit resultImageChanged();
    emit filtersChanged();
    emit changed();
}

void EditController::setMode(Mode mode)
{
    if (m_mode == mode)
        return;
    m_mode = mode;
    emit modeChanged();
    render();
}

// --- Changes ---------------------------------------------------------------------------------

template<typename Change>
void EditController::change(Change apply)
{
    const State before = m_state;
    apply(m_state);
    if (m_state == before)
        return;
    if (!m_inGesture) {
        m_undo << before;
        m_redo.clear();
    }
    stateChanged();
}

void EditController::stateChanged()
{
    refreshRetouched();
    emit changed();
    render();
}

void EditController::beginGesture()
{
    m_inGesture = true;
    m_gestureStart = m_state;
}

void EditController::endGesture()
{
    if (!m_inGesture)
        return;
    m_inGesture = false;
    if (m_state == m_gestureStart)
        return;
    m_undo << m_gestureStart;
    m_redo.clear();
    emit changed();
}

QVariantMap EditController::tone() const
{
    QVariantMap values{{"filter", m_state.tone.filter}};
    for (const ToneField &field : toneFields)
        values.insert(field.name, m_state.tone.*field.member);
    return values;
}

void EditController::setTone(const QString &name, double value)
{
    for (const ToneField &field : toneFields) {
        if (name == QLatin1String(field.name)) {
            change([&](State &state) { state.tone.*field.member = value; });
            return;
        }
    }
}

void EditController::setFilter(int index)
{
    change([&](State &state) {
        state.tone.filter = index;
        state.tone.filterStrength = 1;
    });
}

void EditController::setAngle(double degrees)
{
    change([&](State &state) { state.crop.setAngle(degrees); });
}

void EditController::setAspect(double aspect)
{
    change([&](State &state) { state.crop.setAspect(aspect); });
}

void EditController::rotate()
{
    change([](State &state) {
        state.quarterTurns = (state.quarterTurns + 1) % 4;
        state.crop.rotateClockwise();
    });
}

void EditController::flip()
{
    change([](State &state) {
        // Mirroring after a rotation equals mirroring first and rotating the other way.
        state.quarterTurns = (4 - state.quarterTurns) % 4;
        state.flipped = !state.flipped;
        state.crop.flipHorizontally();
    });
}

void EditController::moveCrop(double dx, double dy)
{
    change([&](State &state) {
        if (m_inGesture)
            state.crop = m_gestureStart.crop;
        state.crop.move(dx, dy);
    });
}

void EditController::resizeCrop(int edges, double dx, double dy)
{
    change([&](State &state) {
        if (m_inGesture)
            state.crop = m_gestureStart.crop;
        state.crop.resize(edges, dx, dy);
    });
}

void EditController::retouch(bool redEye, const QPointF &position, double radius)
{
    if (m_full.isNull())
        return;
    const QRectF frame = m_state.crop.rect();
    const QPointF inFrame = frame.topLeft() + QPointF(position.x() * frame.width(), position.y() * frame.height());
    Retouch operation;
    operation.kind = redEye ? Retouch::RedEye : Retouch::SpotFix;
    operation.center = sourceToFrame(m_full.size(), m_state).inverted().map(inFrame);
    operation.radius = radius * frame.width();
    change([&](State &state) { state.retouch << operation; });
}

void EditController::undo()
{
    if (m_undo.isEmpty())
        return;
    m_redo << m_state;
    m_state = m_undo.takeLast();
    stateChanged();
}

void EditController::redo()
{
    if (m_redo.isEmpty())
        return;
    m_undo << m_state;
    m_state = m_redo.takeLast();
    stateChanged();
}

void EditController::reset()
{
    change([this](State &state) { state = m_original; });
}

// --- Rendering -------------------------------------------------------------------------------

QTransform EditController::sourceToFrame(const QSizeF &source, const State &state)
{
    QTransform transform; // the last call is applied first
    transform.rotate(state.crop.angle());
    transform.rotate(90 * state.quarterTurns);
    if (state.flipped)
        transform.scale(-1, 1);
    transform.translate(-source.width() / 2, -source.height() / 2);
    return transform;
}

QImage EditController::oriented(const QImage &image, const State &state)
{
    QImage result = state.flipped ? image.flipped(Qt::Horizontal) : image;
    return state.quarterTurns ? result.transformed(QTransform().rotate(90 * state.quarterTurns)) : result;
}

QImage EditController::cropped(const QImage &image, const CropGeometry &crop)
{
    if (crop.isFull())
        return image;
    // The crop is measured on the full-size picture; `image` may be a reduced copy.
    const double scale = image.width() / crop.pictureSize().width();
    const QRectF frame(crop.rect().topLeft() * scale, crop.rect().size() * scale);
    if (crop.angle() == 0) {
        const QPointF corner = frame.topLeft() + QPointF(image.width() / 2.0, image.height() / 2.0);
        const QRect area(corner.toPoint(), QSize(qMax(1, qRound(frame.width())), qMax(1, qRound(frame.height()))));
        return image.copy(area.intersected(image.rect()));
    }
    QImage result(qMax(1, qRound(frame.width())), qMax(1, qRound(frame.height())), image.format());
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.translate(-frame.topLeft());
    painter.rotate(crop.angle());
    painter.drawImage(QPointF(-image.width() / 2.0, -image.height() / 2.0), image);
    painter.end();
    result.setColorSpace(image.colorSpace());
    return result;
}

QList<Retouch> EditController::scaled(QList<Retouch> operations, double factor)
{
    for (Retouch &operation : operations) {
        operation.center *= factor;
        operation.radius *= factor;
    }
    return operations;
}

void EditController::refreshRetouched()
{
    if (m_retouchedWith == m_state.retouch || m_full.isNull())
        return;
    const double factor = double(m_preview.width()) / m_full.width();
    m_retouched = Adjustments::retouched(m_preview, scaled(m_state.retouch, factor));
    m_retouchedWith = m_state.retouch;
}

void EditController::render()
{
    if (m_preview.isNull())
        return;
    if (m_rendering) {
        m_renderAgain = true;
        return;
    }
    m_rendering = true;
    m_pool.start([this, session = m_session, source = m_retouched, state = m_state, levels = m_levels,
                  whole = m_mode == Crop] {
        QImage image = oriented(source, state);
        if (!whole)
            image = cropped(image, state.crop);
        image = Adjustments::apply(image, state.tone, levels);
        QMetaObject::invokeMethod(this, [this, session, image, whole] {
            m_rendering = false;
            if (session == m_session) {
                (whole ? m_cropImage : m_resultImage) = image;
                whole ? emit cropImageChanged() : emit resultImageChanged();
            }
            if (m_renderAgain || session != m_session) {
                m_renderAgain = false;
                render();
            }
        }, Qt::QueuedConnection);
    });
}

// --- Saving ----------------------------------------------------------------------------------

void EditController::runSave(std::function<QImage()> picture, bool asCopy)
{
    if (m_saving || m_full.isNull())
        return;
    m_saving = true;
    emit savingChanged();
    const QString target = asCopy || !isOverwritable() ? FileOps::copyName(m_path, m_full.hasAlphaChannel()) : m_path;
    m_pool.start([this, picture, target, original = m_path] {
        QImage image;
        try {
            image = picture();
        } catch (const std::bad_alloc &) {
            // Reported below like every other picture that can't be written.
        }
        const FileOps::Result result = FileOps::save(image, target, original);
        QMetaObject::invokeMethod(this, [this, result] {
            m_saving = false;
            emit savingChanged();
            if (result.ok)
                emit saved(result.path);
            else
                emit failed(result.error);
        }, Qt::QueuedConnection);
    });
}

void EditController::save(bool asCopy)
{
    runSave([full = m_full, state = m_state, levels = m_levels] {
        const QImage retouched = Adjustments::retouched(full, state.retouch);
        return Adjustments::apply(cropped(oriented(retouched, state), state.crop), state.tone, levels);
    }, asCopy);
}

void EditController::saveDrawing(InkItem *ink, bool asCopy)
{
    if (!ink)
        return;
    runSave([full = m_full, strokes = ink->strokes()] {
        QImage picture = full;
        QPainter painter(&picture);
        painter.setRenderHint(QPainter::Antialiasing);
        for (const InkStroke &stroke : strokes)
            InkItem::paintStroke(painter, stroke);
        painter.end();
        return picture;
    }, asCopy);
}
