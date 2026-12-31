#pragma once

#include "InkItem.h"
#include "core/Adjustments.h"
#include "core/CropGeometry.h"

#include <QImage>
#include <QObject>
#include <QThreadPool>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <functional>

// Non-destructive editing session for one photo. Edits are kept as parameters and rendered on a
// reduced copy for display; saving renders them once on the full-size picture.
class EditController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by App")
    Q_PROPERTY(QString path READ path NOTIFY pathChanged)
    Q_PROPERTY(bool loading READ isLoading NOTIFY loadingChanged)
    Q_PROPERTY(bool saving READ isSaving NOTIFY savingChanged)
    Q_PROPERTY(Mode mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(QImage cropImage READ cropImage NOTIFY cropImageChanged)     // whole picture, crop mode
    Q_PROPERTY(QImage resultImage READ resultImage NOTIFY resultImageChanged) // as it will be saved
    Q_PROPERTY(QVariantList filters READ filters NOTIFY filtersChanged)     // [{name, image}]
    Q_PROPERTY(QVariantMap tone READ tone NOTIFY changed)
    Q_PROPERTY(QSizeF pictureSize READ pictureSize NOTIFY changed)
    Q_PROPERTY(QRectF cropRect READ cropRect NOTIFY changed)
    Q_PROPERTY(double angle READ angle WRITE setAngle NOTIFY changed)
    Q_PROPERTY(double aspect READ aspect WRITE setAspect NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(bool modified READ isModified NOTIFY changed)
    Q_PROPERTY(bool overwritable READ isOverwritable NOTIFY changed)

public:
    enum Mode { Crop, Filters, Adjust, Draw };
    Q_ENUM(Mode)

    explicit EditController(QObject *parent = nullptr);
    ~EditController() override;

    QString path() const { return m_path; }
    bool isLoading() const { return m_loading; }
    bool isSaving() const { return m_saving; }
    Mode mode() const { return m_mode; }
    void setMode(Mode mode);
    QImage cropImage() const { return m_cropImage; }
    QImage resultImage() const { return m_resultImage; }
    QVariantList filters() const { return m_filters; }
    QVariantMap tone() const;
    QSizeF pictureSize() const { return m_state.crop.pictureSize(); }
    QRectF cropRect() const { return m_state.crop.rect(); }
    double angle() const { return m_state.crop.angle(); }
    void setAngle(double degrees);
    double aspect() const { return m_state.crop.aspect(); }
    void setAspect(double aspect);
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    bool isModified() const { return !(m_state == m_original); }
    bool isOverwritable() const;

    Q_INVOKABLE void open(const QString &path, Mode mode);
    Q_INVOKABLE void close();

    // Everything between these two calls becomes a single undo step.
    Q_INVOKABLE void beginGesture();
    Q_INVOKABLE void endGesture();

    Q_INVOKABLE void setTone(const QString &name, double value);
    Q_INVOKABLE void setFilter(int index);
    Q_INVOKABLE void rotate();
    Q_INVOKABLE void flip();
    // In picture pixels. During a gesture they count from where it started, so that the frame stays
    // with the pointer even after it has been held back by the edge of the picture.
    Q_INVOKABLE void moveCrop(double dx, double dy);
    Q_INVOKABLE void resizeCrop(int edges, double dx, double dy);
    // `position` and `radius` are relative to the displayed result (0…1 of its width and height).
    Q_INVOKABLE void retouch(bool redEye, const QPointF &position, double radius);

    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void reset();

    Q_INVOKABLE void save(bool asCopy);
    Q_INVOKABLE void saveDrawing(InkItem *ink, bool asCopy);

signals:
    void pathChanged();
    void loadingChanged();
    void savingChanged();
    void modeChanged();
    void cropImageChanged();
    void resultImageChanged();
    void filtersChanged();
    void changed();
    void saved(const QString &path);
    void failed(const QString &message);

private:
    struct State
    {
        int quarterTurns = 0; // clockwise, applied after the flip
        bool flipped = false;
        CropGeometry crop;
        ToneSettings tone;
        QList<Retouch> retouch;

        bool operator==(const State &) const = default;
    };

    static QImage oriented(const QImage &image, const State &state);
    static QImage cropped(const QImage &image, const CropGeometry &crop);
    static QTransform sourceToFrame(const QSizeF &source, const State &state);
    static QList<Retouch> scaled(QList<Retouch> operations, double factor);

    template<typename Change>
    void change(Change apply);
    void stateChanged();
    void refreshRetouched();
    void render();
    void runSave(std::function<QImage()> picture, bool asCopy);

    QString m_path;
    Mode m_mode = Crop;
    bool m_loading = false;
    bool m_saving = false;
    bool m_severalPages = false;
    quint64 m_session = 0;

    QImage m_full;
    QImage m_preview;   // reduced source
    QImage m_retouched; // m_preview with the retouching applied
    QList<Retouch> m_retouchedWith;
    AutoLevels m_levels;
    QImage m_cropImage;
    QImage m_resultImage;
    QVariantList m_filters;

    State m_state, m_original, m_gestureStart;
    bool m_inGesture = false;
    QList<State> m_undo, m_redo;

    bool m_rendering = false;
    bool m_renderAgain = false;
    QThreadPool m_pool;
};
