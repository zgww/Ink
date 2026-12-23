#include "Hub.h"
#include <commctrl.h>
#include <format>
#include <sstream>

namespace tools {
namespace {
constexpr int pinCommand = 0x1010;
constexpr int noteMinWidth = 190, noteMinHeight = 130;
constexpr UINT restoreNote = WM_APP + 22;

bool desktopHost(HWND hwnd) {
    if (!hwnd) return false;
    if (hwnd == GetShellWindow()) return true;
    wchar_t name[32]{};
    return GetClassNameW(hwnd, name, 32) && wcscmp(name, L"WorkerW") == 0 &&
           FindWindowExW(hwnd, nullptr, L"SHELLDLL_DefView", nullptr);
}
}

void NoteView::saveNote(bool open) {
    KillTimer(hwnd, 1);
    item.text = editor->value;
    item.marked = open;
    RECT r{};
    if (!IsIconic(hwnd) && GetWindowRect(hwnd, &r))
        item.detail = std::format("{} {} {} {} {}", r.left, r.top, r.right-r.left, r.bottom-r.top, int(topmost(hwnd)));
    if (!owner->db->update(item)) MessageBeep(MB_ICONWARNING);
    if (owner->hub) PostMessageW(owner->hub, noteChanged, 0, 0);
}

void NoteView::togglePin() {
    if (!setPinned(hwnd, !topmost(hwnd))) { MessageBeep(MB_ICONWARNING); return; }
    react();
    saveNote(true);
}

LRESULT CALLBACK NoteView::hook(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto note = reinterpret_cast<NoteView*>(data);
    switch (msg) {
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {noteMinWidth, noteMinHeight};
        break;
    case WM_SETFOCUS: insFocus()->focus(note->editor.get()); break;
    case WM_KILLFOCUS: note->editor->blur(); break;
    case WM_TIMER:
        if (wp != 1) break;
        [[fallthrough]];
    case WM_EXITSIZEMOVE:
        note->saveNote(IsWindowVisible(hwnd));
        return 0;
    case WM_SYSCOMMAND:
        if ((wp & 0xfff0) == SC_MINIMIZE) return 0;
        if (wp == pinCommand) { note->togglePin(); return 0; }
        break;
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) PostMessageW(hwnd, restoreNote, 0, 0);
        break;
    case restoreNote:
        if (IsWindowVisible(hwnd) && IsIconic(hwnd)) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        return 0;
    case WM_CLOSE:
        note->saveNote(false);
        note->editor->blur();
        ShowWindow(hwnd, SW_HIDE);
        return 0;
    case WM_DESTROY:
        note->owner->entries.erase(note->item.id);
        note->editor->blur();
        RemoveWindowSubclass(hwnd, hook, id);
        break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

HWND Notes::show(Item item) {
    if (auto it = entries.find(item.id); it != entries.end()) {
        auto note = it->second;
        auto hwnd = note->hwnd;
        ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(hwnd);
        note->saveNote(true);
        return hwnd;
    }
    auto win = gc::make<Window>();
    auto note = gc::make<NoteView>();
    auto hwnd = HWND(win->id);
    note->hwnd = hwnd;
    note->owner = this;
    note->item = std::move(item);
    win->devicePixelRatio = 1;
    win->showFps = false;
    win->setTitle(std::format("便签 {}", note->item.id).c_str());
    win->setRootView(note.get());
    win->setBorderless(true);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & ~WS_EX_APPWINDOW) | WS_EX_TOOLWINDOW);
    SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) & ~(WS_MINIMIZEBOX | WS_MAXIMIZEBOX));
    int x{}, y{}, w = 320, h = 250, pin{};
    std::istringstream saved(note->item.detail);
    bool restore = bool(saved >> x >> y >> w >> h >> pin);
    w = std::max(w, noteMinWidth);
    h = std::max(h, noteMinHeight);
    RECT rect{x, y, x+w, y+h};
    if (restore && MonitorFromRect(&rect, MONITOR_DEFAULTTONULL)) win->setRect(x, y, w, h);
    else {
        win->setSize(w, h);
        win->moveToCenter();
    }
    if (pin) setPinned(hwnd, true);
    AppendMenuW(GetSystemMenu(hwnd, FALSE), MF_STRING, pinCommand, L"切换置顶");
    note->react();
    if (!SetWindowSubclass(hwnd, NoteView::hook, 1, DWORD_PTR(note.get()))) {
        win->close();
        return nullptr;
    }
    entries[note->item.id] = note.get();
    win->show();
    SetForegroundWindow(hwnd);
    if (GetFocus() == hwnd) insFocus()->focus(note->editor.get());
    note->saveNote(true);
    return hwnd;
}

void Notes::syncDesktop() {
    if (entries.empty()) return;
    HWND desktop = GetForegroundWindow();
    if (!desktopHost(desktop) || !GetWindow(desktop, GW_HWNDNEXT)) {
        nextDesktopCheck = 0;
        return;
    }
    auto now = GetTickCount64();
    if (now < nextDesktopCheck) return;

    // Show Desktop can raise the icon host above normal windows without minimizing them.
    // Snapshot the order before moving anything, so overlapping notes keep their order.
    struct Order {
        HWND desktop;
        bool below = false;
        std::vector<HWND> covered;
        Notes* notes;
    } order{desktop, false, {}, this};
    if (!EnumWindows([](HWND hwnd, LPARAM data) -> BOOL {
        auto& order = *reinterpret_cast<Order*>(data);
        if (hwnd == order.desktop) order.below = true;
        else if (order.below) {
            for (auto [id, note] : order.notes->entries) {
                if (note->hwnd == hwnd && IsWindowVisible(hwnd)) order.covered.push_back(hwnd);
            }
        }
        return TRUE;
    }, LPARAM(&order)) || !order.below || GetForegroundWindow() != desktop) return;
    if (order.covered.empty()) {
        nextDesktopCheck = now + 1000;
        return;
    }
    HWND after = GetWindow(desktop, GW_HWNDPREV);
    if (after && topmost(after)) after = HWND_TOP;
    for (HWND hwnd : order.covered) {
        if (SetWindowPos(hwnd, topmost(hwnd) ? HWND_TOPMOST : after, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER))
            after = topmost(hwnd) ? HWND_TOP : hwnd;
    }
}

void Notes::remove(int64_t id) {
    if (auto it = entries.find(id); it != entries.end()) {
        it->second->getWindow()->close();
    }
    db->remove(id);
}

void Notes::closeAll() {
    while (!entries.empty()) {
        auto note = entries.begin()->second;
        if (IsWindowVisible(note->hwnd)) note->saveNote(true);
        note->getWindow()->close();
    }
}
}
