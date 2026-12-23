#include "PlayerView.h"
#include "resource.h"
#include "Core/App.h"
#include "Core/Window.h"
#include "Naga/Utf8Util.h"
#include <shellapi.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    auto window = gc::make<Window>();
    window->showFps = false;
    auto view = gc::make<PlayerView>();
    window->setRootView(view.get());
    window->setTitle("MediaPlay");
    window->setSize(980, 640);
    window->moveToCenter();
    auto hwnd = reinterpret_cast<HWND>(window->id);
    auto setIcon = [hwnd, instance](WPARAM kind, int width, int height) {
        auto icon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_MEDIAPLAY),
            IMAGE_ICON, GetSystemMetrics(width), GetSystemMetrics(height), LR_DEFAULTCOLOR));
        if (icon) SendMessageW(hwnd, WM_SETICON, kind, reinterpret_cast<LPARAM>(icon));
        return icon;
    };
    auto smallIcon = setIcon(ICON_SMALL, SM_CXSMICON, SM_CYSMICON);
    auto largeIcon = setIcon(ICON_BIG, SM_CXICON, SM_CYICON);
    window->cbOnEvent = CLOSURE([view](Event* e) { view->key(e); });
    int argc = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (args && argc > 1) view->open(Utf8Util::toutf8(args[1]));
    LocalFree(args);
    window->show();
    App_use()->runEventLoop();
    if (smallIcon) DestroyIcon(smallIcon);
    if (largeIcon) DestroyIcon(largeIcon);
    return 0;
}
