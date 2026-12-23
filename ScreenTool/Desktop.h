#pragma once
#include "Store.h"
#include <windows.h>
#include <map>
#include <filesystem>

namespace tools {
std::string utf8(std::wstring_view value);
std::wstring wide(std::string_view value);
std::filesystem::path dataPath();
std::vector<Item> programs();
std::vector<Item> windows();
bool topmost(HWND hwnd);
bool setPinned(HWND hwnd, bool on);
std::string hexColor(uint32_t value);
std::string rgbColor(uint32_t value);
bool putClipboard(HWND owner, int format, const std::string& value);
bool captureClipboard(HWND owner, Store& store);

constexpr UINT noteChanged = WM_APP + 21;
class NoteView;
class Notes {
    // Each Ink window owns its root view until WM_DESTROY.
    std::map<int64_t, NoteView*> entries;
    ULONGLONG nextDesktopCheck = 0;
    friend class NoteView;
public:
    Store* db = nullptr;
    HWND hub{};
    HWND show(Item item);
    void syncDesktop();
    void remove(int64_t id);
    void closeAll();
};
}
