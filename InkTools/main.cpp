#include "Workspace.h"
#include "Core/App.h"
#include <shellapi.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int n = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &n);
    std::vector<studio::Path> paths;
    for (int i = 1; i < n; ++i)
        paths.emplace_back(argv[i]);
    LocalFree(argv);
    auto w = studio::mount(studio::INK_FACTORY(), paths);
    w->moveToCenter();
    w->show();
    w->layoutAndDraw();
    App_use()->runEventLoop();
    return 0;
}
