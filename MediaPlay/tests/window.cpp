#include "PlayerView.h"
#include "Core/App.h"
#include "Core/Window.h"
#include <iostream>

#define CHECK(e) do { if (!(e)) throw std::runtime_error(#e); } while (false)

int main() {
    try {
        auto window = gc::make<Window>();
        auto view = gc::make<PlayerView>();
        window->setRootView(view.get());
        window->cbOnEvent = CLOSURE([view](Event* e) { view->key(e); });
        window->setSize(900, 550);
        window->layout();
        window->draw();
        view->open("silent.mp4");
        auto wait = [&](auto ready) {
            auto limit = GetTickCount64() + 5000;
            while (GetTickCount64() < limit) {
                App_use()->processMessageList();
                if (ready(view->status())) return;
                Sleep(10);
            }
            throw std::runtime_error("UI state timeout");
        };
        wait([](auto& s) { return s.picture && s.position > 0; });
        window->draw();
        auto hwnd = reinterpret_cast<HWND>(window->id);
        SendMessageW(hwnd, WM_KEYDOWN, VK_SPACE, 1);
        wait([](auto& s) { return s.phase == media::Phase::paused; });
        auto w = int(view->frame.width), h = int(view->frame.height);
        SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(24, h-74));
        SendMessageW(hwnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(w/2, h-74));
        SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(w/2, h-74));
        wait([](auto& s) { return s.phase == media::Phase::paused && std::abs(s.position-1.5)<0.08; });
        window->draw();
        SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(w/2, h-33));
        SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(w/2, h-33));
        wait([](auto& s) { return s.phase == media::Phase::playing && s.position > 1.65; });
        window->draw();
        window->close();
        CHECK(!window->data);
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
        return 1;
    }
}
