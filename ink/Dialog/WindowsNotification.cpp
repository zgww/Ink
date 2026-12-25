#include "WindowsNotification.h"
#include "../Core/Window.h"
#include "../Core/Defines_win.h"
#include "../Naga/Utf8Util.h"
#include <shellapi.h>

namespace {
template <size_t N> void copyText(wchar_t (&target)[N], const std::string& text) {
    auto wide = Utf8Util::toutf16(text);
    size_t count = std::min(wide.size(), N - 1);
    if (count && IS_HIGH_SURROGATE(wide[count - 1])) --count;
    std::copy_n(wide.data(), count, target);
    target[count] = 0;
}
} // namespace

bool WindowsNotification::notifyShell(unsigned command, NOTIFYICONDATAW& data) {
    return Shell_NotifyIconW(command, &data) != FALSE;
}

bool WindowsNotification::show(Window* win, const std::string& title, const std::string& message,
                               Level level, bool silent) {
    if (!win || !win->data || message.empty() || message.front() == '\0') return false;
    auto keepAlive = pinRef(this);
    // Use a separate ID per request so late callbacks cannot dismiss its replacement.
    static unsigned nextId = 0x8000;
    if (nextId > 0xffff) nextId = 0x8000;
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = HWND(win->id);
    data.uID = nextId++;
    data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_INFO;
    data.uCallbackMessage = INK_WM_NOTIFICATION;
    data.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    data.dwInfoFlags = level == Level::Warning ? NIIF_WARNING : level == Level::Error ? NIIF_ERROR : NIIF_INFO;
    if (silent) data.dwInfoFlags |= NIIF_NOSOUND;
    copyText(data.szTip, title);
    copyText(data.szInfoTitle, title);
    copyText(data.szInfo, message);
    if (!notifyShell(NIM_ADD, data)) return false;

    dismiss();
    if (win->notification) win->notification->dismiss();
    iconId = data.uID;
    owner = pinRef(win);
    win->notification = keepAlive;
    // Suppressed banners and Explorer restarts may produce no final message.
    cleanup = mkTimerTimeout(CLOSURE([self = keepAlive] { self->dismiss(); }), 60000);
    return true;
}

void WindowsNotification::dismiss() {
    if (!owner) return;
    auto keepAlive = pinRef(this);
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = HWND(owner->id);
    data.uID = iconId;
    cleanup->cancel();
    cleanup.reset();
    owner->notification.reset();
    owner.reset();
    notifyShell(NIM_DELETE, data);
}

void WindowsNotification::handleMessage(unsigned id, unsigned event) {
    if (!owner || id != iconId) return;
    Event result;
    switch (event) {
    case NIN_BALLOONSHOW: result = Event::Shown; break;
    case NIN_BALLOONUSERCLICK: result = Event::Clicked; break;
    case NIN_BALLOONHIDE: result = Event::Dismissed; break;
    case NIN_BALLOONTIMEOUT: result = Event::TimedOut; break;
    default: return;
    }
    auto callback = onEvent.load();
    if (result != Event::Shown) dismiss();
    if (callback) callback->invoke(result);
}

bool showNotification(Window* owner, const std::string& title, const std::string& message,
                      WindowsNotification::Level level, bool silent) {
    return gc::make<WindowsNotification>()->show(owner, title, message, level, silent);
}
