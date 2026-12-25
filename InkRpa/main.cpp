#include "Rpa.h"
#include "Core/App.h"
#include <windows.h>
#include <winrt/base.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto window = createRpaWindow();
    window->moveToCenter();
    window->show();
    window->layoutAndDraw();
    App_use()->runEventLoop();
    return 0;
}

