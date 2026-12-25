#include "Desktop.h"
#include "Core/App.h"
#include <shellapi.h>
#include <winrt/base.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int count = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &count);
    bool temporary = false;
    for (int i = 1; i < count; ++i)
        if (std::wstring_view(args[i]) == L"--temporary") temporary = true;
    LocalFree(args);
    auto file = temporary ? std::filesystem::path{} : agent::historyPath();
    auto page = gc::make<agent::Desktop>(agent::Config::environment(), file);
    auto window = agent::createWindow(page.get());
    window->moveToCenter();
    window->show();
    window->layoutAndDraw();
    insFocus()->focus(page->input.get());
    App_use()->runEventLoop();
    return 0;
}
