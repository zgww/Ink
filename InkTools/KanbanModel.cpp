#include "KanbanModel.h"
#include <chrono>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace studio::tasks {
using namespace winrt::Windows::Data::Json;

string localDate(int offset) {
    using namespace std::chrono;
    SYSTEMTIME t{};
    GetLocalTime(&t);
    auto date = year_month_day{sys_days{year{t.wYear} / t.wMonth / t.wDay} + days(offset)};
    return format("{:04}-{:02}-{:02}", int(date.year()), unsigned(date.month()), unsigned(date.day()));
}
static bool validDate(const string& date) {
    if (date.empty()) return true;
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') return false;
    for (int i = 0; i < 10; ++i)
        if (i != 4 && i != 7 && (date[i] < '0' || date[i] > '9')) return false;
    int y = std::stoi(date.substr(0, 4));
    return y > 0 && (std::chrono::year(y) / std::stoi(date.substr(5, 2)) / std::stoi(date.substr(8, 2))).ok();
}
void validate(const Card& card) {
    require(card.title.find_first_not_of(" \t\r\n") != string::npos, "请填写任务标题");
    require(validDate(card.due), "请填写有效日期（YYYY-MM-DD），或清空截止日期");
    require(card.priority >= 0 && card.priority <= 2, "无效的优先级");
    for (auto field : {&card.title, &card.tag, &card.owner}) {
        require(field->size() <= 512 && field->find_first_of("\r\n") == string::npos,
                "标题、标签和负责人需为单行，最多 512 字节");
    }
    for (auto field : {&card.title, &card.tag, &card.owner, &card.notes})
        require(field->find('\0') == string::npos, "任务中包含无效字符");
    require(card.notes.size() <= 65536, "单条任务说明超过 64 KiB");
}
bool matches(const Card& card, int stage, Filter filter, const string& date, const string& query) {
    if (filter == Filter::High && card.priority != 2) return false;
    if (filter == Filter::Today && card.due != date) return false;
    if (filter == Filter::Late && (stage == done || card.due.empty() || card.due >= date)) return false;
    if (query.empty()) return true;
    auto text = to_hstring(card.title + "\n" + card.owner + "\n" + card.tag + "\n" + card.notes);
    auto term = to_hstring(query);
    return FindNLSStringEx(LOCALE_NAME_INVARIANT, FIND_FROMSTART | NORM_IGNORECASE, text.c_str(), -1,
                           term.c_str(), -1, nullptr, nullptr, nullptr, 0) >= 0;
}
void moveCard(Board& board, int from, int index, int to, int position) {
    auto& src = board.at(from);
    auto& dst = board.at(to);
    require(position >= 0 && position <= int(dst.size()), "无效的插入位置");
    auto item = std::move(src.at(index));
    src.erase(src.begin() + index);
    if (from == to && index < position) --position;
    dst.insert(dst.begin() + position, std::move(item));
}
string encode(const Board& board) {
    JsonObject root;
    root.SetNamedValue(L"format", JsonValue::CreateStringValue(L"ink-kanban/1"));
    JsonArray columns;
    for (const auto& list : board) {
        JsonArray cards;
        for (const auto& card : list) {
            validate(card);
            JsonObject item;
            auto field = [&](const wchar_t* key, const string& value) {
                item.SetNamedValue(key, JsonValue::CreateStringValue(to_hstring(value)));
            };
            field(L"title", card.title);
            field(L"notes", card.notes);
            field(L"owner", card.owner);
            field(L"tag", card.tag);
            field(L"due", card.due);
            item.SetNamedValue(L"priority", JsonValue::CreateNumberValue(card.priority));
            item.SetNamedValue(L"archived", JsonValue::CreateBooleanValue(card.archived));
            cards.Append(item);
        }
        columns.Append(cards);
    }
    root.SetNamedValue(L"columns", columns);
    auto text = to_string(root.Stringify());
    require(text.size() <= 8 * 1024 * 1024, "看板超过 8 MiB，请拆分到新看板");
    return text;
}
Board decode(const string& json) {
    Board board;
    try {
        auto root = JsonObject::Parse(to_hstring(json));
        require(root.GetNamedString(L"format") == L"ink-kanban/1", "看板文件版本不受支持");
        auto columns = root.GetNamedArray(L"columns");
        require(columns.Size() == stages, "看板列数不正确");
        for (int i = 0; i < stages; ++i) {
            for (auto value : columns.GetArrayAt(i)) {
                auto item = value.GetObject();
                auto field = [&](const wchar_t* key) { return to_string(item.GetNamedString(key)); };
                auto priority = item.GetNamedNumber(L"priority");
                require(priority == 0 || priority == 1 || priority == 2, "优先级无效");
                Card card{field(L"title"),
                          field(L"notes"),
                          field(L"owner"),
                          field(L"tag"),
                          field(L"due"),
                          int(priority),
                          item.GetNamedBoolean(L"archived")};
                validate(card);
                board[i].push_back(std::move(card));
            }
        }
    } catch (const winrt::hresult_error&) {
        throw std::runtime_error("无法读取看板，请检查文件格式");
    }
    return board;
}
} // namespace studio::tasks
