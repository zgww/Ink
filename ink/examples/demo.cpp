#include "Core/App.h"
#include "Core/Window.h"
#include "View/Button.h"
#include <windows.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    auto window = gc::make<Window>();
    auto root = gc::make<LayoutLinear>();
    root->row().aic().jcc();
    root->backgroundColor = 0xfff5f7fa;

    auto button = gc::make<Button>();
    button->width = 180;
    button->height = 44;
    button->setLabel("点击计数  0");
    button->react();
    button->onClick = CLOSURE([button, count = 0](MouseEvent*) mutable {
        button->setLabel("点击计数  " + std::to_string(++count));
        button->react();
        button->invalidLayout();
    });
    root->appendChild(button.get());

    window->setRootView(root.get());
    window->setTitle("ink · Direct2D");
    window->setSize(480, 300);
    window->moveToCenter();
    window->show();
    App_use()->runEventLoop();
    return 0;
}
