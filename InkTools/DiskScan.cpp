#include "DiskScan.h"
#include "Data.h"
#include <unordered_set>

namespace studio::storage {
void Usage::add(const Usage& other) {
    logical += other.logical;
    allocated += other.allocated;
    files += other.files;
    folders += other.folders;
}
string human(Bytes bytes) {
    if (bytes < 1024) return format("{} B", bytes);
    double value = double(bytes);
    for (auto unit : {"KiB", "MiB", "GiB", "TiB", "PiB", "EiB"}) {
        value /= 1024;
        if (value < 1024) return format("{:.2f} {}", value, unit);
    }
    return format("{} B", bytes);
}
Path Report::path(int index) const {
    vector<int> parts;
    for (; index > 0; index = entries[index].parent)
        parts.push_back(index);
    Path p = root;
    for (auto i = parts.rbegin(); i != parts.rend(); ++i)
        p /= entries[*i].name;
    return p;
}
string Report::csvFor(const vector<int>& indices, bool byType) const {
    Table data = {{"路径或类型", "逻辑大小（字节）", "占用空间（字节）", "文件数", "文件夹数", "状态"}};
    vector<decltype(types)::const_iterator> extensions;
    if (byType)
        for (auto it = types.begin(); it != types.end(); ++it)
            extensions.push_back(it);
    for (int id : indices) {
        const auto& u = byType ? extensions.at(id)->second : entries.at(id).usage;
        string name = byType ? to_string(extensions[id]->first) : utf(path(id));
        if (name.empty()) name = "无扩展名";
        string state = byType                   ? ""
                       : entries[id].incomplete ? "不完整"
                       : entries[id].shared     ? "重复硬链接"
                                                : "";
        data.push_back({name, std::to_string(u.logical), std::to_string(u.allocated), std::to_string(u.files),
                        std::to_string(u.folders), state});
    }
    return csv(data);
}
namespace {
struct Directory {
    HANDLE handle;
    ~Directory() {
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    }
};
std::wstring extended(const Path& path) {
    const auto& s = path.native();
    if (s.starts_with(L"\\\\?\\")) return s;
    if (s.starts_with(L"\\\\")) return L"\\\\?\\UNC\\" + s.substr(2);
    return L"\\\\?\\" + s;
}
void recordFile(Report& result, int index) {
    const auto& e = result.entries[index];
    auto dot = e.name.rfind(L'.');
    std::wstring ext;
    if (dot != e.name.npos && dot && dot + 1 < e.name.size()) {
        ext = e.name.substr(dot);
        CharLowerBuffW(ext.data(), DWORD(ext.size()));
    }
    result.types[ext].add(e.usage);
    for (int mode : {0, 1}) {
        auto& heap = result.largest[mode];
        auto larger = [&](int a, int b) {
            auto x = result.entries[a].usage.size(mode != 0), y = result.entries[b].usage.size(mode != 0);
            return x == y ? a < b : x > y;
        };
        if (heap.size() == 200) {
            if (!larger(index, heap.front())) continue;
            std::pop_heap(heap.begin(), heap.end(), larger);
            heap.pop_back();
        }
        heap.push_back(index);
        std::push_heap(heap.begin(), heap.end(), larger);
    }
}
} // namespace
Report scan(const Path& path, Progress& progress) {
    Report result;
    progress.files = 0;
    progress.folders = 0;
    progress.bytes = 0;
    result.root = fs::absolute(path).lexically_normal();
    if (!result.root.has_filename() && result.root != result.root.root_path())
        result.root = result.root.parent_path();
    result.entries.push_back({result.root.native(), -1, true});
    std::unordered_set<Bytes> ids;
    Usage counted;
    // Directory queries return file size, allocation and identity together, without reading file contents.
    alignas(FILE_ID_BOTH_DIR_INFO) std::array<std::byte, 65536> buffer;
    for (int i = 0; i < int(result.entries.size()); ++i) {
        if (progress.cancel) return {};
        if (!result.entries[i].directory) continue;
        auto name = extended(result.path(i));
        Directory dir{CreateFileW(name.c_str(), FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                  OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                                  nullptr)};
        BY_HANDLE_FILE_INFORMATION data{};
        if (dir.handle == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(dir.handle, &data) ||
            !(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            require(i != 0, "无法打开目录，请选择有读取权限的普通文件夹或磁盘根目录");
            ++result.errors;
            result.entries[i].incomplete = true;
            continue;
        }
        if (!i) {
            wchar_t system[64]{};
            result.deduplicated = GetVolumeInformationByHandleW(dir.handle, nullptr, 0, nullptr, nullptr,
                                                                nullptr, system, 64) &&
                                  !_wcsicmp(system, L"NTFS");
        }
        result.entries[i].begin = int(result.entries.size());
        while (true) {
            if (progress.cancel) return {};
            if (!GetFileInformationByHandleEx(dir.handle, FileIdBothDirectoryInfo, buffer.data(),
                                              DWORD(buffer.size()))) {
                DWORD error = GetLastError();
                if (error != ERROR_NO_MORE_FILES && error != ERROR_FILE_NOT_FOUND) {
                    require(i != 0, format("无法枚举目录（Windows 错误 {}）", error));
                    ++result.errors;
                    result.entries[i].incomplete = true;
                }
                break;
            }
            DWORD offset = 0;
            for (;;) {
                auto& item = *reinterpret_cast<const FILE_ID_BOTH_DIR_INFO*>(buffer.data() + offset);
                std::wstring_view part(item.FileName, item.FileNameLength / sizeof(wchar_t));
                if (part != L"." && part != L"..") {
                    if (item.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
                        ++result.links;
                    else {
                        bool folder = (item.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                        result.entries.push_back({std::wstring(part), i, folder});
                        if (folder)
                            ++counted.folders;
                        else {
                            auto& entry = result.entries.back();
                            auto id = Bytes(item.FileId.QuadPart);
                            entry.shared = result.deduplicated && id && !ids.insert(id).second;
                            if (entry.shared) ++result.shared;
                            entry.usage = {Bytes(item.EndOfFile.QuadPart),
                                           entry.shared ? 0 : Bytes(item.AllocationSize.QuadPart), 1, 0};
                            counted.add(entry.usage);
                            recordFile(result, int(result.entries.size()) - 1);
                        }
                    }
                }
                if (!item.NextEntryOffset) break;
                offset += item.NextEntryOffset;
            }
            progress.files = counted.files;
            progress.folders = counted.folders;
            progress.bytes = counted.logical;
        }
        result.entries[i].end = int(result.entries.size());
    }
    for (int i = int(result.entries.size()) - 1; i > 0; --i) {
        if (progress.cancel) return {};
        auto& entry = result.entries[i];
        auto& parent = result.entries[entry.parent];
        parent.usage.add(entry.usage);
        if (entry.directory) ++parent.usage.folders;
        parent.incomplete |= entry.incomplete;
    }
    return result;
}
} // namespace studio::storage
