#include "Documents.h"
#include "KanbanModel.h"
#include "VectorArt.h"
#include <array>
#include <chrono>

namespace studio {
namespace {
using namespace std::chrono;
int dayNumber(const string& text) {
    const string err = "日期应为 YYYY-MM-DD（1900 至 9999 年）";
    require(text.size() == 10 && text[4] == '-' && text[7] == '-', err);
    auto date = year(integer(text.substr(0, 4), 1900, 9999, err)) / integer(text.substr(5, 2), 1, 12, err) /
                integer(text.substr(8), 1, 31, err);
    require(date.ok(), err);
    return int(sys_days(date).time_since_epoch().count());
}
year_month_day calendar(int d) {
    return year_month_day(sys_days(days(d)));
}
string dateText(int d) {
    auto date = calendar(d);
    return format("{:04}-{:02}-{:02}", int(date.year()), unsigned(date.month()), unsigned(date.day()));
}
const int earliest = dayNumber("1900-01-01"), latest = dayNumber("9999-12-31");
struct Job {
    string title, owner;
    int start, length, progress, after = 0;
};
using Plan = vector<Job>;
const Row header = {"Ink Gantt 1", "负责人", "开始日期", "工期", "完成率", "前置编号"};
Row fieldsOf(const Job& t) {
    return {t.title,
            t.owner,
            dateText(t.start),
            std::to_string(t.length),
            std::to_string(t.progress),
            std::to_string(t.after)};
}
Job parseJob(const Row& row, int index) {
    require(row.size() == 6 && row[0].find_first_not_of(" \t\r\n") != string::npos, "任务名称不能为空");
    for (auto& field : row)
        require(field.size() <= 1024 && field.find_first_of("\r\n") == string::npos,
                "任务字段需为单行且最多 1024 字节");
    Job t{row[0],
          row[1],
          dayNumber(row[2]),
          integer(row[3], 0, 3650, "工期为 0 到 3650 天，0 表示里程碑"),
          integer(row[4], 0, 100, "完成率为 0 到 100"),
          integer(row[5], 0, index, "前置任务只能引用上方行号，0 表示无依赖")};
    require(t.start + std::max(1, t.length) - 1 <= latest, "结束日期超出范围");
    return t;
}
Plan readPlan(const string& text) {
    auto table = parseCsv(text);
    require(!table.empty() && table[0] == header && table.size() <= 3001,
            "需要 Ink Gantt 文档，最多 3000 项");
    Plan plan;
    for (size_t i = 1; i < table.size(); ++i)
        plan.push_back(parseJob(table[i], int(i) - 1));
    return plan;
}
string pack(const Plan& plan) {
    Table table{header};
    for (auto& t : plan)
        table.push_back(fieldsOf(t));
    return csv(table);
}
struct Gantt final : Workspace {
    Plan plan;
    Revisions changes;
    std::array<EditText*, 6> fields;
    int now = dayNumber(tasks::localDate()), left = now - 6, selected = -1, first = 0, zoom = 0;
    bool pending = false, committed = false;
    enum Drag { None, Shift, Resize } drag = None;
    float down = 0;
    int start = 0, duration = 0;
    static constexpr float axis = 352, topRow = 168, rh = 44;
    static constexpr float offsets[] = {16, 274, 416, 565, 663, 760, 860};
    static constexpr const char* captions[] = {"任务名称",        "负责人", "开始日期",
                                               "天数 · 0 里程碑", "完成 %", "前置编号"};
    Gantt() : Workspace("Ink Gantt", 0xff2665bd) {
        tool("新项目", [this] {
            if (discard()) load({}, {});
        });
        tool("打开", [this] { browse(); });
        tool("保存", [this] { save(false); }, true);
        tool("＋ 任务", [this] { add(false); });
        tool("里程碑", [this] { add(true); });
        tool("删除", [this] { erase(); });
        tool("撤销", [this] { undo(false); });
        tool("重做", [this] { undo(true); });
        tool("今天", [this] { left = now - 2; });
        tool("导入看板", [this] {
            auto p = choose(L"inkkanban");
            if (!p.empty() && discard()) importBoard(read(p));
        });
        for (int i = 0; i < 6; ++i) {
            fields[i] = input(captions[i], i >= 2);
            fields[i]->onValueChanged = CLOSURE([this](EditText*) {
                dirty = pending = true;
                updateTitle();
            });
        }
        load({}, {{"需求梳理", "林然", now - 5, 4, 100},
                  {"界面原型", "叶青", now - 2, 5, 65},
                  {"核心开发", "陈川", now + 3, 8, 30, 2},
                  {"文档与示例", "林然", now + 5, 5, 40, 2},
                  {"集成测试", "徐辉", now + 11, 4, 0, 3},
                  {"版本发布", "孟夏", now + 15, 0, 0, 5}});
    }
    float unit() const { return zoom == 0 ? 30.f : zoom == 1 ? 12.f : 4.f; }
    int rows() const { return std::max(1, int((H - topRow - 100) / rh)); }
    void select(int i) {
        selected = i;
        pending = false;
        dirty = committed;
        insFocus()->blur();
        Row values = i < 0 ? Row(6) : fieldsOf(plan[i]);
        for (int j = 0; j < 6; ++j) {
            fields[j]->visible = i >= 0;
            set(fields[j], values[j]);
        }
        if (i >= 0) first = std::clamp(first, std::max(0, i - rows() + 1), i);
        invalidLayout();
    }
    void load(Path p, Plan value) {
        plan = std::move(value);
        file = std::move(p);
        first = 0;
        committed = false;
        changes.reset(pack(plan));
        left = plan.empty() ? now - 2
                            : std::min_element(
                                  plan.begin(), plan.end(),
                                  [](auto& a, auto& b) {
                                      return a.start < b.start;
                                  })->start -
                                  2;
        select(plan.empty() ? -1 : 0);
        notice("拖动任务条改期，拖右端改变工期    ·    Shift+滚轮平移    ·    "
               "红色连线表示前置任务冲突");
    }
    void importBoard(const string& text) {
        auto board = tasks::decode(text);
        Plan next;
        for (int i = 0; i < tasks::stages; ++i)
            for (auto& card : board[i])
                if (!card.archived) {
                    require(next.size() < 3000, "看板任务超过 3000 项");
                    next.push_back({card.title, card.owner, card.due.empty() ? now : dayNumber(card.due), 1,
                                    i == tasks::done ? 100 : 0});
                }
        load({}, std::move(next));
        committed = dirty = true;
        notice("已导入为新项目：按截止日期安排 1 天，未设日期的任务放在今天");
    }
    void open(const Path& p) override {
        auto text = read(p);
        if (!_wcsicmp(p.extension().c_str(), L".inkkanban"))
            importBoard(text);
        else
            load(p, readPlan(text));
    }
    void save(bool as) override {
        apply();
        auto p = as || file.empty() ? choose(L"inkgantt", true) : file;
        if (p.empty()) return;
        require(_wcsicmp(p.extension().c_str(), L".inkkanban") != 0, "请使用 .inkgantt 保存新项目");
        saveDocument(*this, p, pack(plan));
        committed = false;
    }
    void record(int index) {
        changes.record(pack(plan));
        committed = true;
        select(index);
        notice("已更新任务    ·    Ctrl+S 保存项目");
    }
    void apply() {
        if (!pending) return;
        Row row;
        for (auto f : fields)
            row.push_back(f->value);
        plan[selected] = parseJob(row, selected);
        record(selected);
    }
    void add(bool milestone) {
        apply();
        require(plan.size() < 3000, "最多 3000 项");
        int day = selected < 0 ? now : plan[selected].start + plan[selected].length;
        plan.push_back(
            {milestone ? "新里程碑" : "新任务", "", std::min(day, latest - 2), milestone ? 0 : 3, 0});
        record(int(plan.size()) - 1);
        reveal();
        set(fields[0], plan.back().title, true);
    }
    void erase() {
        if (selected < 0) return;
        apply();
        plan.erase(plan.begin() + selected);
        for (auto& t : plan) {
            if (t.after == selected + 1)
                t.after = 0;
            else if (t.after > selected + 1)
                --t.after;
        }
        record(std::min(selected, int(plan.size()) - 1));
    }
    void undo(bool redo) {
        if (pending) {
            select(selected);
            return;
        }
        if (!changes.undo(redo)) return;
        plan = readPlan(changes.current);
        committed = true;
        select(plan.empty() ? -1 : std::clamp(selected, 0, int(plan.size()) - 1));
    }
    void reveal() {
        if (selected >= 0) {
            int d = plan[selected].start;
            if (d < left || d >= left + (W - axis - 40) / unit()) left = d - 2;
        }
    }
    void arrange() override {
        for (int i = 0; i < 6; ++i)
            place(fields[i], offsets[i], H - 52, offsets[i + 1] - offsets[i] - 8, 36);
    }
    float xAt(int day) const { return axis + (day - left) * unit(); }
    void paint(Canvas* c) override {
        first = std::clamp(first, 0, std::max(0, int(plan.size()) - rows()));
        int total = 0, finished = 0;
        for (auto& t : plan) {
            total += t.progress;
            if (t.progress == 100) ++finished;
        }
        label(c, 18, 89, file.empty() ? "项目计划" : utf(file.stem()), ink, 20, 210);
        label(c, 240, 89,
              format("已完成 {} / {}    平均进度 {}%", finished, plan.size(),
                     total / std::max(1, int(plan.size()))),
              green, 14);
        for (int i = 0; i < 5; ++i) {
            float x = W - 314 + 60 * i;
            bool on = i == zoom + 1;
            box(c, x, 72, 54, 32, on ? blue : paper, 5);
            label(c, x + 18, 88,
                  i == 0   ? "←"
                  : i == 1 ? "日"
                  : i == 2 ? "周"
                  : i == 3 ? "月"
                           : "→",
                  on ? paper : ink);
        }
        float bottom = topRow + rows() * rh;
        box(c, 14, 115, W - 28, bottom - 115, paper, 6);
        box(c, 14, 115, W - 28, 53, 0xffe9eff8, 5);
        label(c, 25, 142, "#", muted);
        label(c, 61, 142, "任务", muted);
        label(c, 210, 142, "负责人", muted);
        label(c, 292, 142, "进度", muted);
        c->save();
        c->intersectScissor(axis, 115, W - axis - 16, bottom - 115);
        for (int d = left; xAt(d) < W - 12; ++d) {
            float x = xAt(d);
            auto date = calendar(d);
            unsigned day = unsigned(date.day());
            int wd = weekday(sys_days(days(d))).iso_encoding();
            if (!zoom && wd > 5) box(c, x, topRow, unit(), bottom - topRow, 0xfff1f5fa);
            if (!zoom || (zoom == 1 && wd == 1) || (zoom == 2 && day == 1)) {
                line(c, x, 142, x, bottom, edge);
                label(c, x + 5, 154,
                      !zoom       ? std::to_string(day)
                      : zoom == 1 ? dateText(d).substr(5)
                                  : format("{} 月", unsigned(date.month())),
                      muted, 12);
            }
            if (d == left || (day == 1 && x > axis + 96))
                label(c, x + 5, 129, dateText(d).substr(0, 7), ink, 13);
        }
        for (int i = first; i < int(plan.size()) && i < first + rows(); ++i) {
            auto& t = plan[i];
            float y = topRow + (i - first) * rh + 22;
            if (i == selected) box(c, axis, y - 22, W - axis, 44, 0x55245eda);
            line(c, axis, y + 22, W - 14, y + 22, edge);
            if (t.after) {
                auto& prev = plan[t.after - 1];
                float a = xAt(prev.start + prev.length), b = xAt(t.start);
                float py = y - (i - t.after + 1) * rh;
                int color = a > b ? red : muted;
                line(c, a, py, a, py + 18, color);
                line(c, a, py + 18, b - 5, py + 18, color);
                line(c, b - 5, py + 18, b - 5, y, color);
                line(c, b - 5, y, b, y, color);
            }
        }
        for (int i = first; i < int(plan.size()) && i < first + rows(); ++i) {
            auto& t = plan[i];
            float y = topRow + (i - first) * rh + 22, x = xAt(t.start), w = t.length * unit();
            int color = t.progress == 100 ? green : hues[i % 8];
            if (!t.length) {
                VectorArt art(c, W, H);
                art.path({{x, y - 10}, {x + 10, y}, {x, y + 10}, {x - 10, y}}, color);
            } else {
                box(c, x, y - 11, w, 22, int(0x48000000 | (color & 0xffffff)), 4);
                box(c, x, y - 11, w * t.progress / 100.f, 22, color, 4);
                box(c, x + w - 3, y - 9, 3, 18, color, 1);
            }
            label(c, x + w + 13, y, t.title, ink, 12, 140);
        }
        float tx = xAt(now) + unit() / 2;
        line(c, tx, 142, tx, bottom, red, 1.5f);
        c->restore();
        for (int i = first; i < int(plan.size()) && i < first + rows(); ++i) {
            auto& t = plan[i];
            float y = topRow + (i - first) * rh + 22;
            if (i == selected) box(c, 14, y - 22, axis - 14, 44, sky);
            label(c, 23, y, std::to_string(i + 1), muted, 12, 36);
            label(c, 61, y, t.title, ink, 14, 142);
            label(c, 210, y, t.owner, muted, 13, 72);
            label(c, 292, y, format("{}%", t.progress), green, 13);
            line(c, 14, y + 22, axis, y + 22, edge);
        }
        scrollBar(c, W - 16, topRow, bottom - topRow, int(plan.size()), rows(), first);
        if (selected >= 0) {
            for (int i = 0; i < 6; ++i)
                label(c, offsets[i], H - 68, captions[i], muted, 12);
            box(c, 860, H - 52, 92, 36, blue, 5);
            label(c, 877, H - 34, "应用修改", paper);
            auto& t = plan[selected];
            info = dateText(t.start) + "  →  " + dateText(t.start + std::max(1, t.length) - 1);
        } else {
            label(c, 34, 202, "点击「＋ 任务」开始排期", muted, 16);
            info = "空项目";
        }
    }
    void pan(int delta) { left = std::clamp(left + delta, earliest - 31, latest); }
    void endDrag() override {
        if (drag != None) {
            plan[selected].start = start;
            plan[selected].length = duration;
            drag = None;
            invalidDraw();
        }
    }
    void mouse(MouseEvent& e, float x, float y) override {
        if (drag != None) {
            if (e.isMouseMove || e.isMouseUp) {
                auto& t = plan[selected];
                int delta = int(std::round((x - down) / unit()));
                if (drag == Shift)
                    t.start = std::clamp(start + delta, earliest, latest - std::max(1, duration) + 1);
                else
                    t.length = std::clamp(duration + delta, 1, std::min(3650, latest - start + 1));
                if (e.isMouseUp) {
                    drag = None;
                    if (t.start != start || t.length != duration) record(selected);
                }
            }
            return;
        }
        if (auto w = dynamic_cast<WheelEvent*>(&e)) {
            int delta = w->deltaY > 0 ? -1 : 1;
            if (w->shift)
                pan(delta * 7);
            else
                first = std::clamp(first + delta * 3, 0, std::max(0, int(plan.size()) - rows()));
            return;
        }
        if (!e.isMouseDown || e.button != 0) return;
        if (y >= 72 && y < 104 && x >= W - 314 && x < W - 14) {
            int i = int((x - W + 314) / 60);
            if (i == 0 || i == 4)
                pan((i == 0 ? -1 : 1) * int((W - axis - 45) / unit()));
            else
                zoom = i - 1;
            return;
        }
        if (y >= H - 52 && x >= 860 && x <= 952) {
            apply();
            return;
        }
        if (y < topRow || y >= topRow + rows() * rh) return;
        int i = first + int((y - topRow) / rh);
        if (i >= int(plan.size())) return;
        apply();
        select(i);
        auto& t = plan[i];
        if (x < axis) {
            reveal();
            return;
        }
        float a = xAt(t.start), b = xAt(t.start + t.length);
        if (x < a - (t.length ? 0 : 11) || x > b + (t.length ? 3 : 11)) return;
        down = x;
        start = t.start;
        duration = t.length;
        drag = t.length && x >= b - std::min(8.f, (b - a) / 2) ? Resize : Shift;
    }
    bool key(int k, bool ctrl, bool shift) override {
        if (drag != None) {
            if (k == VK_ESCAPE) endDrag();
            return true;
        }
        if (ctrl && k == 'N')
            add(false);
        else if (ctrl && (k == 'Z' || k == 'Y'))
            undo(shift || k == 'Y');
        else if (k == VK_RETURN)
            apply();
        else if (k == VK_ESCAPE)
            select(selected);
        else if (k == VK_TAB && selected >= 0) {
            int j = 0;
            for (int i = 0; i < 6; ++i)
                if (insFocus()->isFocus(fields[i])) j = (i + (shift ? 5 : 1)) % 6;
            insFocus()->focus(fields[j]);
        } else if (insFocus()->getFocusNode())
            return false;
        else if (k == VK_DELETE)
            erase();
        else if (k == VK_LEFT || k == VK_RIGHT)
            pan(k == VK_LEFT ? -7 : 7);
        else if ((k == VK_UP || k == VK_DOWN) && !plan.empty()) {
            apply();
            select(std::clamp(selected + (k == VK_UP ? -1 : 1), 0, int(plan.size()) - 1));
            reveal();
        } else
            return false;
        return true;
    }
};
} // namespace
Ref<Workspace> gantt() {
    return gc::make<Gantt>();
}
} // namespace studio
