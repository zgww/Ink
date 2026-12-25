#include "Task.h"
#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <fstream>
#include <set>
#include <stdexcept>

namespace collector {
using namespace winrt::Windows::Data::Json;
using winrt::to_string;
using winrt::to_hstring;
namespace {
void put(JsonObject& o, const wchar_t* key, const std::string& value) {
    o.SetNamedValue(key, JsonValue::CreateStringValue(to_hstring(value)));
}
std::string get(const JsonObject& o, const wchar_t* key, size_t max = 2048) {
    auto s = to_string(o.GetNamedString(key));
    if (s.size() > max || s.find('\0') != s.npos) throw std::runtime_error("规则过长或含无效字符");
    return s;
}
JsonObject resultObject(const std::string& json) {
    if (json.size() > 5 * 1024 * 1024) throw std::runtime_error("网页返回的数据过多");
    auto o = JsonObject::Parse(to_hstring(json));
    if (o.HasKey(L"error")) throw std::runtime_error(get(o,L"error",256));
    return o;
}
Field field(const JsonObject& o) {
    Field f{get(o,L"name",256), get(o,L"css"), get(o,L"attr",8)};
    if (f.attr != "text" && f.attr != "href" && f.attr != "src") throw std::runtime_error("未知字段类型");
    return f;
}
std::vector<Field> columns(const JsonObject& o) {
    auto a = o.GetNamedArray(L"fields");
    if (a.Size() > 12) throw std::runtime_error("每个任务最多 12 个字段");
    std::vector<Field> fields;
    for (auto v : a) fields.push_back(field(v.GetObjectW()));
    return fields;
}
}

std::string origin(const std::string& address) {
    if (address == exampleUrl || address == "ink:demo/2") return exampleUrl;
    if (address.size()>8192 || address.find_first_of("\r\n\t\\")!=address.npos || address.find('\0')!=address.npos) return {};
    try {
        winrt::Windows::Foundation::Uri uri(to_hstring(address));
        auto scheme = to_string(uri.SchemeName());
        if ((scheme != "http" && scheme != "https") || uri.Host().empty() || !uri.UserName().empty() || !uri.Password().empty()) return {};
        return scheme + "://" + to_string(uri.Host()) + ":" + std::to_string(uri.Port());
    } catch (...) { return {}; }
}

std::string Task::json(const std::string& mode) const {
    JsonObject o;
    if (mode.empty()) { put(o,L"format","InkCollector/1"); put(o,L"url",url); }
    else put(o,L"mode",mode);
    put(o,L"row",row); put(o,L"next",next);
    o.SetNamedValue(L"limit",JsonValue::CreateNumberValue(limit));
    JsonArray a;
    for (const auto& f : fields) {
        JsonObject item;
        put(item,L"name",f.name); put(item,L"css",f.css); put(item,L"attr",f.attr);
        a.Append(item);
    }
    o.SetNamedValue(L"fields",a);
    return to_string(o.Stringify());
}

Task Task::parse(const std::string& json) {
    auto o = JsonObject::Parse(to_hstring(json));
    if (get(o,L"format") != "InkCollector/1") throw std::runtime_error("不支持的任务格式");
    auto n = o.GetNamedNumber(L"limit");
    if (!(n >= 1 && n <= 30 && int(n) == n)) throw std::runtime_error("页数范围为 1–30");
    Task t{get(o,L"url",8192),get(o,L"row"),get(o,L"next"),columns(o),int(n)};
    if (origin(t.url).empty()) throw std::runtime_error("请输入有效的 HTTP 或 HTTPS 网址");
    return t;
}

void Task::apply(const std::string& mode, const std::string& result) {
    auto o = resultObject(result);
    Task updated = *this;
    if (mode == "detect") {
        updated.row = get(o,L"row"); updated.next = get(o,L"next"); updated.fields = columns(o);
    } else if (mode == "pick") {
        if (fields.size() >= 12) throw std::runtime_error("最多添加 12 个字段");
        updated.row = get(o,L"row"); updated.fields.push_back(field(o.GetNamedObject(L"field")));
    } else if (mode == "next") updated.next = get(o,L"next");
    std::set<std::string> names;
    for (auto& f : updated.fields) {
        auto name = f.name;
        for (int i = 2; !names.insert(f.name).second; ++i) f.name = name + " " + std::to_string(i);
    }
    *this = std::move(updated);
}

std::string Task::error() const {
    if (row.empty() || fields.empty()) return "请先识别列表或点选字段";
    std::set<std::string> names;
    for (auto& f : fields) {
        if (f.name.empty() || f.css.empty()) return "请填写字段名和 CSS 选择器";
        if (!names.insert(f.name).second) return "字段名不能重复";
    }
    if (limit > 1 && next.empty()) return "采集多页时请设置下一页链接";
    return {};
}

Page parsePage(const std::string& json, size_t count) {
    auto o = resultObject(json);
    Page page;
    page.next = get(o,L"next",8192);
    auto list = o.GetNamedArray(L"rows");
    if (list.Size() > 1000) throw std::runtime_error("单页最多 1000 行");
    for (auto value : list) {
        auto cells = value.GetArray();
        if (cells.Size() != count) throw std::runtime_error("字段数量不匹配");
        auto& row = page.rows.emplace_back();
        for (auto cell : cells) row.push_back(to_string(cell.GetString()));
    }
    return page;
}

std::string csv(const Task& task, const Table& rows) {
    std::string data = "\xef\xbb\xbf";
    auto line = [&](const Row& cells) {
        bool first = true;
        for (auto& s : cells) {
            if (!first) data += ',';
            first = false;
            data += '"';
            auto p = s.find_first_not_of(" \t\r\n");
            if (p != s.npos && std::string_view("=+-@").find(s[p]) != s.npos) data += '\'';
            for (char c : s) { if (c == '"') data += '"'; data += c; }
            data += '"';
        }
        data += "\r\n";
    };
    Row header;
    for (auto& f : task.fields) header.push_back(f.name);
    line(header);
    for (auto& r : rows) line(r);
    return data;
}

std::string jsonRows(const Task& task, const Table& rows) {
    JsonArray data;
    for (auto& r : rows) {
        JsonObject obj;
        for (size_t i=0; i<task.fields.size(); ++i) put(obj,to_hstring(task.fields[i].name).c_str(),r.at(i));
        data.Append(obj);
    }
    return to_string(data.Stringify());
}

void writeFile(const std::filesystem::path& path, const std::string& data) {
    auto temp = path.wstring() + L".tmp-" + std::to_wstring(GetCurrentProcessId());
    HANDLE out = CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (out == INVALID_HANDLE_VALUE) throw std::runtime_error("目标目录不可写");
    DWORD bytes{};
    bool ok = WriteFile(out,data.data(),DWORD(data.size()),&bytes,nullptr) && bytes == data.size() && FlushFileBuffers(out);
    CloseHandle(out);
    if (!ok || !MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str()); throw std::runtime_error("文件写入失败，请检查权限");
    }
}

Task loadTask(const std::filesystem::path& path) {
    std::ifstream in(path,std::ios::binary | std::ios::ate);
    if (!in || in.tellg()<0 || in.tellg()>std::streamoff(512*1024)) throw std::runtime_error("无法读取任务或文件过大");
    std::string data(size_t(in.tellg()),'\0');
    if (!in.seekg(0).read(data.data(),data.size())) throw std::runtime_error("读取任务失败");
    return Task::parse(data);
}
}
