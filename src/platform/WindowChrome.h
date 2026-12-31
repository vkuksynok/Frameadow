#pragma once

#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/qqmlregistration.h>

// Extends the page into the title bar the way Windows 10 apps do. The window keeps its native
// frame, so shadow, snapping, resizing and the system menu all work as usual.
class WindowChrome : public QObject, public QAbstractNativeEventFilter
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by App")
    Q_PROPERTY(qreal titleBarHeight MEMBER m_titleBarHeight NOTIFY titleBarHeightChanged)
    // Part of a maximised window that lies above the screen edge.
    Q_PROPERTY(qreal topInset READ topInset NOTIFY topInsetChanged)

public:
    explicit WindowChrome(QObject *parent = nullptr);
    ~WindowChrome() override;

    void attach(QQuickWindow *window);
    // Controls inside the title bar that must receive clicks instead of dragging the window.
    Q_INVOKABLE void addControl(QQuickItem *item);
    Q_INVOKABLE void toggleFullScreen();
    Q_INVOKABLE void setFullScreen(bool on);

    QByteArray savePlacement() const;
    void show(const QByteArray &placement); // at the place and in the state of savePlacement(), if that is still possible

    qreal topInset() const { return m_topInset; }

    bool nativeEventFilter(const QByteArray &type, void *message, qintptr *result) override;

signals:
    void titleBarHeightChanged();
    void topInsetChanged();
    void titleBarActivity(); // the pointer moves over the draggable area, which QML can't see
    void systemColorsChanged();

private:
    void restorePlacement(const QByteArray &placement);
    void setMargins(int top);
    void updateMargins();
    void updateInset();

    QPointer<QQuickWindow> m_window;
    WId m_id = 0;
    QList<QPointer<QQuickItem>> m_controls;
    qreal m_titleBarHeight = 32;
    qreal m_topInset = 0;
    QWindow::Visibility m_beforeFullScreen = QWindow::Windowed;
    QByteArray m_placementBeforeFullScreen;
    qintptr m_lastPointer = 0;
};
