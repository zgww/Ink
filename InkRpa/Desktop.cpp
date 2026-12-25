#include "Desktop.h"
#include <shlobj.h>
#include <winrt/base.h>
#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <map>

namespace rpa {
std::vector<WORD> chord(std::string text) {
    static const std::map<std::string, WORD> named = {
        {"ENTER", VK_RETURN}, {"SPACE", VK_SPACE}, {"ESC", VK_ESCAPE}, {"TAB", VK_TAB},
        {"LEFT", VK_LEFT}, {"RIGHT", VK_RIGHT}, {"UP", VK_UP}, {"DOWN", VK_DOWN},
        {"BACKSPACE", VK_BACK}, {"DELETE", VK_DELETE}, {"HOME", VK_HOME}, {"END", VK_END},
        {"PAGEUP", VK_PRIOR}, {"PAGEDOWN", VK_NEXT}
    };
    std::ranges::transform(text, text.begin(), [](unsigned char c) { return char(std::toupper(c)); });
    std::vector<WORD> keys;
    for (auto pos = text.find('+'); pos != std::string::npos; pos = text.find('+')) {
        auto prefix = text.substr(0, pos);
        WORD key = prefix == "CTRL" ? VK_CONTROL : prefix == "SHIFT" ? VK_SHIFT : prefix == "ALT" ? VK_MENU : 0;
        if (!key || std::ranges::find(keys, key) != keys.end()) return {};
        keys.push_back(key);
        text.erase(0, pos + 1);
    }
    if (text.size() == 1 && ((text[0] >= 'A' && text[0] <= 'Z') || (text[0] >= '0' && text[0] <= '9')))
        keys.push_back(text[0]);
    else if (auto it = named.find(text); it != named.end()) keys.push_back(it->second);
    else return {};
    return keys;
}

std::vector<INPUT> keyboardInput(const Step& step) {
    std::vector<INPUT> result;
    auto append = [&](WORD vk, WORD scan, DWORD flags) {
        INPUT input{};
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = vk;
        input.ki.wScan = scan;
        input.ki.dwFlags = flags;
        if ((vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_DELETE) input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        result.push_back(input);
    };
    if (step.kind == Kind::Text) {
        for (auto c : winrt::to_hstring(step.value)) {
            append(0, c, KEYEVENTF_UNICODE);
            append(0, c, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
        }
    } else {
        auto keys = chord(step.value);
        for (auto key : keys) append(key, 0, 0);
        for (auto i = keys.rbegin(); i != keys.rend(); ++i) append(*i, 0, KEYEVENTF_KEYUP);
    }
    return result;
}

static std::string capture() {
    PWSTR folder = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Pictures, KF_FLAG_CREATE, nullptr, &folder))) return "找不到图片目录";
    std::filesystem::path dir(folder);
    CoTaskMemFree(folder);
    dir /= L"InkRpa";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) return "无法创建截图目录";
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (w <= 0 || h <= 0 || int64_t(w) * h > 64000000) return "桌面尺寸无效或过大";
    BITMAPINFO info{};
    auto& header = info.bmiHeader;
    header.biSize = sizeof(header);
    header.biWidth = w; header.biHeight = -h;
    header.biPlanes = 1; header.biBitCount = 32;
    header.biSizeImage = w * h * 4;
    BITMAPFILEHEADER fileHeader{};
    fileHeader.bfType = 0x4d42;
    fileHeader.bfOffBits = sizeof(fileHeader) + sizeof(header);
    fileHeader.bfSize = fileHeader.bfOffBits + header.biSizeImage;
    auto path = dir / std::format(L"screen-{}-{}.bmp", GetCurrentProcessId(), GetTickCount64());
    std::ofstream out(path, std::ios::binary);
    if (!out) return "无法写入图片目录";
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    void* pixels = nullptr;
    auto bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    auto old = SelectObject(dc, bitmap);
    bool ok = screen && dc && bitmap && old && BitBlt(dc, 0, 0, w, h, screen,
        GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN), SRCCOPY | CAPTUREBLT);
    if (ok) {
        GdiFlush();
        out.write(reinterpret_cast<char*>(&fileHeader), sizeof(fileHeader));
        out.write(reinterpret_cast<char*>(&header), sizeof(header));
        out.write(static_cast<char*>(pixels), header.biSizeImage);
    }
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    out.close();
    if (ok && out) return {};
    std::filesystem::remove(path, ec);
    return "桌面截图失败";
}

std::string executeDesktop(const Step& step, HWND editor) {
    if (step.kind == Kind::Capture) return capture();
    if (step.kind == Kind::Launch) {
        auto path = winrt::to_hstring(step.value);
        std::wstring drive(path.c_str(), 3);
        if (GetDriveTypeW(drive.c_str()) != DRIVE_FIXED) return "请选择本机固定磁盘上的程序";
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION proc{};
        if (!CreateProcessW(path.c_str(), nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &proc))
            return std::format("程序启动失败，系统错误 {}", GetLastError());
        CloseHandle(proc.hThread);
        CloseHandle(proc.hProcess);
        return {};
    }
    std::vector<INPUT> inputs;
    if (step.mouse()) {
        POINT p{std::stoi(step.x), std::stoi(step.y)};
        if (!MonitorFromPoint(p, MONITOR_DEFAULTTONULL)) return "坐标在屏幕外";
        if (GetAncestor(WindowFromPoint(p), GA_ROOT) == editor) return "目标是流程编辑器，请先移开窗口";
        POINT current{};
        if (!SetCursorPos(p.x, p.y) || !GetCursorPos(&current) || current.x != p.x || current.y != p.y) return "无法移动鼠标";
        if (step.kind == Kind::Move) return {};
        bool right = step.kind == Kind::Right;
        INPUT down{}, up{};
        down.type = up.type = INPUT_MOUSE;
        down.mi.dwFlags = right ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN;
        up.mi.dwFlags = right ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP;
        inputs = {down, up};
        if (step.kind == Kind::Double) inputs.insert(inputs.end(), {down, up});
    } else {
        auto target = GetForegroundWindow();
        if (!target || target == editor) return "请先切换到目标窗口";
        inputs = keyboardInput(step);
    }
    if (inputs.empty() || SendInput(UINT(inputs.size()), inputs.data(), sizeof(INPUT)) != inputs.size())
        return "输入未完整发送，请检查目标窗口权限";
    return {};
}
}
