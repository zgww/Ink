#include "Gallery.h"
#include "Core/App.h"
#include "Naga/Utf8Util.h"
#include <shellapi.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    auto requested = argv && argc > 1 ? Utf8Util::toutf8(argv[1]) : std::string{};
    LocalFree(argv);
    auto page = gc::make<gallery::Gallery>();
    const auto& all = gallery::catalog();
    for (int i = 0; i < int(all.size()); ++i)
        if (Utf8Util::equalIgnoreCase(all[i].name, requested)) page->open(i);
    auto window = gallery::createWindow(page.get());
    window->moveToCenter();
    window->show();
    window->layoutAndDraw();
    App_use()->runEventLoop();
    return 0;
}
