#include <winsock2.h>
#include <commctrl.h>
#include "Dashboard.h"
#include "Core/App.h"
#include "Core/Window.h"

static LRESULT CALLBACK sizing(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_GETMINMAXINFO) {
        reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {900, 650};
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, sizing, id);
    return DefSubclassProc(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa)) {
        MessageBoxW(nullptr, L"无法启动 Windows 网络服务。", L"NetDiag", MB_ICONERROR);
        return 1;
    }
    auto window = gc::make<Window>();
    auto view = gc::make<diag::Dashboard>();
    window->showFps = false;
    window->setTitle("NetDiag · 网络诊断");
    window->setSize(1040, 728);
    window->moveToCenter();
    window->setRootView(view.get());
    window->cbOnEvent = CLOSURE([view](Event* e) { view->key(e); });
    window->onClosed = CLOSURE([view](Window*) { view->shutdown(); });
    auto hwnd = reinterpret_cast<HWND>(window->id);
    SetWindowSubclass(hwnd, sizing, 1, 0);
    for (int kind : {ICON_SMALL, ICON_BIG}) {
        int size = GetSystemMetrics(kind == ICON_SMALL ? SM_CXSMICON : SM_CXICON);
        auto icon = LoadImageW(instance, MAKEINTRESOURCEW(101), IMAGE_ICON, size, size, LR_SHARED);
        SendMessageW(hwnd, WM_SETICON, kind, reinterpret_cast<LPARAM>(icon));
    }
    view->setup();
    window->show();
    App_use()->runEventLoop();
    WSACleanup();
}
