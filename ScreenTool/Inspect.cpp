#include "PeStructure.h"
#include <dwmapi.h>
#include <algorithm>
#include <cstring>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>

namespace tools {
namespace {
using Imports = std::map<std::string, std::vector<TreeEntry>>;
struct Exports {
    uint32_t base{};
    std::vector<TreeEntry> functions;
};

std::string handleText(HWND hwnd) {
    return std::format("0x{:08X}", uintptr_t(hwnd));
}

std::string windowLabel(HWND hwnd) {
    wchar_t cls[256]{}, title[512]{};
    GetClassNameW(hwnd, cls, int(std::size(cls)));
    GetWindowTextW(hwnd, title, int(std::size(title)));
    std::string text = handleText(hwnd) + "   " + utf8(cls);
    if (*title) text += "   " + utf8(title);
    for (char& c : text) if (c == '\r' || c == '\n' || c == '\t') c = ' ';
    return text;
}
}

Inspection inspectFile(const std::filesystem::path& path, FileView view) try {
    if (view == FileView::locks) return inspectLocks(path);
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return {{}, "无法打开文件，请检查路径和读取权限"};
    const std::streamoff size = file.tellg();
    if (size > 512LL * 1024 * 1024) return {{}, "文件超过 512 MB"};
    if (size < 64) return {{}, "无效的 PE 文件"};
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    if (!file.seekg(0).read(reinterpret_cast<char*>(bytes.data()), size)) return {{}, "文件读取失败"};
    // pe-parse keeps process-wide error state. Both file pages can have pending jobs.
    static std::mutex parser;
    std::lock_guard lock(parser);
    using Image = std::unique_ptr<peparse::parsed_pe, decltype(&peparse::DestructParsedPE)>;
    Image image(peparse::ParsePEFromPointer(bytes.data(), uint32_t(size)), peparse::DestructParsedPE);
    if (!image) return {{}, "无法解析 PE 文件，请选择有效的 EXE 或 DLL"};

    TreeEntry root{utf8(path.filename().wstring()), utf8(path.wstring())};
    if (auto arch = peparse::GetMachineAsString(image.get())) root.label += std::string("   ") + arch;
    if (view == FileView::structure) return peStructure(*image, bytes, std::move(root));
    if (view == FileView::resources) return peResources(*image,std::move(root));

    Imports imports;
    peparse::IterImpVAString(image.get(), [](void* data, const peparse::VA&, const std::string& module,
                                            const std::string& name) {
        (*static_cast<Imports*>(data))[module].push_back({name, name});
        return 0;
    }, &imports);
    Exports exports;
    // IterExpFull reports a zero-based index into the export address table.
    std::vector<uint8_t> directory;
    constexpr auto offset = offsetof(peparse::export_dir_table, OrdinalBase);
    if (peparse::GetDataDirectoryEntry(image.get(), peparse::DIR_EXPORT, directory) &&
        directory.size() >= offset + sizeof(exports.base))
        std::memcpy(&exports.base, directory.data() + offset, sizeof(exports.base));
    peparse::IterExpFull(image.get(), [](void* data, const peparse::VA&, uint16_t index, const std::string&,
                                        const std::string& name, const std::string& forward) {
        auto& out = *static_cast<Exports*>(data);
        auto ordinal = std::format("#{}", out.base + index);
        auto label = name.empty() ? ordinal : name + "   " + ordinal;
        if (!forward.empty()) label += "   →   " + forward;
        out.functions.push_back({std::move(label), name.empty() ? ordinal : name});
        return 0;
    }, &exports);
    TreeEntry dependencies{std::format("DLL 依赖 ({})", imports.size())};
    for (auto& [module, functions] : imports) {
        auto label = std::format("{} ({})", module, functions.size());
        dependencies.children.push_back({label, module, false, std::move(functions)});
    }
    auto count = exports.functions.size();
    root.children.push_back(std::move(dependencies));
    root.children.push_back({std::format("导出函数 ({})", count), {}, true, std::move(exports.functions)});
    return {std::move(root)};
} catch (const std::exception&) {
    return {{}, "读取 PE 文件失败"};
}

std::vector<Item> windowChoices() {
    std::vector<Item> result;
    EnumWindows([](HWND hwnd, LPARAM data) -> BOOL {
        DWORD pid{}, cloaked{};
        if (!IsWindowVisible(hwnd) || !GetWindowThreadProcessId(hwnd, &pid)) return TRUE;
        DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        if (!cloaked) reinterpret_cast<std::vector<Item>*>(data)->push_back(
            {int64_t(hwnd), windowLabel(hwnd), false, int(pid)});
        return TRUE;
    }, LPARAM(&result));
    return result;
}

Inspection inspectWindow(HWND root, DWORD pid) {
    auto valid = [&] {
        DWORD current{};
        return root && GetWindowThreadProcessId(root, &current) && current == pid;
    };
    if (!valid()) return {{}, "目标窗口已关闭，请重新选择"};
    // EnumChildWindows visits all descendants. Group by immediate parent, including hidden children.
    using Children = std::map<HWND, std::vector<HWND>>;
    Children children;
    EnumChildWindows(root, [](HWND hwnd, LPARAM data) -> BOOL {
        (*reinterpret_cast<Children*>(data))[GetAncestor(hwnd, GA_PARENT)].push_back(hwnd);
        return TRUE;
    }, LPARAM(&children));
    auto build = [&](auto& self, HWND hwnd) -> TreeEntry {
        TreeEntry node{windowLabel(hwnd), handleText(hwnd)};
        if (!(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE)) node.label += "   [隐藏]";
        if (auto found = children.extract(hwnd)) {
            for (auto child : found.mapped())
                if (GetAncestor(child, GA_PARENT) == hwnd) node.children.push_back(self(self, child));
        }
        return node;
    };
    auto result = build(build, root);
    if (!valid()) return {{}, "目标窗口已关闭，请重新选择"};
    result.label += std::format("   PID {}", pid);
    return {std::move(result)};
}
}
