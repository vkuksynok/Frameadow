#include "WindowChrome.h"

#include <QGuiApplication>
#include <QtGui/qpa/qplatformwindow_p.h>

#include <windows.h>
#include <windowsx.h>

#include <algorithm>

namespace {

struct Frame
{
    int border = 0;  // sizing border including the padding
    int caption = 0;
};

Frame frameMetrics(HWND window)
{
    const UINT dpi = GetDpiForWindow(window);
    return {GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi),
            GetSystemMetricsForDpi(SM_CYCAPTION, dpi)};
}

} // namespace

WindowChrome::WindowChrome(QObject *parent) : QObject(parent)
{
    qApp->installNativeEventFilter(this);
}

WindowChrome::~WindowChrome()
{
    if (qApp)
        qApp->removeNativeEventFilter(this);
}

void WindowChrome::attach(QQuickWindow *window)
{
    m_window = window;
    m_id = window->winId(); // creates the native window
    updateMargins();
    updateInset();
    connect(window, &QWindow::windowStateChanged, this, &WindowChrome::updateInset);
    connect(window, &QWindow::screenChanged, this, &WindowChrome::updateMargins);
}

void WindowChrome::setMargins(int top)
{
    if (auto *native = m_window->nativeInterface<QNativeInterface::Private::QWindowsWindow>())
        native->setCustomMargins({0, top, 0, 0});
}

void WindowChrome::updateMargins()
{
    if (!m_window || m_window->visibility() == QWindow::FullScreen)
        return;
    const auto hwnd = reinterpret_cast<HWND>(m_id);
    const Frame frame = frameMetrics(hwnd);
    setMargins(-(frame.border + frame.caption));
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void WindowChrome::updateInset()
{
    if (!m_window)
        return;
    const bool maximized = m_window->windowStates() == Qt::WindowMaximized;
    const qreal inset = maximized
        ? frameMetrics(reinterpret_cast<HWND>(m_id)).border / m_window->devicePixelRatio() : 0;
    if (qFuzzyCompare(m_topInset + 1, inset + 1))
        return;
    m_topInset = inset;
    emit topInsetChanged();
}

void WindowChrome::addControl(QQuickItem *item) { m_controls << item; }

void WindowChrome::setFullScreen(bool on)
{
    if (!m_window || on == (m_window->visibility() == QWindow::FullScreen))
        return;
    const auto hwnd = reinterpret_cast<HWND>(m_id);
    if (on) {
        m_placementBeforeFullScreen = savePlacement();
        m_beforeFullScreen = m_window->visibility();
        m_window->showFullScreen();
        // Without a title bar there is nothing to extend the page into, and Qt would make it too tall.
        setMargins(0);
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
        const RECT &area = monitor.rcMonitor;
        SetWindowPos(hwnd, nullptr, area.left, area.top, area.right - area.left, area.bottom - area.top,
                     SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
        return;
    }
    const Frame frame = frameMetrics(hwnd);
    setMargins(-(frame.border + frame.caption)); // first, so that the old size is restored exactly
    if (m_beforeFullScreen == QWindow::Maximized)
        m_window->showMaximized();
    else
        m_window->showNormal();
}

void WindowChrome::toggleFullScreen()
{
    if (m_window)
        setFullScreen(m_window->visibility() != QWindow::FullScreen);
}

QByteArray WindowChrome::savePlacement() const
{
    // Windows takes the size of the whole screen for the normal one while the window covers it.
    if (m_window && m_window->visibility() == QWindow::FullScreen)
        return m_placementBeforeFullScreen;
    WINDOWPLACEMENT placement{};
    placement.length = sizeof(placement);
    if (!m_id || !GetWindowPlacement(reinterpret_cast<HWND>(m_id), &placement))
        return {};
    const bool maximized = placement.showCmd == SW_SHOWMAXIMIZED
        || (placement.showCmd == SW_SHOWMINIMIZED && placement.flags & WPF_RESTORETOMAXIMIZED);
    placement.showCmd = maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
    return {reinterpret_cast<const char *>(&placement), sizeof(placement)};
}

void WindowChrome::show(const QByteArray &placement)
{
    restorePlacement(placement);
    m_window->setVisible(true); // QWindow::show() would undo the maximizing
}

void WindowChrome::restorePlacement(const QByteArray &data)
{
    if (data.size() != sizeof(WINDOWPLACEMENT) || !m_window)
        return;
    WINDOWPLACEMENT placement;
    memcpy(&placement, data.constData(), sizeof(placement));
    if (placement.length != sizeof(placement) || !MonitorFromRect(&placement.rcNormalPosition, MONITOR_DEFAULTTONULL))
        return; // the monitor it was on is gone
    const bool maximized = placement.showCmd == SW_SHOWMAXIMIZED;
    placement.showCmd = SW_HIDE;
    SetWindowPlacement(reinterpret_cast<HWND>(m_id), &placement);
    if (maximized)
        m_window->setWindowStates(Qt::WindowMaximized);
}

bool WindowChrome::nativeEventFilter(const QByteArray &, void *message, qintptr *result)
{
    const MSG *msg = static_cast<MSG *>(message);
    if (!m_window || msg->hwnd != reinterpret_cast<HWND>(m_id))
        return false;

    switch (msg->message) {
    case WM_NCHITTEST: {
        if (m_window->visibility() == QWindow::FullScreen) {
            *result = HTCLIENT;
            return true;
        }
        const LRESULT hit = DefWindowProcW(msg->hwnd, msg->message, msg->wParam, msg->lParam);
        // Borders to the left, right and bottom are native and lie outside of the page.
        if (hit == HTLEFT || hit == HTRIGHT || hit == HTBOTTOM || hit == HTBOTTOMLEFT || hit == HTBOTTOMRIGHT
            || hit == HTNOWHERE) {
            *result = hit;
            return true;
        }
        POINT point{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
        ScreenToClient(msg->hwnd, &point);
        const bool resizable = m_window->visibility() != QWindow::Maximized;
        const Frame frame = frameMetrics(msg->hwnd);
        RECT client;
        GetClientRect(msg->hwnd, &client);
        const QPointF position = QPointF(point.x, point.y) / m_window->devicePixelRatio();

        const bool onControl = std::ranges::any_of(m_controls, [&](const QPointer<QQuickItem> &item) {
            return item && item->isVisible() && item->contains(item->mapFromScene(position));
        });
        if (resizable && point.y < (onControl ? 2 : frame.border)) {
            *result = point.x < frame.border * 2 ? HTTOPLEFT
                : point.x >= client.right - frame.border * 2 ? HTTOPRIGHT : HTTOP;
        } else if (position.y() < m_titleBarHeight + m_topInset && !onControl) {
            *result = HTCAPTION;
        } else {
            *result = HTCLIENT;
        }
        return true;
    }
    case WM_NCMOUSEMOVE:
        if (msg->lParam != m_lastPointer) { // Windows repeats the message without any movement
            m_lastPointer = msg->lParam;
            emit titleBarActivity();
        }
        break;
    case WM_DPICHANGED:
        QMetaObject::invokeMethod(this, [this] { updateMargins(); updateInset(); }, Qt::QueuedConnection);
        break;
    case WM_DWMCOLORIZATIONCOLORCHANGED:
    case WM_SETTINGCHANGE:
        QMetaObject::invokeMethod(this, &WindowChrome::systemColorsChanged, Qt::QueuedConnection);
        break;
    default:
        break;
    }
    return false;
}
