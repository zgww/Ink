#include "PeStructure.h"
#include <dwmapi.h>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>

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

std::string lower(std::string value) {
    std::transform(value.begin(),value.end(),value.begin(),[](unsigned char c){return char(std::tolower(c));});
    return value;
}

void property(TreeEntry& node,std::string label,std::string text) {
    if (!text.empty()) node.children.push_back({std::move(label),text,true,{},std::move(text)});
}

bool systemDll(std::string name) {
    name=lower(std::move(name));
    return name.starts_with("api-ms-win-") || name.starts_with("ext-ms-win-") ||
        name=="kernel32.dll" || name=="kernelbase.dll" || name=="ntdll.dll" ||
        name=="user32.dll" || name=="gdi32.dll" || name=="advapi32.dll" ||
        name=="ole32.dll" || name=="oleaut32.dll" || name=="shell32.dll" ||
        name=="combase.dll" || name=="ws2_32.dll" || name=="ucrtbase.dll";
}

std::filesystem::path findDll(const std::filesystem::path& image,const std::string& name) {
    auto candidate=image.parent_path()/wide(name);
    std::error_code ec;
    if (std::filesystem::is_regular_file(candidate,ec)) return candidate;
    wchar_t system[MAX_PATH]{},windows[MAX_PATH]{};
    GetSystemDirectoryW(system,std::size(system));
    if (std::filesystem::is_regular_file(std::filesystem::path(system)/wide(name),ec)) return std::filesystem::path(system)/wide(name);
    GetWindowsDirectoryW(windows,std::size(windows));
    if (std::filesystem::is_regular_file(std::filesystem::path(windows)/wide(name),ec)) return std::filesystem::path(windows)/wide(name);
    wchar_t path[32768]{};
    auto length=GetEnvironmentVariableW(L"PATH",path,std::size(path));
    if (length && length<std::size(path)) {
        std::wstring_view paths(path,length);
        size_t start=0;
        while (start<=paths.size()) {
            auto end=paths.find(L';',start);
            auto dir=paths.substr(start,end==paths.npos?paths.size()-start:end-start);
            if (!dir.empty()) {
                candidate=std::filesystem::path(dir)/wide(name);
                if (std::filesystem::is_regular_file(candidate,ec)) return candidate;
            }
            if (end==paths.npos) break;
            start=end+1;
        }
    }
    return {};
}

bool systemLocation(const std::filesystem::path& path) {
    wchar_t system[MAX_PATH]{};
    if (!GetSystemDirectoryW(system,std::size(system))) return false;
    auto left=lower(utf8(path.parent_path().wstring()));
    auto right=lower(utf8(std::filesystem::path(system).wstring()));
    return left==right;
}

void fileStatus(TreeEntry& group,const std::string& name,const std::filesystem::path& path,const char* status) {
    TreeEntry row{name+"   ·   "+status,path.empty()?name:utf8(path.wstring()),false};
    property(row,"状态",status);
    if (!path.empty()) property(row,"解析路径",utf8(path.wstring()));
    group.children.push_back(std::move(row));
}
}

Inspection inspectFile(const std::filesystem::path& path, FileView view) try {
    if (view == FileView::locks) return inspectLocks(path);
    if (view == FileView::portable) return inspectPortable(path);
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

Inspection inspectPortable(const std::filesystem::path& path) try {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    if (!file) return {{},"无法打开程序，请检查路径和读取权限"};
    auto size=file.tellg();
    if (size<64 || size>512LL*1024*1024) return {{},"无效的或过大的 PE 文件"};
    auto bytes=std::vector<uint8_t>(static_cast<size_t>(size));
    if (!file.seekg(0).read(reinterpret_cast<char*>(bytes.data()),size)) return {{},"程序读取失败"};
    static std::mutex parser;
    std::lock_guard lock(parser);
    using Image=std::unique_ptr<peparse::parsed_pe,decltype(&peparse::DestructParsedPE)>;
    Image image{peparse::ParsePEFromPointer(bytes.data(),uint32_t(size)),peparse::DestructParsedPE};
    if (!image) return {{},"无法解析 PE 文件，请选择 EXE 或 DLL"};
    TreeEntry root{"便携化检查 · "+utf8(path.filename().wstring()),utf8(path.wstring())};
    property(root,"程序路径",utf8(path.wstring()));
    property(root,"检查方式","静态导入分析 · 未启动目标程序");
    std::map<std::string,std::vector<TreeEntry>> imports;
    peparse::IterImpVAString(image.get(),[](void* data,const peparse::VA&,const std::string& module,const std::string& name) {
        (*static_cast<std::map<std::string,std::vector<TreeEntry>>*>(data))[lower(module)].push_back({name,name});
        return 0;
    },&imports);
    TreeEntry dlls{std::format("运行时 DLL ({})",imports.size())};
    size_t missing=0,system=0,local=0;
    for (auto& [name,functions]:imports) {
        auto found=findDll(path,name);
        auto provided=systemDll(name) || systemLocation(found);
        auto status=found.empty()?(provided?"系统提供":"缺失"):(provided?"系统目录":"已找到");
        if (!provided && found.empty()) ++missing; else if (provided) ++system; else ++local;
        TreeEntry dll{name+"   ·   "+status,found.empty()?name:utf8(found.wstring()),false,std::move(functions)};
        property(dll,"状态",status);
        if (!found.empty()) property(dll,"解析路径",utf8(found.wstring()));
        dlls.children.push_back(std::move(dll));
    }
    dlls.label+=std::format("   · 缺失 {} · 本地 {} · 系统 {}",missing,local,system);
    root.children.push_back(std::move(dlls));

    TreeEntry configs{"候选配置文件"};
    auto stem=path.stem().wstring();
    std::set<std::wstring> candidates={stem+L".config",stem+L".json",stem+L".ini",stem+L".yaml",stem+L".yml",
        stem+L".runtimeconfig.json",stem+L".deps.json",stem+L".dll.config",L"appsettings.json",L"settings.json"};
    size_t present=0,missingConfigs=0;
    for (auto& name:candidates) {
        std::error_code ec;
        auto config=path.parent_path()/name;
        if (std::filesystem::is_regular_file(config,ec)) {
            ++present; fileStatus(configs,utf8(name),config,"已找到");
        } else { ++missingConfigs; fileStatus(configs,utf8(name),{},"未找到 · 可能可选"); }
    }
    configs.label+=std::format("   · 已找到 {} · 未找到 {}",present,missingConfigs);
    root.children.push_back(std::move(configs));
    root.detail=std::format("{} 个导入 DLL · 缺失 {} · 配置文件已找到 {} · 未找到 {}（候选项可能可选）",
        imports.size(),missing,present,missingConfigs);
    return {std::move(root)};
} catch (...) { return {{},"便携化扫描失败"}; }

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
