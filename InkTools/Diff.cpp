#include "Workspace.h"
#include "Core/Clipboard.h"
#include "Naga/Utf8Util.h"

namespace studio {
namespace {
struct Document {
    Path path;
    vector<string> lines;
    string eol = "\n", bom;
    void parse(const string& s) {
        if (s.starts_with("\xef\xbb\xbf")) bom = s.substr(0, 3);
        if (s.find("\r\n") != s.npos) eol = "\r\n";
        for (size_t i = bom.size();;) {
            auto j = s.find('\n', i);
            auto text = s.substr(i, j - i);
            if (j != s.npos && text.ends_with('\r')) text.pop_back();
            lines.push_back(std::move(text));
            if (j == s.npos) break;
            i = j + 1;
            require(lines.size() < 100000, "文件行数过多");
        }
    }
    string text() const {
        string s = bom;
        for (size_t i = 0; i < lines.size(); ++i) {
            if (i) s += eol;
            s += lines[i];
        }
        return s;
    }
};
struct Pair {
    int a = -1, b = -1, chunk = -1;
};
struct Chunk {
    int first, a, b, na, nb;
};
struct Alignment {
    vector<Pair> pairs;
    vector<Chunk> changes;
    Alignment(const vector<string>& a, const vector<string>& b, bool trim) {
        auto norm = [&](std::string_view v) {
            if (trim) {
                auto at = v.find_first_not_of(" \t");
                if (at == v.npos) return std::string_view{};
                v = v.substr(at, v.find_last_not_of(" \t") - at + 1);
            }
            return v;
        };
        int i = 0, j = 0, m = int(a.size()), n = int(b.size());
        auto equal = [&](int x, int y) { return norm(a[x]) == norm(b[y]); };
        while (i < m && j < n && equal(i, j))
            pairs.push_back({i++, j++});
        while (i < m && j < n && equal(m - 1, n - 1)) {
            --m;
            --n;
        }
        int base = i, w = n - j + 1;
        require(size_t(m - i + 1) * w <= 14000000, "差异区域过大，请分段比较");
        vector<int> matrix(size_t(m - i + 1) * w);
        auto at = [&](int x, int y) -> int& { return matrix[(x - base) * w + y - base]; };
        for (int x = m - 1; x >= i; --x)
            for (int y = n - 1; y >= j; --y)
                at(x, y) = equal(x, y) ? 1 + at(x + 1, y + 1) : std::max(at(x + 1, y), at(x, y + 1));
        while (i < m || j < n) {
            if (i < m && j < n && equal(i, j)) {
                pairs.push_back({i++, j++});
                continue;
            }
            int x = i, y = j;
            while (i < m || j < n) {
                if (i < m && j < n && equal(i, j)) break;
                if (j == n || (i < m && at(i + 1, j) >= at(i, j + 1)))
                    ++i;
                else
                    ++j;
            }
            int id = int(changes.size());
            changes.push_back({int(pairs.size()), x, y, i - x, j - y});
            for (int k = 0; k < std::max(i - x, j - y); ++k)
                pairs.push_back({x + k < i ? x + k : -1, y + k < j ? y + k : -1, id});
        }
        while (i < int(a.size()))
            pairs.push_back({i++, j++});
    }
};
struct Diff final : Workspace {
    Document a, b;
    Alignment align{{}, {}, false};
    bool trim = false;
    int selected = 0, first = 0, offset = 0;
    std::deque<vector<string>> history;
    Diff() : Workspace("Ink Diff", 0xff98511a) {
        tool("左文件", [this] { pick(false); });
        tool("右文件", [this] { pick(true); });
        tool("上一处", [this] { jump(-1); });
        tool("下一处", [this] { jump(1); });
        tool("左 → 右", [this] { merge(); }, true);
        tool("撤销", [this] { undo(); });
        tool("忽略空白", [this] { rebuild(a, b, !trim); });
        tool("右侧另存", [this] { save(true); });
        a.parse("# 发布清单\n\n版本: 1.0\n构建: Debug\n\n运行测试\n打包\n");
        b.parse("# 发布清单\n\n版本: 1.1\n构建: Release\n\n运行测试\n生成说明\n打包\n");
        rebuild(a, b, false);
    }
    void rebuild(const Document& l, const Document& r, bool mode) {
        Alignment next(l.lines, r.lines, mode);
        align = std::move(next);
        a = l;
        b = r;
        trim = mode;
        first = offset = selected = 0;
        notice("单击选择差异块    ·    F7 / F8 定位    ·    Shift+滚轮 横向浏览    ·    双击复制行");
    }
    void load(const Path& p, bool right) {
        Document d{p};
        d.parse(read(p, 4 * 1024 * 1024));
        if (right) {
            rebuild(a, d, trim);
            history.clear();
            dirty = false;
            file = p;
        } else
            rebuild(d, b, trim);
    }
    void pick(bool right) {
        auto p = choose();
        if (!p.empty() && (!right || discard())) load(p, right);
    }
    void open(const Path& p) override { load(p, !a.path.empty()); }
    void browse() override { pick(!a.path.empty()); }
    void save(bool) override {
        auto p = choose(L"", true);
        if (p.empty()) return;
        write(p, b.text());
        b.path = file = p;
        dirty = false;
        notice("右侧结果已保存");
    }
    void jump(int delta) {
        int n = int(align.changes.size());
        if (!n) return;
        selected = (selected + delta + n) % n;
        first = std::max(0, align.changes[selected].first - 4);
    }
    void merge() {
        require(!align.changes.empty(), "没有需要合并的差异");
        auto change = align.changes[selected];
        auto d = b;
        auto dest = d.lines.erase(d.lines.begin() + change.b, d.lines.begin() + change.b + change.nb);
        d.lines.insert(dest, a.lines.begin() + change.a, a.lines.begin() + change.a + change.na);
        auto old = b.lines;
        int index = selected;
        rebuild(a, d, trim);
        history.push_back(std::move(old));
        if (history.size() > 12) history.pop_front();
        dirty = true;
        jump(index);
    }
    void undo() {
        if (history.empty()) return;
        auto d = b;
        d.lines = history.back();
        rebuild(a, d, trim);
        history.pop_back();
        dirty = true;
    }
    bool key(int k, bool ctrl, bool) override {
        if (k == VK_F7 || k == VK_F8)
            jump(k == VK_F7 ? -1 : 1);
        else if (ctrl && k == 'Z')
            undo();
        else if (k == VK_RETURN)
            merge();
        else
            return false;
        return true;
    }
    void mouse(MouseEvent& e, float x, float y) override {
        if (auto w = dynamic_cast<WheelEvent*>(&e)) {
            int d = w->deltaY > 0 ? -1 : 1;
            if (w->shift)
                offset = std::clamp(offset + 8 * d, 0, 100000);
            else
                first = std::clamp(first + 3 * d, 0, std::max(0, int(align.pairs.size()) - 1));
        }
        int i = first + int((y - 108) / 27);
        if ((e.isMouseDown || e.isDblClick) && y >= 108 && i < int(align.pairs.size())) {
            auto p = align.pairs[i];
            if (p.chunk >= 0) selected = p.chunk;
            int n = x < W / 2 ? p.a : p.b;
            if (e.isDblClick && n >= 0) Clipboard_setText((x < W / 2 ? a : b).lines[n].c_str());
        }
    }
    void paint(Canvas* c) override {
        box(c, 0, 108, W, H - 108, paper);
        for (int side = 0; side < 2; ++side) {
            auto& d = side ? b : a;
            float x = side * W / 2;
            label(c, x + 18, 84,
                  (side ? "右侧   /   " : "左侧   /   ") + (d.path.empty() ? "示例" : nameOf(d.path)), ink,
                  15, W / 2 - 30);
            for (int i = first; i < int(align.pairs.size()); ++i) {
                float y = 108 + 27.f * (i - first);
                if (y >= H) break;
                auto p = align.pairs[i];
                int n = side ? p.b : p.a;
                if (p.chunk >= 0) {
                    box(c, x, y, W / 2, 27, n < 0 ? fog : side ? 0xffddf7ea : 0xffffe3e3);
                    if (p.chunk == selected) box(c, x, y, 4, 27, accent);
                }
                if (n < 0) continue;
                label(c, x + 10, y + 13, std::to_string(n + 1), muted, 13, 44, true);
                label(c, x + 60, y + 13, Utf8Util::substr(d.lines[n], offset, 500), ink, 15, W / 2 - 66,
                      true);
            }
        }
        box(c, W / 2 - 1, top, 2, H - top, edge);
        info = format("差异 {} / {}    ·    {}", align.changes.empty() ? 0 : selected + 1,
                      align.changes.size(), trim ? "忽略行首尾空白" : "精确比较");
    }
};
} // namespace
Ref<Workspace> diff() {
    return gc::make<Diff>();
}
} // namespace studio
