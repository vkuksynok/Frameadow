#pragma once

#include <QColor>
#include <QImage>
#include <QList>
#include <QPointF>
#include <QQuickPaintedItem>
#include <QSizeF>

struct InkStroke
{
    enum Tool { Pen, Pencil, Calligraphy };
    Tool tool = Pen;
    QColor color;
    qreal width = 4; // in picture pixels
    QList<QPointF> points;
};

// Freehand drawing on top of a picture. Strokes are stored in picture coordinates, so they can be
// rendered onto the full-size photo later.
class InkItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QSizeF pictureSize MEMBER m_pictureSize NOTIFY pictureSizeChanged)
    Q_PROPERTY(Tool tool MEMBER m_tool NOTIFY toolChanged)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY colorChanged)
    Q_PROPERTY(qreal thickness MEMBER m_thickness NOTIFY thicknessChanged) // logical pixels on screen
    Q_PROPERTY(bool empty READ isEmpty NOTIFY strokesChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY strokesChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY strokesChanged)

public:
    enum Tool { Pen, Pencil, Calligraphy, Eraser };
    Q_ENUM(Tool)

    explicit InkItem(QQuickItem *parent = nullptr);

    bool isEmpty() const { return m_strokes.isEmpty(); }
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    QList<InkStroke> strokes() const { return m_strokes; }

    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void clear();  // undoable
    Q_INVOKABLE void reset();  // forgets everything

    void paint(QPainter *painter) override;
    static void paintStroke(QPainter &painter, const InkStroke &stroke);

signals:
    void pictureSizeChanged();
    void toolChanged();
    void colorChanged();
    void thicknessChanged();
    void strokesChanged();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    qreal pictureScale() const; // logical pixels per picture pixel
    void eraseAt(const QPointF &position);
    void remember();
    void finishStroke();
    void rebuildCache();

    QSizeF m_pictureSize;
    Tool m_tool = Pen;
    QColor m_color = Qt::black;
    qreal m_thickness = 6;
    QList<InkStroke> m_strokes;
    InkStroke m_current;
    bool m_drawing = false;
    bool m_erased = false;
    QList<InkStroke> m_beforeErase;
    QList<QList<InkStroke>> m_undo, m_redo;
    QImage m_cache; // finished strokes at screen resolution
    bool m_cacheValid = false;
};
