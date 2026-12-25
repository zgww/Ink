#include "Designer.h"
#include "Core/App.h"
#include <windows.h>
#include <winrt/base.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    auto window = createDesignerWindow(std::filesystem::current_path() / "InkProject");
    window->moveToCenter();
    window->show();
    window->layoutAndDraw();
    App_use()->runEventLoop();
    return 0;
}
