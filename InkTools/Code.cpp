#include "Workspace.h"
#include "Naga/Utf8Util.h"
#include "View/CodeEditor.h"

namespace studio {
namespace {
const auto& words = CodeEditor::keywords();
struct State {
    string text;
    int pos = 0;
};
struct Tab {
    Path path;
    string saved;
    State now;
    std::deque<State> back, forward;
    bool changed() const { return saved != now.text; }
};
struct Code : Workspace {
    TextArea* editor;
    EditText* search;
    vector<Tab> docs{Tab{}};
    int index = 0, first = 0;
    Code() : Workspace("Ink Code") {
        editor = sourceInput(*this);
        search = input("查找  ·  Enter 定位");
        editor->onValueChanged = CLOSURE([this](EditText*) {
            auto& d = docs[index];
            push(d.back, d.now);
            d.forward.clear();
            d.now = {editor->value, editor->selection.end};
            refresh();
        });
        tool("新建", [this] { add({}); });
        tool("打开", [this] { browse(); });
        tool("保存", [this] { save(false); }, true);
        tool("另存为", [this] { save(true); });
        tool("撤销", [this] { undo(false); });
        tool("重做", [this] { undo(true); });
        tool("下一个", [this] { find(); });
        tool("关闭页", [this] { closeTab(); });
        notice("Ctrl+F 查找    ·    Tab 缩进    ·    Ctrl+空格 补全关键词    ·    Ctrl+Tab 切换");
    }
    void onMounted() override { insFocus()->focus(editor); }
    void push(std::deque<State>& stack, const State& state) {
        stack.push_back(state);
        size_t bytes = 0;
        for (auto& s : stack)
            bytes += s.text.size();
        while (stack.size() > 100 || (bytes > 8 * 1024 * 1024 && stack.size() > 1)) {
            bytes -= stack.front().text.size();
            stack.pop_front();
        }
    }
    void refresh() {
        file = docs[index].path;
        dirty = std::any_of(docs.begin(), docs.end(), [](auto& d) { return d.changed(); });
        updateTitle();
        invalidDraw();
    }
    void load(int i) {
        index = i;
        auto& s = docs[index].now;
        set(editor, s.text);
        editor->selection.set_collapse_pos(s.pos);
        editor->revealSelection();
        insFocus()->focus(editor);
        first = std::max(0, index - std::max(1, int((W - 275) / 160)) + 1);
        refresh();
    }
    void switchTo(int i) {
        docs[index].now.pos = editor->selection.end;
        load(i);
    }
    void add(Tab d) {
        docs.push_back(std::move(d));
        switchTo(int(docs.size()) - 1);
    }
    void closeTab() {
        if (docs[index].changed() && !discard()) return;
        docs.erase(docs.begin() + index);
        if (docs.empty()) docs.emplace_back();
        load(std::min(index, int(docs.size()) - 1));
    }
    void browse() override {
        auto p = choose();
        if (!p.empty()) open(p);
    }
    void open(const Path& p) override {
        for (int i = 0; i < int(docs.size()); ++i)
            if (docs[i].path == p) {
                switchTo(i);
                return;
            }
        auto text = read(p, 2 * 1024 * 1024);
        Tab t{p, text, {text}};
        if (docs.size() == 1 && file.empty() && !dirty) {
            docs[0] = std::move(t);
            load(0);
        } else
            add(std::move(t));
        notice("已打开  ·  " + nameOf(p));
    }
    void save(bool as) override {
        auto p = file.empty() || as ? choose(L"", true) : file;
        if (p.empty()) return;
        auto& d = docs[index];
        for (auto& other : docs)
            require(&d == &other || other.path != p, "该文件已在另一个标签打开");
        if (p == file && fs::exists(p) && read(p) != d.saved)
            require(MessageBoxW(hwnd(), L"磁盘文件已被修改，仍要覆盖？", L"Ink Code",
                                MB_YESNO | MB_DEFBUTTON2) == IDYES,
                    "取消保存");
        write(p, editor->value);
        d.path = p;
        d.saved = editor->value;
        refresh();
        notice("已保存  ·  " + nameOf(p));
    }
    void undo(bool redo) {
        auto& d = docs[index];
        auto& from = redo ? d.forward : d.back;
        if (from.empty()) return;
        push(redo ? d.back : d.forward, d.now);
        d.now = std::move(from.back());
        from.pop_back();
        load(index);
    }
    void find() {
        if (search->value.empty()) {
            insFocus()->focus(search);
            return;
        }
        auto& text = editor->value;
        auto& sel = editor->selection;
        auto at = text.find(search->value, Utf8Util::substr(text, 0, sel.end).size());
        if (at == text.npos) at = text.find(search->value);
        require(at != text.npos, "没有匹配项");
        sel.set_collapse_pos(Utf8Util::length(text.substr(0, at)));
        sel.set_end(sel.start + Utf8Util::length(search->value));
        editor->revealSelection();
        insFocus()->focus(editor);
        notice("F3 查找下一处");
    }
    bool key(int k, bool ctrl, bool shift) override {
        if (ctrl && k == 'N')
            add({});
        else if (ctrl && k == 'W')
            closeTab();
        else if (ctrl && k == 'F')
            set(search, search->value, true);
        else if (k == VK_F3 || (k == VK_RETURN && insFocus()->isFocus(search)))
            find();
        else if (ctrl && k == VK_TAB)
            switchTo((index + 1) % docs.size());
        else if (ctrl && (k == 'Z' || k == 'Y'))
            undo(shift || k == 'Y');
        else if (insFocus()->isFocus(editor) && (k == VK_TAB || (ctrl && k == VK_SPACE) || k == VK_RETURN)) {
            auto& sel = editor->selection;
            auto before = Utf8Util::substr(editor->value, 0, sel.get_asc_range().start);
            string insert = "    ";
            if (k == VK_SPACE) {
                std::wstring prefix(to_hstring(before));
                size_t i = prefix.size();
                while (i && CodeEditor::identifier(prefix[i - 1]))
                    --i;
                prefix.erase(0, i);
                auto it = words.lower_bound(prefix);
                require(!prefix.empty() && it != words.end() && it->starts_with(prefix), "没有匹配的关键词");
                insert = to_string(it->substr(prefix.size()));
            } else if (k == VK_RETURN) {
                auto last = before.substr(before.rfind('\n') + 1);
                insert = (editor->value.find("\r\n") == string::npos ? "\n" : "\r\n") +
                         last.substr(0, last.find_first_not_of(" \t"));
                if (last.ends_with("{")) insert += "    ";
            }
            editor->set_value(sel.insert(insert.c_str()), true);
            editor->revealSelection();
        } else
            return false;
        return true;
    }
    void arrange() override {
        place(editor, 12, 111, W - 24, H - 122);
        place(search, W - 256, 67, 244, 36);
    }
    void paint(Canvas* c) override {
        for (int i = first; i < int(docs.size()) && (i - first + 1) * 160 <= W - 270; ++i) {
            float x = 12 + (i - first) * 160.f;
            auto& d = docs[i];
            box(c, x, 67, 155, 36, i == index ? paper : edge, 6);
            if (i == index) box(c, x, 102, 155, 2, blue);
            label(c, x + 10, 85,
                  string(d.changed() ? "●  " : "") +
                      (d.path.empty() ? format("未命名 {}", i + 1) : nameOf(d.path)),
                  i == index ? blue : muted, 14, 139);
        }
        auto s = Utf8Util::substr(editor->value, 0, editor->selection.end);
        info = format("行 {}   列 {}     UTF-8    ·    {} 页", 1 + std::count(s.begin(), s.end(), '\n'),
                      1 + Utf8Util::length(s.substr(s.rfind('\n') + 1)), docs.size());
    }
    void mouse(MouseEvent& e, float x, float y) override {
        if (y >= 111) return;
        if (auto w = dynamic_cast<WheelEvent*>(&e))
            first = std::clamp(first + (w->deltaY > 0 ? -1 : 1), 0, int(docs.size()) - 1);
        int i = first + int((x - 12) / 160);
        if (e.isMouseDown && x >= 12 && i < int(docs.size())) switchTo(i);
    }
};
} // namespace
TextArea* sourceInput(Workspace& owner) {
    auto editor = owner.input<CodeEditor>("输入代码，或按 Ctrl+O 打开文件", true);
    editor->font_size = 17;
    editor->padding.setAll(14);
    editor->padding.left = 65;
    return editor;
}
Ref<Workspace> code() {
    return gc::make<Code>();
}
} // namespace studio
