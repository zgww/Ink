#include "Workflow.h"
#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <charconv>
#include <format>
#include <fstream>
#include <stdexcept>

namespace rpa {
namespace fs = std::filesystem;
using namespace winrt::Windows::Data::Json;
namespace {
constexpr size_t maxBytes = 4 * 1024 * 1024;
bool integer(const std::string& s, int low, int high) {
    int n{};
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
    return ec == std::errc{} && end == s.data() + s.size() && n >= low && n <= high;
}
}

Step::Step(Kind k) : kind(k), name(action().label), delay(k == Kind::Wait ? "1000" : "300") {
    if (k == Kind::Key) value = "Enter";
}

std::string Step::detail() const {
    if (mouse()) return x.empty() || y.empty() ? "待拾取坐标" : std::format("X: {}    Y: {}", x, y);
    if (kind == Kind::Wait) return delay + " ms";
    if (kind == Kind::Capture) return "图片 / InkRpa";
    if (value.empty()) return "待设置";
    if (kind == Kind::Launch) return value.substr(value.find_last_of("\\/") + 1);
    return value;
}

std::string Step::error() const {
    if (!integer(delay, 0, 3600000)) return "时间须为 0 到 3600000 的整数（毫秒）";
    if (mouse() && (!integer(x, -100000, 100000) || !integer(y, -100000, 100000))) return "请拾取或填写有效的屏幕坐标";
    if (kind == Kind::Text && (value.empty() || value.size() > 2048)) return "输入文字应为 1 到 2048 字节";
    if (kind == Kind::Key && chord(value).empty()) return "按键无效，请使用 Enter 或 Ctrl+A 等格式";
    if (kind == Kind::Launch) {
        fs::path file(winrt::to_hstring(value).c_str());
        if (!file.is_absolute() || file.root_name().wstring().size() != 2 || _wcsicmp(file.extension().c_str(), L".exe") != 0)
            return "请选择本机程序的完整 .exe 路径";
    }
    return {};
}

std::string Workflow::encode() const {
    JsonObject doc;
    doc.SetNamedValue(L"format", JsonValue::CreateStringValue(L"InkRpaWorkflow"));
    doc.SetNamedValue(L"version", JsonValue::CreateNumberValue(1));
    doc.SetNamedValue(L"repeats", JsonValue::CreateNumberValue(repeats));
    JsonArray list;
    for (auto& step : steps) {
        JsonObject item;
        auto put = [&](const wchar_t* key, const std::string& s) {
            item.SetNamedValue(key, JsonValue::CreateStringValue(winrt::to_hstring(s)));
        };
        put(L"type", step.action().id);
        put(L"name", step.name);
        put(L"delay", step.delay);
        if (step.mouse()) { put(L"x", step.x); put(L"y", step.y); }
        else if (step.kind != Kind::Wait && step.kind != Kind::Capture) put(L"value", step.value);
        list.Append(item);
    }
    doc.SetNamedValue(L"steps", list);
    return winrt::to_string(doc.Stringify());
}

Workflow Workflow::decode(const std::string& json) {
    auto doc = JsonObject::Parse(winrt::to_hstring(json));
    if (doc.GetNamedString(L"format") != L"InkRpaWorkflow" || doc.GetNamedNumber(L"version") != 1)
        throw std::runtime_error("不支持的流程格式或版本");
    Workflow flow;
    auto repeats = doc.GetNamedNumber(L"repeats");
    auto list = doc.GetNamedArray(L"steps");
    if (repeats < 1 || repeats > 100 || repeats != int(repeats) || list.Size() > 500)
        throw std::runtime_error("流程最多 500 步，循环 1 到 100 次");
    flow.repeats = int(repeats);
    for (auto v : list) {
        auto item = v.GetObjectW();
        auto get = [&](const wchar_t* key) {
            auto s = winrt::to_string(item.GetNamedString(key));
            if (s.find('\0') != std::string::npos) throw std::runtime_error("字段含有空字符");
            return s;
        };
        auto type = get(L"type");
        auto it = std::ranges::find(actions, type, &Action::id);
        if (it == std::end(actions)) throw std::runtime_error("未知动作类型");
        auto& s = flow.steps.emplace_back(it->kind);
        s.name = get(L"name");
        s.delay = get(L"delay");
        if (s.mouse()) { s.x = get(L"x"); s.y = get(L"y"); }
        else if (s.kind != Kind::Wait && s.kind != Kind::Capture) s.value = get(L"value");
    }
    return flow;
}

Workflow Workflow::load(const fs::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in || in.tellg() < 0 || in.tellg() > std::streamoff(maxBytes)) throw std::runtime_error("无法打开文件或文件超过 4 MB");
    std::string bytes(size_t(in.tellg()), '\0');
    if (!in.seekg(0).read(bytes.data(), bytes.size())) throw std::runtime_error("读取失败");
    return decode(bytes);
}

void Workflow::save(const fs::path& path) const {
    auto data = encode();
    if (data.size() > maxBytes) throw std::runtime_error("流程文件超过 4 MB");
    auto tmp = path.wstring() + L".tmp." + std::to_wstring(GetCurrentProcessId());
    HANDLE handle = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) throw std::runtime_error("无法写入目标目录");
    DWORD written = 0;
    bool ok = WriteFile(handle, data.data(), DWORD(data.size()), &written, nullptr) && written == data.size() && FlushFileBuffers(handle);
    CloseHandle(handle);
    if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        throw std::runtime_error("保存失败，原文件未修改");
    }
}

void Runner::record(const std::string& message) {
    status = message;
    if (log.size() == 100) log.erase(log.begin());
    log.push_back(message);
}

bool Runner::start(const Workflow& flow, bool simulate, uint64_t now) {
    if (active) return false;
    log.clear();
    index = -1;
    completed = 0;
    if (flow.steps.empty()) { record("请先添加步骤"); return false; }
    for (int i = 0; i < int(flow.steps.size()); ++i) {
        auto error = flow.steps[i].error();
        if (!error.empty()) { index = i; record(std::format("第 {} 步：{}", i + 1, error)); return false; }
    }
    plan = flow;
    active = true;
    preview = simulate;
    paused = waiting = false;
    round = 1;
    due = now + (preview ? 0 : 3000);
    record(preview ? "模拟运行：不会操作桌面" : "3 秒后执行，请切换到目标窗口 · F8 停止");
    return true;
}

void Runner::advance(uint64_t now, const Execute& execute) {
    if (!active || paused) return;
    if (now < due) {
        if (index < 0) status = std::format("{} 秒后执行，请切换到目标窗口 · F8 停止", (due - now + 999) / 1000);
        return;
    }
    if (waiting) {
        ++completed;
        waiting = false;
        if (index + 1 == int(plan.steps.size())) {
            if (round == plan.repeats) { stop(preview ? "模拟完成，未操作桌面" : "执行完成"); return; }
            ++round;
            index = -1;
        }
    }
    const auto& step = plan.steps[++index];
    const auto info = std::format("第 {} 轮 · 步骤 {} · {}", round, index + 1, step.action().label);
    if (!preview && step.kind != Kind::Wait) {
        auto error = execute(step);
        if (!error.empty()) { stop(info + " 失败：" + error); return; }
    }
    record((preview ? "模拟 · " : "") + info);
    waiting = true;
    due = now + (preview ? 350 : std::stoi(step.delay));
}

void Runner::pause(uint64_t now) {
    if (!active) return;
    paused = !paused;
    if (paused) remaining = due > now ? due - now : 0;
    else due = now + remaining + (preview ? 0 : 3000);
    record(paused ? "已暂停 · F8 停止" : preview ? "继续模拟" : "3 秒后继续，请切换到目标窗口");
}

void Runner::stop(const std::string& reason) {
    if (!active) return;
    active = paused = false;
    record(reason);
}
}
