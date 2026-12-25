#include "Documents.h"
#include "InfiniteCanvas.h"
#include "VectorArt.h"
#include <sstream>

namespace studio {
namespace {
// Preorder keeps every subtree contiguous, including the nodes hidden by
// folding.
struct Topic {
    int depth;
    string text;
    int tint = 0;
    bool folded = false;
};
using Outline = vector<Topic>;
struct Layout {
    int parent = -1, side = 1;
    float x = 0, y = 0;
    bool visible = false;
};
Outline parseOutline(const string& text, bool markdown) {
    Outline nodes;
    if (markdown) {
        std::istringstream in(text.starts_with("\xef\xbb\xbf") ? text.substr(3) : text);
        string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            if (nodes.empty()) {
                require(line.starts_with("# "), "第一行应为 # 中心主题");
                nodes.push_back({0, line.substr(2)});
            } else {
                auto i = line.find_first_not_of(' ');
                require(i != string::npos && i % 2 == 0 && line.substr(i, 2) == "- ",
                        "使用 - 列表，每级缩进两个空格");
                nodes.push_back(
                    {1 + int(i / 2), line.substr(i + 2), i ? nodes.back().tint : int(nodes.size() % 8)});
            }
            require(nodes.size() <= 2000, "最多 2000 个节点");
        }
    } else {
        auto table = parseCsv(text);
        require(!table.empty() && table[0] == Row{"Ink Mind 1"}, "需要 Ink Mind 文档");
        for (size_t i = 1; i < table.size(); ++i) {
            auto& row = table[i];
            require(row.size() == 4, "节点字段错误");
            nodes.push_back({integer(row[0], 0, 32, "深度无效"), row[1], integer(row[2], 0, 7, "配色无效"),
                             integer(row[3], 0, 1, "折叠状态无效") != 0});
        }
    }
    require(!nodes.empty() && nodes.size() <= 2000, "需要 1 至 2000 个节点");
    for (int i = 0; i < int(nodes.size()); ++i) {
        auto& n = nodes[i];
        require(i ? n.depth > 0 && n.depth <= nodes[i - 1].depth + 1 && n.depth <= 32 : n.depth == 0,
                "大纲层级无效或超过 32 层");
        require(n.text.size() <= 1024 && n.text.find_first_of("\r\n") == string::npos,
                "主题限单行 1024 字节");
    }
    return nodes;
}
struct Mind final : InfiniteCanvas, SvgDocument {
    Outline nodes;
    vector<Layout> layout;
    EditText* caption;
    Revisions revisions;
    int selected = 0, drag = -1, target = -1;
    float dx = 0, dy = 0, px = 0, py = 0;
    bool moving = false, fitPending = true;
    static constexpr float width = 156, height = 44, topBar = 118;
    float l = 0, t = 0, r = 0, b = 0;
    Mind() : InfiniteCanvas("Ink Mind", 0xff7453bf) {
        caption = input("编辑选中主题");
        caption->onValueChanged = CLOSURE([this](EditText*) {
            auto& text = caption->value;
            if (text.size() > 1024 || text.find_first_of("\r\n") != string::npos) {
                set(caption, nodes[selected].text);
                notice("主题限单行 1024 字节", true);
                return;
            }
            nodes[selected].text = text;
            record();
        });
        tool("新建", [this] {
            if (discard()) load({}, {{0, "中心主题", 3}});
        });
        tool("打开", [this] { browse(); });
        tool("保存", [this] { save(false); }, true);
        tool("子主题", [this] { add(true); });
        tool("同级", [this] { add(false); });
        tool("折叠", [this] { fold(); });
        tool("删除", [this] { erase(); });
        tool("撤销", [this] { undo(false); });
        tool("重做", [this] { undo(true); });
        tool("适应", [this] { fit(); });
        tool("导出 SVG", [this] {
            auto p = choose(L"svg", true);
            if (!p.empty()) {
                write(p, svgText());
                notice("已导出展开部分的 SVG");
            }
        });
        tool("导出 MD", [this] {
            auto p = choose(L"md", true);
            if (!p.empty()) {
                write(p, markdown());
                notice("已导出完整大纲");
            }
        });
        load({}, {{0, "产品发布", 3},
                  {1, "需求与设计", 0},
                  {2, "用户访谈", 0},
                  {2, "原型评审", 0},
                  {2, "确定范围", 0},
                  {1, "开发计划", 1},
                  {2, "架构设计", 1},
                  {2, "功能开发", 1},
                  {2, "代码评审", 1},
                  {1, "质量保障", 2},
                  {2, "回归测试", 2},
                  {2, "发布验收", 2},
                  {1, "上线运营", 4},
                  {2, "更新文档", 4},
                  {2, "收集反馈", 4}});
    }
    int endOf(int i) const {
        int j = i + 1;
        while (j < int(nodes.size()) && nodes[j].depth > nodes[i].depth)
            ++j;
        return j;
    }
    bool children(int i) const { return i + 1 < int(nodes.size()) && nodes[i + 1].depth > nodes[i].depth; }
    string encode() const {
        Table rows{{"Ink Mind 1"}};
        for (auto& n : nodes)
            rows.push_back({std::to_string(n.depth), n.text, std::to_string(n.tint), n.folded ? "1" : "0"});
        return csv(rows);
    }
    string markdown() const {
        string out = "# " + nodes[0].text + "\n";
        for (size_t i = 1; i < nodes.size(); ++i)
            out += string(2 * (nodes[i].depth - 1), ' ') + "- " + nodes[i].text + "\n";
        return out;
    }
    void load(Path p, Outline value) {
        file = std::move(p);
        nodes = std::move(value);
        dirty = false;
        revisions.reset(encode());
        reflow();
        select(0);
        fit();
        notice("Tab 加子主题    ·    Enter 加同级    ·    拖到其他主题上更换父级   "
               " ·    双击改名");
    }
    void open(const Path& p) override {
        bool md = !_wcsicmp(p.extension().c_str(), L".md");
        load(md ? Path{} : p, parseOutline(read(p), md));
        dirty = md;
    }
    void save(bool as) override {
        auto p = as || file.empty() ? choose(L"inkmind", true) : file;
        if (p.empty()) return;
        require(_wcsicmp(p.extension().c_str(), L".md") != 0, "请用导出 MD 保存 Markdown 大纲");
        saveDocument(*this, p, encode());
    }
    void record() {
        revisions.record(encode());
        dirty = true;
        updateTitle();
        invalidDraw();
    }
    void undo(bool redo) {
        if (revisions.undo(redo)) {
            nodes = parseOutline(revisions.current, false);
            dirty = true;
            reflow();
            select(0);
            fit();
        }
    }
    void select(int i) {
        selected = i;
        set(caption, nodes[i].text);
        insFocus()->blur();
    }
    void changed(int i) {
        record();
        reflow();
        select(i);
        fit();
    }
    void add(bool child) {
        require(nodes.size() < 2000, "最多 2000 个主题");
        int parent = child || !selected ? selected : layout[selected].parent;
        int depth = nodes[parent].depth + 1;
        require(depth <= 32, "最多 32 层");
        int at = endOf(selected);
        nodes[parent].folded = false;
        nodes.insert(nodes.begin() + at,
                     {depth, "新主题", parent ? nodes[parent].tint : int(nodes.size() % 8)});
        changed(at);
        set(caption, nodes[at].text, true);
    }
    void erase() {
        require(selected > 0, "保留中心主题");
        int parent = layout[selected].parent;
        nodes.erase(nodes.begin() + selected, nodes.begin() + endOf(selected));
        changed(parent);
    }
    void fold() {
        if (children(selected)) {
            nodes[selected].folded = !nodes[selected].folded;
            changed(selected);
        }
    }
    void reparent(int src, int dest) {
        int end = endOf(src);
        require(src > 0 && (dest < src || dest >= end), "无法移动到自己的子树中");
        int delta = nodes[dest].depth + 1 - nodes[src].depth;
        Outline branch(nodes.begin() + src, nodes.begin() + end);
        for (auto& n : branch) {
            n.depth += delta;
            require(n.depth <= 32, "超过 32 层");
        }
        nodes[dest].folded = false;
        nodes.erase(nodes.begin() + src, nodes.begin() + end);
        if (dest >= end) dest -= end - src;
        int at = endOf(dest);
        nodes.insert(nodes.begin() + at, branch.begin(), branch.end());
        changed(at);
    }
    // Lay out leaves on each side, centering every parent over its visible
    // children.
    int branch(int i, int parent, int side, float& y) {
        auto& p = layout[i];
        p = {parent, side, side * nodes[i].depth * 218.f, y, true};
        int j = i + 1;
        if (nodes[i].folded || !children(i)) {
            y += 72;
            return endOf(i);
        }
        int last = j;
        while (j < int(nodes.size()) && nodes[j].depth > nodes[i].depth) {
            last = j;
            j = branch(j, i, side, y);
        }
        p.y = (layout[i + 1].y + layout[last].y) / 2;
        return j;
    }
    void reflow() {
        layout.assign(nodes.size(), {});
        layout[0].visible = true;
        float heights[2]{};
        if (!nodes[0].folded)
            for (int i = 1, a = 0; i < int(nodes.size()); a = 1 - a)
                i = branch(i, 0, a ? -1 : 1, heights[a]);
        l = -width / 2;
        r = width / 2;
        t = -height / 2;
        b = height / 2;
        for (auto& p : layout)
            if (p.visible && p.parent >= 0) {
                p.y -= (heights[p.side < 0] - 72) / 2;
                l = std::min(l, p.x - width / 2);
                r = std::max(r, p.x + width / 2);
                t = std::min(t, p.y - height / 2);
                b = std::max(b, p.y + height / 2);
            }
    }
    void fit() {
        fitPending = !W;
        if (!W) return;
        float z = std::clamp(std::min((W - 92) / (r - l), (H - topBar - 66) / (b - t)), .08f, 1.35f);
        camera = {(W - (l + r) * z) / 2, (H + topBar - (t + b) * z) / 2, z};
    }
    void arrange() override {
        place(caption, 16, 71, 338, 36);
        if (fitPending) fit();
    }
    int hitNode(float x, float y) const {
        auto pt = camera.world(x, y);
        for (int i = 0; i < int(layout.size()); ++i) {
            auto& p = layout[i];
            if (p.visible && std::abs(pt.x - p.x) <= width / 2 && std::abs(pt.y - p.y) <= height / 2)
                return i;
        }
        return -1;
    }
    void draw(VectorArt& art, Camera cam, bool interactive) {
        float z = cam.scale;
        for (int i = 1; i < int(layout.size()); ++i) {
            auto& p = layout[i];
            if (!p.visible) continue;
            auto& a = layout[p.parent];
            auto from = cam.screen(a.x + p.side * width / 2, a.y),
                 to = cam.screen(p.x - p.side * width / 2, p.y);
            art.curve(from.x, from.y, to.x, to.y, hues[nodes[i].tint], 2 * z);
        }
        for (int i = 0; i < int(layout.size()); ++i) {
            auto& p = layout[i];
            if (!p.visible) continue;
            auto v = cam.screen(p.x - width / 2, p.y - height / 2);
            auto& n = nodes[i];
            int color = hues[n.tint];
            float x = v.x, y = v.y, w = width * z, h = height * z;
            if (interactive && (selected == i || target == i))
                art.rect(x - 4, y - 4, w + 8, h + 8, target == i ? green : ink, 11 * z);
            art.rect(x, y, w, h, color, 9 * z);
            if (n.depth >= 2) art.rect(x + z, y + z, w - 2 * z, h - 2 * z, paper, 8 * z);
            art.text(x + 12 * z, y + h / 2, n.text, n.depth >= 2 ? ink : paper, (i ? 15 : 18) * z,
                     w - (children(i) ? 40 : 22) * z);
            if (children(i))
                art.text(x + w - 21 * z, y + h / 2, n.folded ? "+" : "−", n.depth >= 2 ? color : paper,
                         17 * z);
        }
    }
    string svgText() override {
        float w = r - l + 60, h = b - t + 60;
        VectorArt art(nullptr, w, h);
        art.rect(0, 0, w, h, paper);
        draw(art, {30 - l, 30 - t, 1}, false);
        return art.svg();
    }
    void paint(Canvas* c) override {
        c->save();
        c->intersectScissor(0, topBar, W, H - topBar);
        backdrop(c, H);
        VectorArt art(c, W, H);
        draw(art, camera, true);
        if (moving) {
            box(c, px + 10, py + 9, 150, 34, ink, 6);
            label(c, px + 20, py + 26, nodes[drag].text, paper, 14, 129);
        }
        c->restore();
        box(c, 0, top, W, 58, paper);
        for (int i = 0; i < 8; ++i) {
            float x = 381 + i * 34;
            if (i == nodes[selected].tint) box(c, x - 3, 74, 30, 30, ink, 8);
            box(c, x, 77, 24, 24, hues[i], 6);
        }
        label(c, W - 295, 88, "滚轮缩放   /   空白平移   /   0 适应窗口", muted, 14);
        info = format("{} 个主题    ·    第 {} 层    ·    {:.0f}%", nodes.size(), nodes[selected].depth + 1,
                      camera.scale * 100);
    }
    void endDrag() override {
        drag = target = -1;
        moving = panning = false;
        invalidDraw();
    }
    void mouse(MouseEvent& e, float x, float y) override {
        if (e.isMouseDown && y < topBar) {
            if (x >= 381 && x < 653) {
                int tint = int((x - 381) / 34);
                for (int i = selected, end = endOf(i); i < end; ++i)
                    nodes[i].tint = tint;
                record();
            }
            return;
        }
        int i = hitNode(x, y);
        if (navigate(e, x, y, i < 0)) return;
        if (e.isDblClick && i >= 0) {
            select(i);
            set(caption, nodes[i].text, true);
            return;
        }
        if (e.isMouseDown && i >= 0) {
            select(i);
            if (children(i) && camera.world(x, y).x > layout[i].x + width / 2 - 28) {
                fold();
                return;
            }
            if (i) {
                drag = i;
                dx = x;
                dy = y;
            }
        }
        if (e.isMouseMove && drag > 0) {
            px = x;
            py = y;
            moving |= std::hypot(x - dx, y - dy) > 6;
            target = moving && i != drag ? i : -1;
        }
        if (e.isMouseUp && drag > 0) {
            int src = drag;
            bool drop = moving && i >= 0 && i != src && y >= topBar;
            endDrag();
            if (drop) reparent(src, i);
        }
    }
    bool key(int k, bool ctrl, bool shift) override {
        if (k == VK_ESCAPE) {
            insFocus()->blur();
            endDrag();
        } else if (drag >= 0 || panning)
            return true;
        else if (ctrl && (k == 'Z' || k == 'Y'))
            undo(k == 'Y' || shift);
        else if (k == VK_TAB)
            add(true);
        else if (k == VK_RETURN) {
            if (insFocus()->isFocus(caption))
                insFocus()->blur();
            else
                add(false);
        } else if (insFocus()->isFocus(caption))
            return false;
        else if (k == VK_DELETE)
            erase();
        else if (k == VK_F2)
            set(caption, nodes[selected].text, true);
        else if (k == '0')
            fit();
        else if (k == VK_SPACE)
            fold();
        else if (k == VK_LEFT && selected)
            select(layout[selected].parent);
        else if (k == VK_RIGHT && children(selected)) {
            if (nodes[selected].folded) fold();
            select(selected + 1);
        } else
            return false;
        return true;
    }
};
} // namespace
Ref<Workspace> mind() {
    return gc::make<Mind>();
}
} // namespace studio
