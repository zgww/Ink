#include "Json.h"
#include <fstream>
#include <shlobj.h>

namespace agent {
namespace fs = std::filesystem;
constexpr size_t maxFile = 8 * 1024 * 1024;
fs::path historyPath() {
    wchar_t dir[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, dir))) return {};
    return fs::path(dir) / L"InkAgent" / L"history.json";
}
vector<Chat> load(const fs::path& path) {
    if (!fs::exists(path)) return {};
    auto bytes = fs::file_size(path);
    require(bytes <= maxFile, "历史记录超过 8 MiB");
    string raw(bytes, '\0');
    std::ifstream in(path, std::ios::binary);
    require(bool(in.read(raw.data(), bytes)), "读取历史记录失败");
    auto root = JsonObject::Parse(to_hstring(raw));
    require(root.GetNamedNumber(L"version") == 1, "历史记录版本无效");
    vector<Chat> chats;
    for (auto entry : root.GetNamedArray(L"chats")) {
        auto obj = entry.GetObject();
        require(chats.size() < 100, "会话数量过多");
        auto& chat = chats.emplace_back();
        chat.endpoint = get(obj, L"endpoint", 2048);
        chat.model = get(obj, L"model", 180);
        for (auto value : obj.GetNamedArray(L"tasks")) {
            auto task = value.GetObject();
            require(chat.tasks.size() < 64, "待办数量过多");
            chat.tasks.push_back({get(task, L"title", 256), task.GetNamedBoolean(L"done")});
        }
        for (auto value : obj.GetNamedArray(L"turns")) {
            auto item = value.GetObject();
            require(chat.turns.size() < 100, "会话过长");
            auto& turn = chat.turns.emplace_back(get(item, L"prompt", 16384), get(item, L"answer"));
            for (auto line : item.GetNamedArray(L"trace")) {
                require(turn.trace.size() < 12, "工具记录过多");
                turn.trace.push_back(winrt::to_string(line.GetString()));
            }
        }
        require(!chat.turns.empty(), "会话数据不完整");
    }
    return chats;
}
void save(const fs::path& path, const vector<Chat>& chats) {
    require(!path.empty() && chats.size() <= 100, "请清理历史记录");
    JsonObject root;
    JsonArray entries;
    root.SetNamedValue(L"version", JsonValue::CreateNumberValue(1));
    for (auto& chat : chats) {
        JsonObject obj;
        put(obj, L"endpoint", chat.endpoint);
        put(obj, L"model", chat.model);
        JsonArray tasks, turns;
        for (auto& task : chat.tasks) {
            JsonObject value;
            put(value, L"title", task.title);
            value.SetNamedValue(L"done", JsonValue::CreateBooleanValue(task.done));
            tasks.Append(value);
        }
        for (auto& turn : chat.turns) {
            JsonObject value;
            put(value, L"prompt", turn.prompt);
            put(value, L"answer", turn.answer);
            JsonArray trace;
            for (auto& s : turn.trace) trace.Append(JsonValue::CreateStringValue(to_hstring(s)));
            value.SetNamedValue(L"trace", trace);
            turns.Append(value);
        }
        obj.SetNamedValue(L"turns", turns);
        obj.SetNamedValue(L"tasks", tasks);
        entries.Append(obj);
    }
    root.SetNamedValue(L"chats", entries);
    auto raw = winrt::to_string(root.Stringify());
    require(raw.size() <= maxFile, "历史记录超过 8 MiB");
    if (path.has_parent_path()) fs::create_directories(path.parent_path());
    auto tmp = path;
    tmp += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    auto f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    require(f != INVALID_HANDLE_VALUE, "无法创建历史文件");
    DWORD n{};
    bool ok = WriteFile(f, raw.data(), DWORD(raw.size()), &n, nullptr) && n == raw.size() && FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        throw std::runtime_error("无法写入历史文件");
    }
}
} // namespace agent
