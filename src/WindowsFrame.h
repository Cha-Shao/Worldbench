#pragma once
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#endif

namespace wb {
// The native frame keeps the OS move/resize loop and Snap. Only the drawing
// of the caption belongs to QML. Subclass just the editor, never floating docks.
class WindowsFrame final : public QObject {
    QPointer<QQuickItem> title, maximize;
    QQuickWindow *window;
    HWND hwnd;
    static constexpr UINT_PTR Id = 1;

    LRESULT hitTest(POINT pt) const {
        ScreenToClient(hwnd, &pt);
        RECT rect{};
        GetClientRect(hwnd, &rect);
        const auto scale = window->devicePixelRatio();
        if (!IsZoomed(hwnd) && window->visibility() != QWindow::Maximized) {
            const int grip = qRound(5 * scale);
            const bool left = pt.x < grip, right = pt.x >= rect.right - grip;
            const bool top = pt.y < grip, bottom = pt.y >= rect.bottom - grip;
            if (top) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
            if (bottom) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
        }
        const QPointF scene(pt.x / scale, pt.y / scale);
        const auto over = [&](QQuickItem *item) {
            return item && item->isVisible() && item->isEnabled() &&
                   item->contains(item->mapFromScene(scene));
        };
        if (over(maximize)) return HTMAXBUTTON;
        return over(title) ? HTCAPTION : HTCLIENT;
    }

    static LRESULT CALLBACK handle(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto *self = reinterpret_cast<WindowsFrame *>(data);
        switch (msg) {
        case WM_NCCALCSIZE:
            // Remove the standard caption, retaining the monitor work area
            // when Windows maximizes the outer frame past the screen bounds.
            if (w && IsZoomed(h)) {
                auto &area = reinterpret_cast<NCCALCSIZE_PARAMS *>(l)->rgrc[0];
                MONITORINFO monitor{sizeof(MONITORINFO)};
                RECT clipped{};
                if (GetMonitorInfoW(MonitorFromRect(&area, MONITOR_DEFAULTTONEAREST), &monitor) &&
                    IntersectRect(&clipped, &area, &monitor.rcWork))
                    area = clipped;
            }
            return 0;
        case WM_NCHITTEST:
            return self->hitTest({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        case WM_NCMOUSEMOVE:
        case WM_NCMOUSELEAVE:
            if (self->maximize) {
                const bool hover = msg == WM_NCMOUSEMOVE && w == HTMAXBUTTON;
                if (hover != self->maximize->property("nativeHover").toBool()) {
                    self->maximize->setProperty("nativeHover", hover);
                    if (hover) {
                        TRACKMOUSEEVENT tracking{sizeof(TRACKMOUSEEVENT), TME_LEAVE | TME_NONCLIENT, h, 0};
                        TrackMouseEvent(&tracking);
                    }
                }
            }
            break;
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if (w == HTCAPTION || w == HTMAXBUTTON || (w >= HTLEFT && w <= HTBOTTOMRIGHT))
                return DefWindowProcW(h, msg, w, l);
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(h, handle, Id);
            self->hwnd = nullptr;
            break;
        }
        return DefSubclassProc(h, msg, w, l);
    }

public:
    explicit WindowsFrame(QQuickWindow *win)
        : QObject(win), title(win->findChild<QQuickItem *>("windowTitleDrag")),
          maximize(win->findChild<QQuickItem *>("windowMaximize")), window(win),
          hwnd(reinterpret_cast<HWND>(win->winId())) {
        if (!title || !maximize || !SetWindowSubclass(hwnd, handle, Id, reinterpret_cast<DWORD_PTR>(this))) {
            hwnd = nullptr;
            return;
        }
        const auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        SetWindowLongPtrW(hwnd, GWL_STYLE, (style & ~WS_POPUP) | WS_OVERLAPPEDWINDOW);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    ~WindowsFrame() override {
        if (hwnd) RemoveWindowSubclass(hwnd, handle, Id);
    }
};
} // namespace wb
#endif
