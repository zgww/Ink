#include "Desktop.h"
#include <shlobj.h>
#include <dwmapi.h>
#include <format>
#include <algorithm>

namespace tools {
namespace fs = std::filesystem;
std::string utf8(std::wstring_view value) {
    int n = WideCharToMultiByte(CP_UTF8, 0, value.data(), int(value.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    if (n) WideCharToMultiByte(CP_UTF8, 0, value.data(), int(value.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::wstring wide(std::string_view value) {
    int n = MultiByteToWideChar(CP_UTF8, 0, value.data(), int(value.size()), nullptr, 0);
    std::wstring s(n, 0);
    if (n) MultiByteToWideChar(CP_UTF8, 0, value.data(), int(value.size()), s.data(), n);
    return s;
}
static fs::path folder(REFKNOWNFOLDERID id) {
    PWSTR path{};
    if (FAILED(SHGetKnownFolderPath(id, 0, nullptr, &path))) return {};
    fs::path result(path);
    CoTaskMemFree(path);
    return result;
}

fs::path dataPath() {
    auto root = folder(FOLDERID_LocalAppData);
    if (root.empty()) return {};
    auto path = root / L"ScreenTool";
    std::error_code ec;
    fs::create_directories(path, ec);
    return ec ? fs::path{} : path / L"data.db";
}

std::vector<Item> programs() {
    std::vector<Item> items;
    for (const auto& path : {folder(FOLDERID_Programs), folder(FOLDERID_CommonPrograms)}) {
        std::error_code ec;
        fs::recursive_directory_iterator it(path, fs::directory_options::skip_permission_denied, ec);
        for (; !ec && it != fs::recursive_directory_iterator{}; it.increment(ec)) {
            auto& file = it->path();
            if (_wcsicmp(file.extension().c_str(), L".lnk") == 0)
                items.push_back({0, utf8(file.stem().wstring()), false, 0, utf8(file.wstring())});
        }
    }
    std::sort(items.begin(), items.end(), [](auto& a, auto& b) { return a.text < b.text; });
    return items;
}

bool topmost(HWND hwnd) { return (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; }
bool setPinned(HWND hwnd, bool on) {
    return IsWindow(hwnd) && SetWindowPos(hwnd, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

std::vector<Item> windows() {
    std::vector<Item> items;
    EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
        DWORD pid{}, cloaked{};
        GetWindowThreadProcessId(hwnd, &pid);
        if (!IsWindowVisible(hwnd) || pid == GetCurrentProcessId() || hwnd == GetShellWindow() ||
            (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) return TRUE;
        DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        wchar_t caption[512]{};
        if (!cloaked && GetWindowTextW(hwnd, caption, 512))
            reinterpret_cast<std::vector<Item>*>(param)->push_back({reinterpret_cast<int64_t>(hwnd), utf8(caption), topmost(hwnd), int(pid)});
        return TRUE;
    }, reinterpret_cast<LPARAM>(&items));
    return items;
}

std::string hexColor(uint32_t value) { return std::format("#{:06X}", value & 0xffffff); }
std::string rgbColor(uint32_t value) {
    return std::format("rgb({}, {}, {})", value >> 16 & 255, value >> 8 & 255, value & 255);
}

bool putClipboard(HWND owner, int format, const std::string& value) {
    std::wstring text;
    const void* bytes = value.data();
    size_t size = value.size();
    if (format == CF_UNICODETEXT) {
        text = wide(value);
        bytes = text.c_str();
        size = (text.size() + 1) * sizeof(wchar_t);
    } else if (format != CF_DIB && format != CF_HDROP) return false;
    if (!size) return false;
    auto block = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!block) return false;
    if (auto p = GlobalLock(block)) {
        memcpy(p, bytes, size);
        GlobalUnlock(block);
        if (OpenClipboard(owner)) {
            bool ok = EmptyClipboard() && SetClipboardData(format, block);
            CloseClipboard();
            if (ok) return true;
        }
    }
    GlobalFree(block);
    return false;
}

bool captureClipboard(HWND owner, Store& store) {
    if (GetClipboardOwner() == owner) return true;
    if (!OpenClipboard(owner)) return false;
    struct Close { bool open = true; ~Close() { if (open) CloseClipboard(); } } close;
    if (IsClipboardFormatAvailable(RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing"))) return true;
    if (auto allow = GetClipboardData(RegisterClipboardFormatW(L"CanIncludeInClipboardHistory"))) {
        auto value = static_cast<DWORD*>(GlobalLock(allow));
        bool skip = !value || GlobalSize(allow) < sizeof(DWORD) || !*value;
        if (value) GlobalUnlock(allow);
        if (skip) return true;
    }
    for (int format : {CF_HDROP, CF_UNICODETEXT, CF_DIB}) {
        auto handle = GetClipboardData(format);
        if (!handle) continue;
        auto size = GlobalSize(handle);
        const size_t limit = format == CF_UNICODETEXT ? 1024 * 1024 : 16 * 1024 * 1024;
        if (!size || size > limit) continue;
        std::string caption, blob;
        if (format == CF_HDROP) {
            wchar_t first[MAX_PATH]{};
            auto count = DragQueryFileW(HDROP(handle), 0xffffffff, nullptr, 0);
            DragQueryFileW(HDROP(handle), 0, first, MAX_PATH);
            caption = std::format("{} 个文件  {}", count, utf8(first));
        }
        auto p = static_cast<const char*>(GlobalLock(handle));
        if (!p) continue;
        if (format == CF_UNICODETEXT) {
            auto str = reinterpret_cast<const wchar_t*>(p);
            std::wstring_view text(str,wcsnlen(str,size/sizeof(wchar_t)));
            // A key copied for the tray dialog must not be saved in plaintext history.
            const auto start=text.find_first_not_of(L" \r\n\t");
            if (start!=text.npos) {
                auto token=text.substr(start,text.find_last_not_of(L" \r\n\t")-start+1);
                if (token.starts_with(L"sk-") && token.size()>=16 && token.find_first_of(L" \r\n\t")==token.npos) {
                    GlobalUnlock(handle);
                    return true;
                }
            }
            caption = utf8(text);
        } else {
            if (format == CF_DIB && size >= sizeof(BITMAPINFOHEADER)) {
                auto info = reinterpret_cast<const BITMAPINFOHEADER*>(p);
                caption = std::format("图片  {} × {}", info->biWidth, std::abs(int64_t(info->biHeight)));
            }
            blob.assign(p, size);
        }
        GlobalUnlock(handle);
        CloseClipboard();
        close.open = false;
        if (!caption.empty()) store.add(Page::history, caption, format, blob);
        return true;
    }
    return true;
}

}
