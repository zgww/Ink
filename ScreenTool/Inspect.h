#pragma once
#include "Desktop.h"
#include "Capture.h"
#include <memory>
#include <optional>

namespace tools {
struct TreeEntry {
    std::string label;
    std::string value;
    bool open = true;
    std::vector<TreeEntry> children;
    std::string detail;
    std::shared_ptr<snip::Pixels> thumbnail;
    bool located = false;
};

struct Inspection {
    TreeEntry root;
    std::string error;
};

enum class FileView { dependencies, structure, resources, locks, portable };
Inspection inspectPortable(const std::filesystem::path& path);
Inspection inspectFile(const std::filesystem::path& path, FileView view = FileView::dependencies);
std::vector<Item> windowChoices();
Inspection inspectWindow(HWND root, DWORD pid);
Inspection inspectProbe(HWND target, DWORD pid);
Inspection inspectAutomation(HWND target, DWORD pid, std::optional<POINT> point = std::nullopt);
RECT automationBounds(POINT point);
Inspection inspectDisplays();
Inspection inspectError(const std::string& text);
Inspection inspectLocks(const std::filesystem::path& path);
}
