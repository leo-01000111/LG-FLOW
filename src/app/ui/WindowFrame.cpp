#include "ui/WindowFrame.hpp"

#include "ui/Style.hpp"

#include <QGuiApplication>
#include <QLabel>
#include <QMainWindow>
#include <QPainter>
#include <QTimer>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>
#endif

#include <algorithm>
#include <cstring>

WindowButton::WindowButton(Kind kind, QWidget* parent) : QAbstractButton(parent), m_kind(kind)
{
    // As in every Windows title bar, these are not in the Tab order.
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    setAccessibleName(kind == Kind::MINIMIZE   ? "Minimise"
                      : kind == Kind::MAXIMIZE ? "Maximise"
                                               : "Close");
}

QSize WindowButton::sizeHint() const { return {46, 32}; }

void WindowButton::setNativeHover(bool on)
{
    if (m_hover == on)
        return;
    m_hover = on;
    update();
}

void WindowButton::enterEvent(QEnterEvent* event)
{
    QAbstractButton::enterEvent(event);
    setNativeHover(true);
}

void WindowButton::leaveEvent(QEvent* event)
{
    QAbstractButton::leaveEvent(event);
    setNativeHover(false);
}

void WindowButton::paintEvent(QPaintEvent*)
{
    const Theme& theme = Style::theme();
    QPainter painter(this);
    QColor ink = theme.ink;
    if (m_hover || isDown())
    {
        const bool close = m_kind == Kind::CLOSE;
        painter.fillRect(rect(), close ? QColor(196, 43, 28) : theme.hover);
        if (close)
            ink = Qt::white;
    }
    if (!window()->isActiveWindow() && !m_hover)
        ink = theme.ink2;
    painter.setPen(QPen(ink, 1.0));
    painter.setBrush(Qt::NoBrush);

    // Glyphs of 10 px on whole pixels, as the system draws them.
    const QRect box((width() - 10) / 2, (height() - 10) / 2, 10, 10);
    switch (m_kind)
    {
    case Kind::MINIMIZE:
        painter.drawLine(box.left(), box.top() + 5, box.right(), box.top() + 5);
        break;
    case Kind::MAXIMIZE:
        if (window()->isMaximized())
        {
            painter.drawRect(box.adjusted(0, 2, -3, -1));
            painter.drawPolyline(QPolygon{QPoint(box.left() + 2, box.top() + 2),
                                          QPoint(box.left() + 2, box.top()),
                                          QPoint(box.right(), box.top()),
                                          QPoint(box.right(), box.top() + 7),
                                          QPoint(box.right() - 2, box.top() + 7)});
        }
        else
        {
            painter.drawRect(box.adjusted(0, 0, -1, -1));
        }
        break;
    case Kind::CLOSE:
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(ink, 1.1));
        painter.drawLine(QRectF(box).topLeft(), QRectF(box).bottomRight());
        painter.drawLine(QRectF(box).topRight(), QRectF(box).bottomLeft());
        break;
    }
}

#ifdef Q_OS_WIN

namespace
{
constexpr int RESIZE_BORDER = 5;  ///< Width of the grips inside the window [px at 100 %].

/// Edge of the monitor with a hidden taskbar, which needs a free pixel to slide out.
void leaveRoomForTaskbar(const RECT& monitor, RECT& area)
{
    for (const UINT edge : {ABE_LEFT, ABE_TOP, ABE_RIGHT, ABE_BOTTOM})
    {
        APPBARDATA data{};
        data.cbSize = sizeof(data);
        data.uEdge  = edge;
        data.rc     = monitor;
        if (SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &data) == 0)
            continue;
        if (edge == ABE_LEFT)
            ++area.left;
        else if (edge == ABE_TOP)
            ++area.top;
        else if (edge == ABE_RIGHT)
            --area.right;
        else
            --area.bottom;
    }
}
}  // namespace

bool WindowFrame::isIntegrated() { return true; }

void WindowFrame::attach(QMainWindow& window, QWidget& bar, WindowButton* maximize)
{
    m_window   = &window;
    m_bar      = &bar;
    m_maximize = maximize;
    // Tells Qt that there is no frame around the client area; refresh() then
    // gives the native window its system styles back.
    window.setWindowFlag(Qt::FramelessWindowHint);
}

void WindowFrame::refresh()
{
    if (!m_window || QGuiApplication::platformName() != "windows")
        return;
    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    const LONG_PTR wanted = (style & ~static_cast<LONG_PTR>(WS_POPUP)) | WS_CAPTION | WS_THICKFRAME
                            | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    if (style == wanted)
        return;
    SetWindowLongPtrW(hwnd, GWL_STYLE, wanted);
    // One line of system frame is what makes the shadow appear.
    const MARGINS margins{0, 0, 1, 0};
    DwmExtendFrameIntoClientArea(hwnd, &margins);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void WindowFrame::setMaximized(bool on)
{
    if (QGuiApplication::platformName() == "windows")
        ShowWindow(reinterpret_cast<HWND>(m_window->winId()), on ? SW_MAXIMIZE : SW_RESTORE);
    else
        on ? m_window->showMaximized() : m_window->showNormal();
}

QByteArray WindowFrame::saveState() const
{
    if (QGuiApplication::platformName() != "windows")
        return m_window->saveGeometry();
    WINDOWPLACEMENT placement{};
    placement.length = sizeof(placement);
    GetWindowPlacement(reinterpret_cast<HWND>(m_window->winId()), &placement);
    return {reinterpret_cast<const char*>(&placement), sizeof(placement)};
}

void WindowFrame::restoreState(const QByteArray& state)
{
    if (QGuiApplication::platformName() != "windows")
    {
        m_window->restoreGeometry(state);
        return;
    }
    WINDOWPLACEMENT placement{};
    if (state.size() != sizeof(placement))
        return;
    std::memcpy(&placement, state.constData(), sizeof(placement));
    const bool maximized = placement.showCmd == SW_SHOWMAXIMIZED
                           || (placement.flags & WPF_RESTORETOMAXIMIZED) != 0;
    placement.length  = sizeof(placement);
    placement.flags   = 0;
    placement.showCmd = SW_HIDE;
    refresh();
    // Windows moves a position on a missing screen to one that is there.
    SetWindowPlacement(reinterpret_cast<HWND>(m_window->winId()), &placement);
    // Qt shows the window at its normal size first.
    if (maximized)
        QTimer::singleShot(0, m_window, [this] { setMaximized(true); });
}

int WindowFrame::hitTest(const QPoint& clientPixel) const
{
    const double ratio = m_window->devicePixelRatioF();
    const QPoint p(static_cast<int>(clientPixel.x() / ratio),
                   static_cast<int>(clientPixel.y() / ratio));

    if (!m_window->isMaximized())
    {
        const bool left   = p.x() < RESIZE_BORDER;
        const bool right  = p.x() >= m_window->width() - RESIZE_BORDER;
        const bool top    = p.y() < RESIZE_BORDER;
        const bool bottom = p.y() >= m_window->height() - RESIZE_BORDER;
        if (top)
            return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
        if (bottom)
            return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
        if (left)
            return HTLEFT;
        if (right)
            return HTRIGHT;
    }

    const QPoint inBar = m_bar->mapFrom(m_window, p);
    if (!m_bar->rect().contains(inBar))
        return 0;
    const QWidget* child = m_bar->childAt(inBar);
    if (child == m_maximize)
        return HTMAXBUTTON;
    // Text and the mark move the window, controls keep their clicks.
    const bool passive = !child || qobject_cast<const QLabel*>(child)
                         || child->property("movesWindow").toBool();
    return passive ? HTCAPTION : 0;
}

bool WindowFrame::handle(const QByteArray& eventType, void* message, qintptr* result)
{
    if (!m_window || eventType != "windows_generic_MSG")
        return false;
    const MSG* msg = static_cast<const MSG*>(message);
    switch (msg->message)
    {
    case WM_NCCALCSIZE:
    {
        if (msg->wParam == FALSE)
            return false;
        // The whole window is client area. Maximised, Windows makes it larger
        // than the screen by the frame, which would cut off its edges.
        if (IsZoomed(msg->hwnd))
        {
            RECT& area = reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam)->rgrc[0];
            MONITORINFO info{};
            info.cbSize = sizeof(info);
            if (GetMonitorInfoW(MonitorFromRect(&area, MONITOR_DEFAULTTONEAREST), &info))
            {
                area.left   = std::max(area.left, info.rcWork.left);
                area.top    = std::max(area.top, info.rcWork.top);
                area.right  = std::min(area.right, info.rcWork.right);
                area.bottom = std::min(area.bottom, info.rcWork.bottom);
                leaveRoomForTaskbar(info.rcMonitor, area);
            }
        }
        *result = 0;
        return true;
    }
    case WM_NCACTIVATE:
        // -1 keeps the system from drawing its own title bar over ours.
        *result = DefWindowProcW(msg->hwnd, WM_NCACTIVATE, msg->wParam, -1);
        m_bar->update();
        return true;
    case WM_NCHITTEST:
    {
        POINT p{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
        ScreenToClient(msg->hwnd, &p);
        const int hit = hitTest(QPoint(p.x, p.y));
        if (hit == 0)
            return false;
        *result = hit;
        return true;
    }
    // The system owns the mouse over the maximise button, in exchange for
    // showing the snap layouts, so hover and click are followed here.
    case WM_NCMOUSEMOVE:
    {
        const bool over = msg->wParam == HTMAXBUTTON;
        m_maximize->setNativeHover(over);
        if (over)
        {
            TRACKMOUSEEVENT track{};
            track.cbSize    = sizeof(track);
            track.dwFlags   = TME_LEAVE | TME_NONCLIENT;
            track.hwndTrack = msg->hwnd;
            TrackMouseEvent(&track);
        }
        return false;
    }
    case WM_NCMOUSELEAVE:
        m_maximize->setNativeHover(false);
        return false;
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        if (msg->wParam != HTMAXBUTTON)
            return false;
        *result = 0;
        return true;
    case WM_NCLBUTTONUP:
        if (msg->wParam != HTMAXBUTTON)
            return false;
        m_maximize->setNativeHover(false);
        m_maximize->click();
        *result = 0;
        return true;
    default:
        return false;
    }
}

#else

bool WindowFrame::isIntegrated() { return false; }
void WindowFrame::attach(QMainWindow& window, QWidget& bar, WindowButton* maximize)
{
    m_window   = &window;
    m_bar      = &bar;
    m_maximize = maximize;
}
void WindowFrame::refresh() {}
QByteArray WindowFrame::saveState() const { return m_window->saveGeometry(); }
void WindowFrame::restoreState(const QByteArray& state) { m_window->restoreGeometry(state); }
void WindowFrame::setMaximized(bool on) { on ? m_window->showMaximized() : m_window->showNormal(); }
int  WindowFrame::hitTest(const QPoint&) const { return 0; }
bool WindowFrame::handle(const QByteArray&, void*, qintptr*) { return false; }

#endif
