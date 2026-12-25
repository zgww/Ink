#include "KanbanModel.h"
#include <shlobj.h>

namespace studio {
namespace {
using namespace tasks;
constexpr int violet = 0xff6047c7;
constexpr int stageColors[] = {0xff63748e, 0xff316ad4, 0xffb36b10, green};
constexpr int priorityColors[] = {green, 0xff96550b, red};
constexpr int priorityBg[] = {0xffdff5eb, 0xfffff1d8, 0xffffe7e7};
constexpr const char* names[] = {"待办", "进行中", "待验收", "已完成"};
constexpr const char* priorities[] = {"低", "中", "高"};
constexpr const char* filters[] = {"全部", "高优先级", "今日到期", "已逾期"};
constexpr float cardsTop = 198, step = 135;
struct Position {
    int stage = -1, index = -1;
    bool operator==(const Position&) const = default;
};
struct History {
    std::deque<string> records;
    void push(const string& state) {
        records.push_back(state);
        size_t bytes = 0;
        for (auto& s : records)
            bytes += s.size();
        while (records.size() > 40 || bytes > 16 * 1024 * 1024) {
            bytes -= records.front().size();
            records.pop_front();
        }
    }
};
struct Kanban final : Workspace {
    Board lists;
    History past, future;
    string saved, today = localDate();
    bool existsOnDisk = false, archive = false, editing = false;
    Filter filter = Filter::All;
    std::array<vector<int>, stages> visibleCards;
    std::array<int, stages> scroll{};
    int count = 0, completed = 0, archived = 0, late = 0, shown = 0;
    Position source, drag;
    float downX = 0, downY = 0, mx = 0, my = 0;
    bool moving = false;
    int statusChoice = 0, priority = 1;
    EditText *search, *titleField, *owner, *tag, *due;
    TextArea* notes;
    std::array<EditText*, 5> fields;
    Ref<Timer> clock{this};

    Kanban() : Workspace("Ink Kanban", violet) {
        tool("＋ 新任务", [this] { edit({0, -1}); }, true);
        tool("新建看板", [this] { create(); });
        tool("打开", [this] { browse(); });
        tool("个人看板", [this] { start(); });
        tool("另存为", [this] { save(true); });
        tool("撤销", [this] { undo(false); });
        tool("重做", [this] { undo(true); });
        tool("归档区", [this] { switchArchive(); });
        search = input("搜索标题、负责人、标签或说明");
        search->onValueChanged = CLOSURE([this](EditText*) { refresh(true); });
        titleField = input("任务标题（必填）");
        owner = input("负责人");
        tag = input("标签，如 设计");
        due = input("YYYY-MM-DD", true);
        notes = input<TextArea>("补充任务说明、验收条件等…");
        fields = {titleField, owner, tag, due, notes};
        for (auto e : fields) {
            e->visible = false;
            e->onValueChanged = CLOSURE([this](EditText*) { changed(); });
        }
    }
    void onMounted() override {
        clock = mkTimerInterval(CLOSURE([this] {
                                    auto date = localDate();
                                    if (date != today) {
                                        today = date;
                                        refresh(false);
                                    }
                                }),
                                30000);
    }
    void cleanup() override {
        if (clock) clock->cancel();
    }
    void ready() const { require(!editing, "请先保存或取消当前任务编辑"); }
    void active() const { require(!file.empty(), "请先打开或新建看板"); }
    void start() override {
        ready();
        PWSTR dir{};
        winrt::check_hresult(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &dir));
        Path p = Path(dir) / L"Ink" / L"Kanban" / L"个人看板.inkkanban";
        CoTaskMemFree(dir);
        if (fs::exists(p))
            open(p);
        else
            reset(p, {}, "", false);
    }
    void reset(Path p, Board next, string text, bool exists) {
        file = std::move(p);
        lists = std::move(next);
        existsOnDisk = exists;
        saved = std::move(text);
        past = {};
        future = {};
        dirty = false;
        archive = false;
        clearFilters();
        notice("单击卡片编辑    ·    拖动调整顺序或状态    ·    Ctrl+N 新任务    ·    Ctrl+F 搜索");
    }
    void open(const Path& p) override {
        ready();
        auto text = read(p);
        auto next = decode(text);
        reset(p, std::move(next), std::move(text), true);
    }
    void browse() override {
        ready();
        auto p = choose(L"inkkanban");
        if (!p.empty()) open(p);
    }
    void create() {
        ready();
        auto p = choose(L"inkkanban", true);
        if (p.empty()) return;
        require(!fs::exists(p), "请给新看板指定一个未使用的文件名");
        auto text = encode({});
        write(p, text);
        reset(p, {}, text, true);
    }
    // Keep the current model and draft intact until the replacement succeeds.
    void persist(const string& text, const Path& destination) {
        if (destination == file) {
            bool exists = fs::exists(file);
            require(exists == existsOnDisk && (!exists || read(file) == saved),
                    "看板文件已在其他窗口变更，请另存为或重新打开");
            if (!exists) fs::create_directories(file.parent_path());
        }
        write(destination, text);
        file = destination;
        existsOnDisk = true;
        saved = text;
    }
    void commit(Board next, const Path& destination) {
        auto before = existsOnDisk ? saved : encode(lists);
        auto text = encode(next);
        bool different = lists != next;
        persist(text, destination);
        if (different) {
            past.push(before);
            future = {};
        }
        lists = std::move(next);
        refresh(false);
        notice("已自动保存    ·    Ctrl+Z 撤销    ·    Ctrl+Y 重做");
    }
    void undo(bool redo) {
        ready();
        auto& src = redo ? future : past;
        if (src.records.empty()) {
            notice(redo ? "没有可重做的更改" : "没有可撤销的更改");
            return;
        }
        auto before = saved;
        auto& text = src.records.back();
        auto next = decode(text);
        persist(text, file);
        (redo ? past : future).push(before);
        src.records.pop_back();
        lists = std::move(next);
        refresh(false);
        notice(redo ? "已重做并保存" : "已撤销并保存");
    }
    void clearFilters() {
        filter = Filter::All;
        set(search, "");
        refresh(true);
    }
    void switchArchive() {
        ready();
        active();
        archive = !archive;
        clearFilters();
        notice(archive ? "归档区    ·    单击卡片可以恢复任务" : "已返回任务看板");
    }
    int rows() const { return std::max(1, int((H - cardsTop - 8) / step)); }
    void scrollBy(int stage, int delta) {
        int last = std::max(0, int(visibleCards[stage].size()) - rows());
        scroll[stage] = std::clamp(scroll[stage] + delta, 0, last);
    }
    void refresh(bool resetScroll) {
        endDrag();
        count = completed = late = archived = shown = 0;
        for (int s = 0; s < stages; ++s) {
            auto& ids = visibleCards[s];
            ids.clear();
            for (int i = 0; i < int(lists[s].size()); ++i) {
                auto& task = lists[s][i];
                if (task.archived)
                    ++archived;
                else {
                    ++count;
                    if (s == done)
                        ++completed;
                    else if (!task.due.empty() && task.due < today)
                        ++late;
                }
                if (task.archived == archive && matches(task, s, filter, today, search->value)) {
                    ids.push_back(i);
                    ++shown;
                }
            }
            if (resetScroll) scroll[s] = 0;
        }
        invalidDraw();
    }
    Card draft() const {
        return {titleField->value, notes->value, owner->value, tag->value, due->value, priority, archive};
    }
    void changed() {
        if (!editing) return;
        dirty =
            source.index < 0 || source.stage != statusChoice || draft() != lists[source.stage][source.index];
        updateTitle();
        invalidDraw();
    }
    void edit(Position pos) {
        ready();
        active();
        endDrag();
        require(!archive || pos.index >= 0, "请先返回任务看板再添加任务");
        source = pos;
        statusChoice = pos.stage;
        Card task = pos.index < 0 ? Card{} : lists[pos.stage][pos.index];
        priority = task.priority;
        insFocus()->blur();
        search->visible = false;
        for (auto e : fields)
            e->visible = true;
        set(owner, task.owner);
        set(tag, task.tag);
        set(due, task.due);
        set(notes, task.notes);
        notes->revealSelection();
        set(titleField, task.title, true);
        editing = true;
        dirty = false;
        invalidLayout();
        notice("Ctrl+Enter 保存    ·    Tab 切换输入框    ·    Esc 取消");
    }
    void closeEditor() {
        insFocus()->blur();
        editing = false;
        dirty = false;
        search->visible = true;
        for (auto e : fields)
            e->visible = false;
        invalidLayout();
        updateTitle();
    }
    void cancel() {
        if (!dirty || discard()) {
            closeEditor();
            notice("已取消编辑");
        }
    }
    void save(bool as) override {
        active();
        if (editing) validate(draft());
        Path p = as ? choose(L"inkkanban", true) : file;
        if (p.empty()) return;
        if (!editing) {
            persist(encode(lists), p);
            notice("看板已保存");
            return;
        }
        apply(p, false);
    }
    void apply(const Path& p, bool toggle) {
        auto task = draft();
        validate(task);
        if (toggle) task.archived = !archive;
        Board next = lists;
        if (source.index < 0)
            next[statusChoice].insert(next[statusChoice].begin(), task);
        else if (statusChoice == source.stage)
            next[source.stage][source.index] = task;
        else {
            next[source.stage].erase(next[source.stage].begin() + source.index);
            next[statusChoice].insert(next[statusChoice].begin(), task);
        }
        commit(std::move(next), p);
        closeEditor();
        if (source.index < 0 || source.stage != statusChoice) scroll[statusChoice] = 0;
        if (toggle)
            notice(archive ? "任务已恢复到看板" : "任务已移到归档区");
        else if (!matches(task, statusChoice, filter, today, search->value))
            notice("已保存，任务不符合当前筛选条件");
    }
    void remove() {
        if (source.index < 0) return;
        if (MessageBoxW(hwnd(), L"删除这张任务卡？可在本次会话中撤销。", L"Ink Kanban",
                        MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) != IDYES)
            return;
        Board next = lists;
        next[source.stage].erase(next[source.stage].begin() + source.index);
        commit(std::move(next), file);
        closeEditor();
        notice("已删除任务    ·    Ctrl+Z 撤销");
    }
    float left() const { return (W - 620) / 2; }
    float base() const { return top + std::max(4.f, (H - top - 444) / 2); }
    float pitch() const { return (W - 20) / stages; }
    float lane(int s) const { return 16 + s * pitch(); }
    void arrange() override {
        place(search, W - 301, 77, 284, 37);
        float x = left() + 26, y = base();
        place(titleField, x, y + 67, 568, 37);
        place(owner, x, y + 133, 171, 36);
        place(tag, x + 180, y + 133, 167, 36);
        place(due, x + 356, y + 133, 212, 36);
        place(notes, x, y + 288, 568, 88);
    }
    void pill(Canvas* c, float x, float y, float w, const string& text, int bg, int color) {
        box(c, x, y, w, 30, bg, 6);
        label(c, x + 10, y + 15, text, color, 14, w - 15);
    }
    void drawEditor(Canvas* c) {
        box(c, 0, top, W, H - top, 0x70162743);
        float x = left(), y = base();
        box(c, x + 3, y + 5, 620, 444, 0x20162942, 13);
        box(c, x, y, 620, 444, paper, 13);
        label(c, x + 26, y + 26,
              source.index < 0 ? "新建任务"
              : archive        ? "已归档任务"
                               : "编辑任务",
              ink, 20);
        label(c, x + 26, y + 55, "标题 *", muted, 13);
        label(c, x + 26, y + 121, "负责人", muted, 13);
        label(c, x + 206, y + 121, "标签", muted, 13);
        label(c, x + 382, y + 121, "截止日期", muted, 13);
        label(c, x + 499, y + 121, "今天", violet, 13);
        label(c, x + 555, y + 121, "清空", muted, 13);
        label(c, x + 26, y + 195, "状态", muted, 14);
        label(c, x + 26, y + 236, "优先级", muted, 14);
        for (int i = 0; i < stages; ++i)
            pill(c, x + 108 + 123 * i, y + 180, 117, names[i], statusChoice == i ? stageColors[i] : fog,
                 statusChoice == i ? paper : ink);
        for (int i = 0; i < 3; ++i)
            pill(c, x + 108 + 123 * i, y + 221, 117, string(priorities[i]) + "优先级",
                 priority == i ? priorityColors[i] : fog, priority == i ? paper : ink);
        label(c, x + 26, y + 275, "任务说明", muted, 13);
        if (source.index >= 0) {
            pill(c, x + 26, y + 394, 64, "删除", 0xffffeded, red);
            pill(c, x + 99, y + 394, 100, archive ? "恢复任务" : "归档任务", fog, ink);
        }
        pill(c, x + 396, y + 394, 78, "取消", fog, muted);
        pill(c, x + 482, y + 394, 112, "保存任务", violet, paper);
    }
    void editorClick(float x, float y) {
        x -= left();
        y -= base();
        if (x >= 108 && y >= 180 && y < 210 && x < 594) {
            statusChoice = int((x - 108) / 123);
            changed();
        } else if (x >= 108 && y >= 221 && y < 251 && x < 471) {
            priority = int((x - 108) / 123);
            changed();
        } else if (y >= 109 && y < 133 && x >= 496 && x < 595) {
            set(due, x < 546 ? today : "");
            changed();
        } else if (y >= 394 && y < 424) {
            if (x >= 482 && x < 594)
                save(false);
            else if (x >= 396 && x < 474)
                cancel();
            else if (source.index >= 0 && x >= 99 && x < 199)
                apply(file, true);
            else if (source.index >= 0 && x >= 26 && x < 90)
                remove();
        }
    }
    void drawCard(Canvas* c, const Card& task, float x, float y, int s, bool floating = false) {
        float w = pitch() - 32;
        box(c, x + 1, y + 3, w, 124, 0x1820345c, 9);
        box(c, x, y, w, 124, floating ? sky : paper, 9);
        int p = task.priority;
        box(c, x + 13, y + 12, 49, 22, priorityBg[p], 5);
        label(c, x + 19, y + 23, string(priorities[p]) + "优先", priorityColors[p], 12);
        if (!task.tag.empty()) label(c, x + 73, y + 23, "# " + task.tag, violet, 13, w - 87);
        label(c, x + 13, y + 51, task.title, ink, 16, w - 25);
        auto preview = task.notes.substr(0, task.notes.find_first_of("\r\n"));
        label(c, x + 13, y + 74, preview, muted, 13, w - 25);
        line(c, x + 12, y + 89, x + w - 12, y + 89, edge);
        label(c, x + 13, y + 106, task.owner.empty() ? "未分配" : task.owner,
              task.owner.empty() ? muted : ink, 13, w - 135);
        bool overdue = s != done && !task.due.empty() && task.due < today;
        string deadline = task.due.empty() ? "无截止日期" : task.due == today ? "今天到期" : task.due;
        label(c, x + w - 112, y + 106, overdue ? "逾期 " + task.due : deadline, overdue ? red : muted, 12,
              107);
    }
    int columnAt(float x) const { return x < 16 || x >= W - 16 ? -1 : int((x - 16) / pitch()); }
    int slot(int s, float y) const {
        return std::clamp(scroll[s] + int(std::floor((y - cardsTop + step / 2) / step)), 0,
                          int(visibleCards[s].size()));
    }
    void paint(Canvas* c) override {
        label(c, 18, 95, archive ? "任务归档" : file.empty() ? "任务看板" : utf(file.stem()), ink, 21, 204);
        for (int i = 0; i < 4; ++i)
            pill(c, 233 + i * 86, 80, 80, filters[i], int(filter) == i ? violet : paper,
                 int(filter) == i ? paper : muted);
        if (!editing && !search->value.empty()) label(c, W - 346, 96, "清空", violet, 14);
        label(c, 19, 131, format("已完成 {} / {}", completed, count), green, 13);
        box(c, 145, 127, 170, 8, edge, 4);
        if (count) box(c, 145, 127, 170.f * completed / count, 8, green, 4);
        label(c, 339, 131, format("逾期 {}", late), late ? red : muted, 13);
        label(c, 438, 131, format("归档 {}", archived), muted, 13);
        if (archive)
            pill(c, W - 150, 117, 132, "← 返回看板", sky, violet);
        else
            label(c, W - 190, 131, "拖动卡片排序或切换状态", muted, 13);
        for (int s = 0; s < stages; ++s) {
            float x = lane(s), w = pitch() - 12;
            auto& ids = visibleCards[s];
            int total = int(ids.size());
            scrollBy(s, 0);
            bool target = moving && columnAt(mx) == s && my >= 155 && my < H;
            box(c, x, 155, w, H - 166, target ? 0xffe1dcff : 0xffe8edf5, 10);
            box(c, x + 12, 171, 10, 10, stageColors[s], 5);
            label(c, x + 32, 176, names[s], ink, 16);
            label(c, x + 112, 176, std::to_string(total), muted, 14);
            if (!archive) label(c, x + w - 35, 176, "＋", stageColors[s], 21);
            c->save();
            c->intersectScissor(x, cardsTop - 2, w, H - cardsTop - 12);
            for (int row = scroll[s]; row < total && row < scroll[s] + rows() + 1; ++row) {
                float y = cardsTop + (row - scroll[s]) * step;
                if (moving && drag == Position{s, ids[row]})
                    box(c, x + 10, y, w - 20, 124, 0xffd2daeb, 9);
                else
                    drawCard(c, lists[s][ids[row]], x + 10, y, s);
            }
            if (!total)
                label(c, x + 24, cardsTop + 44,
                      archive                                           ? "暂无归档任务"
                      : filter != Filter::All || !search->value.empty() ? "没有匹配的任务"
                                                                        : "＋ 添加任务",
                      muted, 14, w - 38);
            if (target) {
                float y = cardsTop - 2 + (slot(s, my) - scroll[s]) * step;
                box(c, x + 8, std::min(y, H - 17), w - 16, 4, violet, 2);
            }
            if (total > rows()) {
                float track = H - cardsTop - 19, thumb = std::max(18.f, track * rows() / total);
                box(c, x + w - 6, cardsTop + (track - thumb) * scroll[s] / (total - rows()), 4, thumb,
                    0xffaebad0, 2);
            }
            c->restore();
        }
        if (moving) drawCard(c, lists[drag.stage][drag.index], mx - 72, my - 25, drag.stage, true);
        if (editing) drawEditor(c);
        info = format("显示 {} 张    ·    {}    ·    {}", shown, archive ? "归档区" : "看板", today);
    }
    void endDrag() override {
        moving = false;
        drag = {};
        invalidDraw();
    }
    void mouse(MouseEvent& e, float x, float y) override {
        if (editing) {
            if (e.isMouseDown && e.button == 0) editorClick(x, y);
            return;
        }
        int s = columnAt(x);
        if (auto wheel = dynamic_cast<WheelEvent*>(&e)) {
            if (s >= 0 && y >= 155 && wheel->deltaY) scrollBy(s, wheel->deltaY > 0 ? -1 : 1);
            return;
        }
        if (e.isMouseMove && drag.stage >= 0) {
            mx = x;
            my = y;
            if (!archive && std::hypot(mx - downX, my - downY) > 5) moving = true;
            return;
        }
        if (e.button != 0) return;
        if (e.isMouseUp && drag.stage >= 0) {
            auto pos = drag;
            bool moved = moving;
            endDrag();
            if (s < 0 || y < 155 || y >= H) return;
            if (!moved) {
                if (std::hypot(x - downX, y - downY) < 6) edit(pos);
                return;
            }
            if (archive) return;
            auto& ids = visibleCards[s];
            int rank = slot(s, y);
            // Dropping into either adjacent visible gap must not reorder hidden cards.
            if (s == pos.stage && ((rank < int(ids.size()) && ids[rank] == pos.index) ||
                                   (rank > 0 && ids[rank - 1] == pos.index)))
                return;
            int at = rank < int(ids.size()) ? ids[rank] : ids.empty() ? int(lists[s].size()) : ids.back() + 1;
            Board next = lists;
            moveCard(next, pos.stage, pos.index, s, at);
            commit(std::move(next), file);
            return;
        }
        if (!e.isMouseDown) return;
        if (x >= 233 && x < 577 && y >= 80 && y < 110) {
            filter = Filter(int((x - 233) / 86));
            refresh(true);
            return;
        }
        if (!search->value.empty() && y >= 77 && y < 114 && x >= W - 351 && x < W - 301) {
            set(search, "");
            refresh(true);
            return;
        }
        if (archive && y >= 117 && y < 147 && x >= W - 150) {
            switchArchive();
            return;
        }
        if (s < 0 || y < 155 || y >= H - 11) return;
        if (y < cardsTop) {
            if (!archive && x >= lane(s) + pitch() - 60) edit({s, -1});
            return;
        }
        if (visibleCards[s].empty() && y < cardsTop + 83 && !archive && filter == Filter::All &&
            search->value.empty()) {
            edit({s, -1});
            return;
        }
        int i = scroll[s] + int((y - cardsTop) / step);
        if (i >= int(visibleCards[s].size()) || std::fmod(y - cardsTop, step) >= 124 || x < lane(s) + 10 ||
            x > lane(s) + pitch() - 22)
            return;
        drag = {s, visibleCards[s][i]};
        downX = mx = x;
        downY = my = y;
    }
    bool key(int k, bool ctrl, bool shift) override {
        if (editing) {
            if (k == VK_ESCAPE)
                cancel();
            else if (k == VK_RETURN && (ctrl || !insFocus()->isFocus(notes)))
                save(false);
            else if (k == VK_TAB) {
                int i = 0;
                for (; i < int(fields.size()); ++i)
                    if (insFocus()->isFocus(fields[i])) break;
                if (i == int(fields.size()) && !shift) i = -1;
                insFocus()->focus(fields[(i + (shift ? 4 : 1)) % 5]);
            } else
                return false;
        } else if (ctrl && k == 'N')
            edit({0, -1});
        else if (ctrl && k == 'F')
            set(search, search->value, true);
        else if (k == VK_ESCAPE) {
            if (drag.stage >= 0)
                endDrag();
            else {
                insFocus()->blur();
                clearFilters();
            }
        } else if (ctrl && (k == 'Z' || k == 'Y') && !insFocus()->isFocus(search))
            undo(shift || k == 'Y');
        else
            return false;
        return true;
    }
};
} // namespace
Ref<Workspace> kanban() {
    return gc::make<Kanban>();
}
} // namespace studio
