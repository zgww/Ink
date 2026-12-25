#include "Core/Clipboard.h"
#include "Documents.h"
#include "Naga/Utf8Util.h"

namespace studio {
namespace {
// Source spans preserve key order, repeated keys, escape sequences and
// arbitrary precision numbers.
struct Member {
    int parent, depth;
    string key;
    size_t start, memberStart, end = 0;
    int next = 0, children = 0;
    bool folded = false;
};
struct Parser {
    const string& s;
    vector<Member> tree;
    size_t pos = 0;
    char peek() const { return pos < s.size() ? s[pos] : '\0'; }
    bool take(char ch) {
        if (peek() != ch) return false;
        ++pos;
        return true;
    }
    void spaces() {
        while (take(' ') || take('\n') || take('\r') || take('\t')) {
        }
    }
    void check(bool ok, const char* why) const {
        if (ok) return;
        auto l = s.rfind('\n', pos ? pos - 1 : 0);
        size_t start = l == s.npos ? 0 : l + 1;
        throw std::runtime_error(format("第 {} 行，第 {} 列：{}",
                                        1 + std::count(s.begin(), s.begin() + pos, '\n'),
                                        1 + Utf8Util::length(s.substr(start, pos - start)), why));
    }
    void quoted() {
        check(take('"'), "需要双引号字符串");
        while (!take('"')) {
            check((unsigned char)peek() >= 32, "字符串未闭合或含控制字符");
            if (!take('\\')) {
                ++pos;
                continue;
            }
            if (take('u')) {
                for (int i = 0; i < 4; ++i) {
                    check(std::isxdigit((unsigned char)peek()), "需要四位十六进制转义");
                    ++pos;
                }
            } else {
                check(std::string_view("\"\\/bfnrt").find(peek()) != string::npos, "无效转义");
                ++pos;
            }
        }
    }
    void digits() {
        auto start = pos;
        while (peek() >= '0' && peek() <= '9')
            ++pos;
        check(start != pos, "需要数字");
    }
    void value(int parent, int depth, string key, size_t memberStart = 0) {
        spaces();
        check(depth <= 96 && tree.size() < 100000, "最多 96 层、10 万个节点");
        int id = int(tree.size());
        tree.push_back({parent, depth, std::move(key), pos, memberStart});
        bool obj = peek() == '{';
        if (take('{') || take('[')) {
            char close = obj ? '}' : ']';
            spaces();
            if (!take(close))
                for (;;) {
                    size_t member = pos;
                    string child;
                    if (obj) {
                        size_t at = pos;
                        quoted();
                        child = s.substr(at, pos - at);
                        spaces();
                        check(take(':'), "属性名后需要冒号");
                    } else
                        child = format("[{}]", tree[id].children);
                    ++tree[id].children;
                    value(id, depth + 1, std::move(child), member);
                    spaces();
                    if (take(close)) break;
                    check(take(','), "需要逗号或结束括号");
                    spaces();
                }
        } else if (peek() == '"')
            quoted();
        else if (peek() == 't' || peek() == 'f' || peek() == 'n') {
            string literal = peek() == 't' ? "true" : peek() == 'f' ? "false" : "null";
            check(s.compare(pos, literal.size(), literal) == 0, "需要 true、false 或 null");
            pos += literal.size();
        } else {
            take('-');
            if (!take('0')) digits();
            if (take('.')) digits();
            if (take('e') || take('E')) {
                if (!take('+')) take('-');
                digits();
            }
        }
        tree[id].end = pos;
        tree[id].next = int(tree.size());
    }
    vector<Member> parse() {
        if (s.starts_with("\xef\xbb\xbf")) pos = 3;
        value(-1, 0, "$");
        spaces();
        check(pos == s.size(), "根节点后存在多余内容");
        return std::move(tree);
    }
};
struct JsonEditor final : Workspace {
    TextArea* editor;
    EditText *search, *property, *literal;
    vector<Member> tree;
    vector<int> visibleNodes;
    Revisions versions;
    string saved;
    int first = 0, selected = 0;
    static constexpr float listTop = 148, rh = 31;
    JsonEditor() : Workspace("Ink JSON", green) {
        editor = sourceInput(*this);
        editor->font_size = 15;
        search = input("搜索键或值  ·  Enter 查找");
        property = input("新增键名");
        literal = input("JSON 值，例如 42 或 \"文本\"", true);
        editor->onValueChanged = CLOSURE([this](EditText*) {
            versions.record(editor->value);
            validate();
        });
        tool("新建", [this] {
            if (discard()) load({}, "{}");
        });
        tool("打开", [this] { browse(); });
        tool("保存", [this] { save(false); }, true);
        tool("格式化", [this] { rewrite(true); });
        tool("压缩", [this] { rewrite(false); });
        tool("校验", [this] { validate(); });
        tool("展开", [this] { fold(false); });
        tool("折叠", [this] { fold(true); });
        tool("复制路径", [this] {
            require(!tree.empty(), "请先修复 JSON");
            Clipboard_setText(path().c_str());
            notice("已复制 JSON 路径");
        });
        tool("撤销", [this] { undo(false); });
        tool("重做", [this] { undo(true); });
        load({}, R"({
  "name": "Ink Tools",
  "version": 1,
  "local": true,
  "projects": [
    { "title": "项目甘特图", "progress": 75 },
    { "title": "思维导图", "progress": 90 }
  ],
  "settings": { "theme": "light", "sync": null }
})");
    }
    float split() const { return std::floor(W * .54f); }
    int rows() const { return std::max(1, int((H - listTop - 110) / rh)); }
    void arrange() override {
        place(editor, 14, 108, split() - 22, H - 122);
        place(search, W - 292, 67, 278, 34);
        place(property, split() + 6, H - 98, 132, 36);
        place(literal, split() + 146, H - 98, W - split() - 160, 36);
    }
    void rebuild() {
        visibleNodes.clear();
        for (int i = 0; i < int(tree.size()); i = tree[i].folded ? tree[i].next : i + 1)
            visibleNodes.push_back(i);
        first = std::clamp(first, 0, std::max(0, int(visibleNodes.size()) - rows()));
    }
    void validate() {
        selected = first = 0;
        dirty = saved != editor->value;
        try {
            require(editor->value.size() <= 2 * 1024 * 1024, "JSON 上限 2 MiB");
            tree = Parser{editor->value}.parse();
            notice("JSON 有效    ·    单击节点选中源码，点击箭头折叠    ·    Ctrl+F "
                   "查找");
        } catch (const std::exception& e) {
            tree.clear();
            notice(e.what(), true);
        }
        rebuild();
        updateTitle();
        invalidDraw();
    }
    void load(Path p, string text) {
        file = std::move(p);
        saved = text;
        versions.reset(text);
        set(property, "");
        set(literal, "");
        set(editor, text);
        editor->revealSelection();
        validate();
    }
    void open(const Path& p) override { load(p, read(p, 2 * 1024 * 1024)); }
    void save(bool as) override {
        validate();
        if (tree.empty()) return;
        auto p = as || file.empty() ? choose(L"json", true) : file;
        if (p.empty()) return;
        if (p == file && fs::exists(p)) require(read(p) == saved, "磁盘文件已更改，请另存为");
        saveDocument(*this, p, editor->value);
        saved = editor->value;
    }
    void undo(bool redo) {
        if (versions.undo(redo)) {
            set(editor, versions.current);
            editor->revealSelection();
            validate();
        }
    }
    void fold(bool collapse) {
        for (auto& n : tree)
            n.folded = collapse && n.depth > 0 && n.children;
        selected = first = 0;
        rebuild();
    }
    string path() const {
        string out;
        for (int i = selected; i > 0; i = tree[i].parent) {
            auto& k = tree[i].key;
            out = (k[0] == '[' ? k : "[" + k + "]") + out;
        }
        return "$" + out;
    }
    void render(int id, bool pretty, string& out) const {
        auto& n = tree[id];
        auto& text = editor->value;
        if (!n.children) {
            if (text[n.start] == '{' || text[n.start] == '[') {
                out += text[n.start];
                out += text[n.end - 1];
            } else
                out.append(text, n.start, n.end - n.start);
            return;
        }
        out += text[n.start];
        for (int i = id + 1; i < n.next; i = tree[i].next) {
            if (i > id + 1) out += ',';
            if (pretty) {
                out += '\n';
                out.append((n.depth + 1) * 2, ' ');
            }
            if (text[n.start] == '{') {
                out += tree[i].key;
                out += pretty ? ": " : ":";
            }
            render(i, pretty, out);
            require(out.size() <= 2 * 1024 * 1024, "格式化结果超过 2 MiB");
        }
        if (pretty) {
            out += '\n';
            out.append(n.depth * 2, ' ');
        }
        out += text[n.end - 1];
    }
    void rewrite(bool pretty) {
        validate();
        if (tree.empty()) return;
        string out;
        if (editor->value.starts_with("\xef\xbb\xbf")) out = "\xef\xbb\xbf";
        render(0, pretty, out);
        require(out.size() <= 2 * 1024 * 1024, "结果超过 2 MiB");
        versions.record(out);
        set(editor, out);
        editor->revealSelection();
        validate();
    }
    void select(int i) {
        selected = i;
        auto& n = tree[i];
        auto& s = editor->value;
        editor->selection.set_collapse_pos(Utf8Util::length(s.substr(0, n.start)));
        editor->selection.set_end(Utf8Util::length(s.substr(0, n.end)));
        editor->revealSelection();
        notice("在左边输入可替换选中值    ·    " + path());
    }
    void find() {
        auto& q = search->value;
        if (q.empty()) {
            insFocus()->focus(search);
            return;
        }
        for (int j = 1; j <= int(tree.size()); ++j) {
            int i = (selected + j) % tree.size();
            auto& n = tree[i];
            if (!containsText(n.key, q) &&
                (n.children || !containsText(editor->value.substr(n.start, n.end - n.start), q)))
                continue;
            for (int p = n.parent; p >= 0; p = tree[p].parent)
                tree[p].folded = false;
            rebuild();
            select(i);
            first = std::max(
                0, int(std::find(visibleNodes.begin(), visibleNodes.end(), i) - visibleNodes.begin()) -
                       rows() / 2);
            return;
        }
        notice("未找到匹配的键或值", true);
    }
    void change(int action) {
        require(!tree.empty(), "请先修复 JSON");
        auto& n = tree[selected];
        auto text = editor->value;
        size_t begin = n.start, end = n.end;
        int focus = selected;
        string replacement;
        if (action == 2) {
            require(n.parent >= 0, "不能删除根节点");
            focus = n.parent;
            begin = n.memberStart;
            if (n.next < tree[focus].next)
                end = tree[n.next].memberStart;
            else if (tree[focus].children > 1)
                begin = text.rfind(',', begin - 1);
        } else {
            auto& raw = literal->value;
            require(!raw.starts_with("\xef\xbb\xbf"), "值不能含 BOM");
            Parser{raw}.parse();
            replacement = raw;
            if (action == 1) {
                char type = text[n.start];
                require(type == '{' || type == '[', "请先选中对象或数组");
                begin = end = n.end - 1;
                if (type == '{') {
                    string key = "\"";
                    for (unsigned char c : property->value) {
                        require(c >= 32, "键名不能含控制字符");
                        if (c == '\\' || c == '\"') key += '\\';
                        key += char(c);
                    }
                    key += '\"';
                    for (int i = selected + 1; i < n.next; i = tree[i].next)
                        require(tree[i].key != key, "该键已存在");
                    replacement = key + ": " + replacement;
                }
                if (n.children) replacement = ", " + replacement;
                focus = n.next;
            }
        }
        text.replace(begin, end - begin, replacement);
        require(text.size() <= 2 * 1024 * 1024, "结果超过 2 MiB");
        auto parsed = Parser{text}.parse();
        versions.record(text);
        set(editor, text);
        tree = std::move(parsed);
        dirty = text != saved;
        rebuild();
        select(focus);
        first = std::clamp(focus - rows() / 2, 0, std::max(0, int(tree.size()) - rows()));
        set(property, "");
        set(literal, "");
        insFocus()->blur();
        notice("已更新  ·  " + path() + "    Ctrl+Z 撤销");
    }
    void paint(Canvas* c) override {
        float x = split() + 6, w = W - x - 14;
        label(c, 18, 84, "JSON 源码", ink, 16);
        label(c, 134, 84, tree.empty() ? "格式错误" : format("有效    ·    {} 个节点", tree.size()),
              tree.empty() ? red : green);
        label(c, x + 4, 84, "结构树", ink, 16);
        box(c, x, 108, w, H - 218, paper, 6);
        box(c, x, 108, w, 36, sky, 5);
        label(c, x + 13, 126, tree.empty() ? "请根据下方提示修复源码" : path(), blue, 14, w - 22, true);
        int count = int(visibleNodes.size());
        first = std::clamp(first, 0, std::max(0, count - rows()));
        for (int r = 0; r < rows() && first + r < count; ++r) {
            int i = visibleNodes[first + r];
            auto& n = tree[i];
            float y = listTop + r * rh, dx = x + 12 + std::min(n.depth, 9) * 17;
            if (i == selected) box(c, x, y, w - 6, rh, 0xffe4f4ee, 4);
            if (n.children) label(c, dx, y + 15, n.folded ? "▶" : "▼", muted, 12);
            float col = x + w * .59f;
            label(c, dx + 19, y + 15, n.key, ink, 14, col - dx - 25, true);
            char type = editor->value[n.start];
            bool container = type == '{' || type == '[';
            string value = container ? format("{}  {}", type == '{' ? "Object" : "Array", n.children)
                                     : editor->value.substr(n.start, n.end - n.start);
            label(c, col, y + 15, value,
                  container     ? muted
                  : type == '"' ? green
                                : blue,
                  14, x + w - col - 16, true);
        }
        scrollBar(c, W - 21, listTop, H - listTop - 112, count, rows(), first);
        info = format("UTF-8    ·    {} 字节", editor->value.size());
        for (int j = 0; j < 3; ++j) {
            float dx = x + 108 * j;
            box(c, dx, H - 50, 100, 35, j ? paper : green, 5);
            label(c, dx + 16, H - 33,
                  j == 0   ? "替换选中值"
                  : j == 1 ? "添加子节点"
                           : "删除节点",
                  j == 0   ? paper
                  : j == 1 ? green
                           : red,
                  13);
        }
    }
    void mouse(MouseEvent& e, float x, float y) override {
        if (auto wheel = dynamic_cast<WheelEvent*>(&e)) {
            first = std::clamp(first + (wheel->deltaY > 0 ? -3 : 3), 0,
                               std::max(0, int(visibleNodes.size()) - rows()));
            return;
        }
        if (!e.isMouseDown || x < split() + 6 || y < listTop) return;
        if (y >= H - 50 && y < H - 15 && x < split() + 330) {
            int j = int(x - split() - 6);
            if (j % 108 < 100) change(j / 108);
            return;
        }
        if (y >= listTop + rh * rows()) return;
        int rank = first + int((y - listTop) / rh);
        if (rank >= int(visibleNodes.size())) return;
        int i = visibleNodes[rank];
        auto& n = tree[i];
        if (n.children && x < split() + 37 + std::min(n.depth, 9) * 17) {
            n.folded = !n.folded;
            rebuild();
        } else
            insFocus()->focus(editor);
        select(i);
    }
    bool key(int k, bool ctrl, bool shift) override {
        if (ctrl && k == 'F')
            set(search, search->value, true);
        else if (k == VK_F3 || (k == VK_RETURN && insFocus()->isFocus(search)))
            find();
        else if (ctrl && (k == 'Z' || k == 'Y'))
            undo(shift || k == 'Y');
        else if (ctrl && k == 'L')
            rewrite(!shift);
        else
            return false;
        return true;
    }
};
} // namespace
Ref<Workspace> json() {
    return gc::make<JsonEditor>();
}
} // namespace studio
