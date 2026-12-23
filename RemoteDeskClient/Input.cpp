#include "Input.h"
#include "RemoteVideoView.h"
#include "Core/Focus.h"
#include "Core/KeyEvent.h"
#include <windows.h>

using namespace rdproto;

void RemoteVideoView::onEvent(Event* event) {
    View::onEvent(event);
    if (!bitmap) return;
    InputEvent e{};
    if (auto mouse = dynamic_cast<MouseEvent*>(event)) {
        if (mouse->isCapture) return;
        auto r = pictureRect(get_abs_rect());
        float x = mouse->clientX - r.x, y = mouse->clientY - r.y;
        if (x < 0 || y < 0 || x >= r.w || y >= r.h) return;
        e.x = uint16_t(x * 65535 / r.w);
        e.y = uint16_t(y * 65535 / r.h);
        if (mouse->isMouseMove) {
            e.type = IN_MOUSE_MOVE;
            if (!events.empty() && events.back().type == IN_MOUSE_MOVE) events.pop_back();
        } else if (auto wheel = dynamic_cast<WheelEvent*>(mouse)) {
            e.type = IN_MOUSE_WHEEL;
            e.wheel = int16_t(wheel->deltaY);
        } else if (mouse->isMouseDown || mouse->isMouseUp) {
            if (mouse->isMouseDown) insFocus()->focus(this);
            e.type = mouse->isMouseDown ? IN_MOUSE_DOWN : IN_MOUSE_UP;
            e.button = mouse->button == 2 ? 1 : mouse->button == 1 ? 2 : 0;
        } else return;
    } else if (auto key = dynamic_cast<KeyEvent*>(event)) {
        if (!insFocus()->isFocus(this) || (!key->isKeyDown && !key->isKeyUp)) return;
        e.type = key->isKeyDown ? IN_KEY_DOWN : IN_KEY_UP;
        e.vk = uint16_t(key->char_code);
    } else return;
    events.push_back(e);
}

void InputInject::handle(const InputEvent& e) {
    INPUT input{};
    if (e.type == IN_KEY_DOWN || e.type == IN_KEY_UP) {
        if (!e.vk || e.vk >= keys.size()) return;
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = e.vk;
        if (e.type == IN_KEY_UP) input.ki.dwFlags = KEYEVENTF_KEYUP;
        keys[e.vk] = e.type == IN_KEY_DOWN;
    } else {
        input.type = INPUT_MOUSE;
        input.mi.dx = e.x;
        input.mi.dy = e.y;
        input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
        if (e.type == IN_MOUSE_WHEEL) {
            input.mi.dwFlags = MOUSEEVENTF_WHEEL;
            input.mi.mouseData = e.wheel;
        } else if (e.type == IN_MOUSE_DOWN || e.type == IN_MOUSE_UP) {
            if (e.button >= buttons.size()) return;
            constexpr DWORD down[] = {MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_MIDDLEDOWN};
            constexpr DWORD up[] = {MOUSEEVENTF_LEFTUP, MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_MIDDLEUP};
            buttons[e.button] = e.type == IN_MOUSE_DOWN;
            input.mi.dwFlags |= buttons[e.button] ? down[e.button] : up[e.button];
        } else if (e.type != IN_MOUSE_MOVE) return;
    }
    SendInput(1, &input, sizeof(input));
}

void InputInject::releaseAll() {
    for (uint16_t i = 0; i < keys.size(); ++i)
        if (keys[i]) handle({.type = IN_KEY_UP, .vk = i});
    constexpr DWORD up[] = {MOUSEEVENTF_LEFTUP, MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_MIDDLEUP};
    for (size_t i = 0; i < buttons.size(); ++i) {
        if (!buttons[i]) continue;
        INPUT input{};
        input.type = INPUT_MOUSE;
        input.mi.dwFlags = up[i];
        SendInput(1, &input, sizeof(input));
    }
    buttons.reset();
}
