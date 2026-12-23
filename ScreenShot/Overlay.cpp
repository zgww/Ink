#include "SnipView.h"
#include "Core/App.h"
#include "Core/Window.h"
#include <commctrl.h>
#include <windowsx.h>

// Keep receiving the drag even when the pointer crosses the window bounds.
static LRESULT CALLBACK overlay(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto* view = reinterpret_cast<snip::SnipView*>(data);
    switch (msg) {
    case WM_SETCURSOR:
        return TRUE;
    case WM_CAPTURECHANGED:
        view->endDrag();
        break;
    case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONUP:
        if (msg == WM_LBUTTONDOWN) SetCapture(hwnd);
        view->pointerEvent(msg, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        if (msg == WM_LBUTTONUP && GetCapture() == hwnd) ReleaseCapture();
        return 0;
    case WM_DISPLAYCHANGE:
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
        return 0;
    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, overlay, id);
        break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

bool snip::showOverlay(Mode mode, Ref<Closure<void(Pixels)>> done) {
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    auto pixels = snip::Pixels::grab({x, y, x + w, y + h});
    if (pixels.data.empty()) {
        MessageBoxW(nullptr, L"无法读取桌面画面。", L"截屏", MB_ICONERROR);
        return false;
    }
    auto window = gc::make<Window>();
    auto view = gc::make<snip::SnipView>(std::move(pixels), mode);
    // The virtual desktop and mouse coordinates are already in physical pixels.
    window->devicePixelRatio = 1.f;
    window->showFps = false;
    window->setTitle("截屏");
    window->setRootView(view.get());
    window->cbOnEvent = CLOSURE([view](Event* e) { view->key(e); });
    auto hwnd = reinterpret_cast<HWND>(window->id);
    SetWindowLongPtrW(hwnd, GWL_STYLE, WS_POPUP);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, WS_EX_TOOLWINDOW);
    SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101))));
    if (!SetWindowSubclass(hwnd, overlay, 1, reinterpret_cast<DWORD_PTR>(view.get())) ||
        !SetWindowPos(hwnd, HWND_TOPMOST, x, y, w, h, SWP_FRAMECHANGED)) {
        window->close();
        return false;
    }
    if (done) window->onClosed = CLOSURE([view, done](Window*) { done->invoke(view->takeResult()); });
    POINT p{};
    GetCursorPos(&p);
    ScreenToClient(hwnd, &p);
    view->pointerEvent(WM_MOUSEMOVE, p);
    window->show();
    SetForegroundWindow(hwnd);
    return true;
}
