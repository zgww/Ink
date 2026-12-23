#include "Hub.h"
#include "Core/App.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto mutex = CreateMutexW(nullptr, FALSE, L"Local\\Ink.ScreenTool.Main");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (auto other = FindWindowW(L"inkWindow", L"ScreenTool")) {
            ShowWindow(other, SW_RESTORE);
            SetForegroundWindow(other);
        }
        CloseHandle(mutex);
        return 0;
    }
    auto win = gc::make<Window>();
    auto hub = gc::make<tools::Hub>();
    win->showFps = false;
    win->devicePixelRatio = 1;
    win->setTitle("ScreenTool");
    win->setSize(960, 680);
    win->moveToCenter();
    win->setRootView(hub.get());
    win->cbOnEvent = CLOSURE([hub](Event* e) { hub->key(e); });
    for (int kind : {ICON_SMALL, ICON_BIG}) {
        int size = GetSystemMetrics(kind == ICON_SMALL ? SM_CXSMICON : SM_CXICON);
        auto icon = LoadImageW(instance, MAKEINTRESOURCEW(101), IMAGE_ICON, size, size, LR_SHARED);
        SendMessageW(HWND(win->id), WM_SETICON, kind, LPARAM(icon));
    }
    auto path = tools::dataPath();
    if (path.empty() || !hub->setup(path.c_str())) {
        MessageBoxW(nullptr, L"无法初始化 ScreenTool，请检查本地数据目录。", L"ScreenTool", MB_ICONERROR);
        win->close();
        return 1;
    }
    hub->attachDesktop();
    win->setBorderless(true);
    win->show();
    App_use()->runEventLoop();
    if (mutex) CloseHandle(mutex);
    return 0;
}
