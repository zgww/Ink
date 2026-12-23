#include "SnipView.h"
#include "Core/App.h"

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!snip::showOverlay(snip::Mode::screenshot)) return 1;
    App_use()->runEventLoop();
    return 0;
}
