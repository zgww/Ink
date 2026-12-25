#pragma once
#include "Data.h"
#include <charconv>

namespace studio {
inline int integer(const string& text, int low, int high, const string& error) {
    int value{};
    auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    require(ec == std::errc{} && end == text.data() + text.size() && value >= low && value <= high, error);
    return value;
}
inline bool containsText(const string& text, const string& query) {
    if (query.empty()) return true;
    auto a = to_hstring(text), b = to_hstring(query);
    return FindNLSStringEx(LOCALE_NAME_INVARIANT, FIND_FROMSTART | NORM_IGNORECASE, a.c_str(), -1, b.c_str(),
                           -1, nullptr, nullptr, nullptr, 0) >= 0;
}
inline void scrollBar(Canvas* c, float x, float y, float h, int count, int page, int first) {
    if (count <= page || h < 20) return;
    float len = std::max(16.f, h * page / count);
    box(c, x, y, 4, h, fog, 2);
    box(c, x, y + (h - len) * first / (count - page), 4, len, 0xffaab9d2, 2);
}
// Store document snapshots independently of view state, bounded by count and
// bytes.
struct Revisions {
    std::deque<string> back, forward;
    string current;
    static void push(std::deque<string>& stack, string state) {
        stack.push_back(std::move(state));
        size_t size = 0;
        for (auto& item : stack)
            size += item.size();
        while (stack.size() > 60 || (size > 16 * 1024 * 1024 && stack.size() > 1)) {
            size -= stack.front().size();
            stack.pop_front();
        }
    }
    void reset(string state) {
        current = std::move(state);
        back.clear();
        forward.clear();
    }
    void record(string state) {
        if (state == current) return;
        push(back, std::move(current));
        forward.clear();
        current = std::move(state);
    }
    bool undo(bool redo) {
        auto& stack = redo ? forward : back;
        if (stack.empty()) return false;
        push(redo ? back : forward, std::move(current));
        current = std::move(stack.back());
        stack.pop_back();
        return true;
    }
};
inline void saveDocument(Workspace& app, const Path& p, const string& data) {
    require(data.size() <= 8 * 1024 * 1024, "文档上限 8 MiB");
    write(p, data);
    app.file = p;
    app.dirty = false;
    app.notice("已保存  ·  " + nameOf(p));
}
} // namespace studio
