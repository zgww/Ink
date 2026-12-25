#include "Terminal.h"
#include "Core/App.h"
#include <windows.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto window = cmd::createWindow();
    window->moveToCenter();
    window->show();
    window->layoutAndDraw();
    App_use()->runEventLoop();
    return 0;
}
