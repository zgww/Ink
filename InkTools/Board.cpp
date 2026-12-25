#include "InfiniteCanvas.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Xml.Dom.h>
#include <sstream>
#include <charconv>

namespace studio {
void InfiniteCanvas::backdrop(Canvas* c, float bottom) {
    float step = 24 * camera.scale;
    while (step < 16)
        step *= 2;
    while (step > 42)
        step /= 2;
    for (float x = std::fmod(camera.x, step); x < W; x += step)
        for (float y = std::fmod(camera.y, step); y < bottom; y += step)
            box(c, x, y, 1.6f, 1.6f, 0xffcdd8e8);
}
bool InfiniteCanvas::navigate(MouseEvent& e, float x, float y, bool blank) {
    if (auto w = dynamic_cast<WheelEvent*>(&e)) {
        camera.zoom(x, y, w->deltaY > 0 ? 1.15f : 1 / 1.15f);
        return true;
    }
    if (e.isMouseDown && (blank || e.button != 0 || GetKeyState(VK_SPACE) < 0)) {
        lastX = x;
        lastY = y;
        panning = true;
        return true;
    }
    if (!panning) return false;
    if (e.isMouseMove) {
        camera.x += x - lastX;
        camera.y += y - lastY;
        lastX = x;
        lastY = y;
    }
    if (e.isMouseUp) panning = false;
    return true;
}
namespace {
using namespace winrt::Windows::Data::Xml::Dom;
enum class Mode { Flow, Svg, Board };
constexpr int colors[] = {0xff3374dc, 0xff0b907c, 0xff7655ce, 0xffd85663, 0xffca791c, 0xff283951, 0xffc6d6ed};
struct Shape {
    string kind;
    float x = 0, y = 0, w = 158, h = 70;
    int color = colors[0];
    string text;
    vector<Vec2> points;
};
struct Scene {
    vector<Shape> items;
    vector<std::pair<int, int>> links;
    string viewport;
    bool imported = false;
};
string escape(const string& input) {
    string s;
    for (char ch : input) {
        if (ch == '&')
            s += "&amp;";
        else if (ch == '<')
            s += "&lt;";
        else if (ch == '>')
            s += "&gt;";
        else
            s += ch;
    }
    return s;
}
string shapeXml(const Shape& s) {
    auto fill = format("#{:06x}", s.color & 0xffffff);
    if (s.kind == "ellipse")
        return format("<ellipse cx=\"{}\" cy=\"{}\" rx=\"{}\" ry=\"{}\" fill=\"{}\"/>", s.x + s.w / 2,
                      s.y + s.h / 2, s.w / 2, s.h / 2, fill);
    if (s.kind == "text")
        return format("<text x=\"{}\" y=\"{}\" font-size=\"{}\" fill=\"{}\">{}</text>", s.x, s.y + s.h * .8f,
                      s.h, fill, escape(s.text));
    string text = escape(s.text);
    if (s.kind == "pen")
        for (auto p : s.points)
            text += format("{} {} ", p.x, p.y);
    return format("<{} x=\"{}\" y=\"{}\" width=\"{}\" height=\"{}\" fill=\"{}\">{}</{}>", s.kind, s.x, s.y,
                  s.w, s.h, fill, text, s.kind);
}
string tag(Mode mode) {
    return mode == Mode::Flow ? "ink-flow" : mode == Mode::Board ? "ink-board" : "svg";
}
string serialize(const Scene& scene, Mode mode) {
    float l = 0, t = 0, r = 800, b = 500;
    for (auto& s : scene.items) {
        l = std::min(l, s.x);
        t = std::min(t, s.y);
        r = std::max(r, s.x + s.w);
        b = std::max(b, s.y + s.h);
    }
    string out = "<" + tag(mode);
    if (mode == Mode::Svg) {
        out += " xmlns=\"http://www.w3.org/2000/svg\"";
        out += scene.imported ? scene.viewport : format(" viewBox=\"{} {} {} {}\"", l, t, r - l, b - t);
    }
    out += ">\n";
    for (auto& s : scene.items)
        out += "  " + shapeXml(s) + "\n";
    for (auto [a, b] : scene.links)
        out += format("  <link from=\"{}\" to=\"{}\"/>\n", a, b);
    return out + "</" + tag(mode) + ">\n";
}
float number(XmlElement e, const wchar_t* key, float fallback = 0) {
    auto text = to_string(e.GetAttribute(key));
    if (text.empty()) return fallback;
    float value{};
    auto [p, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    require(ec == std::errc{} && p == text.data() + text.size() && std::abs(value) < 1e7f,
            "仅支持有限的数值坐标（无单位）");
    return value;
}
void attrs(XmlElement e, const string& allowed) {
    for (auto a : e.Attributes())
        require(allowed.find(" " + to_string(a.NodeName()) + " ") != string::npos,
                "不支持属性 " + to_string(a.NodeName()) + "，已停止导入");
}
Scene parseScene(const string& text, Mode mode) {
    XmlDocument doc;
    XmlLoadSettings opts;
    opts.ProhibitDtd(true);
    opts.ResolveExternals(false);
    opts.MaxElementDepth(12);
    opts.ElementContentWhiteSpace(true);
    doc.LoadXml(to_hstring(text), opts);
    auto root = doc.DocumentElement();
    require(root && to_string(root.NodeName()) == tag(mode), "文档类型不匹配");
    attrs(root, " xmlns width height viewBox ");
    Scene result;
    if (mode == Mode::Svg) {
        result.imported = true;
        for (auto key : {L"width", L"height", L"viewBox"}) {
            auto v = to_string(root.GetAttribute(key));
            if (v.empty()) continue;
            require(v.find_first_not_of("0123456789.,+-eE \t\r\npx%cmint") == v.npos, "不支持此 SVG 视口");
            result.viewport += format(" {}=\"{}\"", to_string(key), v);
        }
    }
    for (auto child : root.ChildNodes()) {
        if (child.NodeType() != NodeType::ElementNode) continue;
        auto e = child.as<XmlElement>();
        auto kind = to_string(e.NodeName());
        if (kind == "link" && mode == Mode::Flow) {
            float a = number(e, L"from", -1), b = number(e, L"to", -1);
            require(result.links.size() < 10000 && a >= 0 && b >= 0 && a != b && a == int(a) && b == int(b),
                    "无效连线");
            result.links.emplace_back(int(a), int(b));
            continue;
        }
        require(result.items.size() < 3000, "图形数量超过 3000");
        bool ok = mode == Mode::Flow
                      ? kind == "node"
                      : kind == "rect" || kind == "ellipse" || kind == "circle" || kind == "text" ||
                            (mode == Mode::Board && (kind == "note" || kind == "pen"));
        require(ok, "暂不支持元素 <" + kind + ">，已停止导入");
        for (auto item : e.ChildNodes())
            require(item.NodeType() != NodeType::ElementNode, "暂不支持嵌套元素");
        Shape s{kind};
        auto color = to_string(e.GetAttribute(L"fill"));
        if (color.empty()) color = "#000000";
        if (color.size() == 4 && color[0] == '#')
            color = format("#{0}{0}{1}{1}{2}{2}", color[1], color[2], color[3]);
        unsigned rgb{};
        auto [p, ec] = std::from_chars(color.data() + 1, color.data() + color.size(), rgb, 16);
        require(color.size() == 7 && color[0] == '#' && ec == std::errc{} && p == color.data() + 7,
                "仅支持十六进制填充色");
        s.color = int(0xff000000 | rgb);
        if (kind == "circle" || kind == "ellipse") {
            attrs(e, kind == "circle" ? " cx cy r fill " : " cx cy rx ry fill ");
            s.kind = "ellipse";
            s.w = 2 * number(e, kind == "circle" ? L"r" : L"rx");
            s.h = 2 * number(e, kind == "circle" ? L"r" : L"ry");
            s.x = number(e, L"cx") - s.w / 2;
            s.y = number(e, L"cy") - s.h / 2;
        } else {
            s.x = number(e, L"x");
            s.y = number(e, L"y");
            if (kind == "text") {
                attrs(e, " x y font-size fill ");
                s.h = number(e, L"font-size", 16);
                s.y -= s.h * .8f;
                require(s.h <= 512, "文字尺寸过大");
                s.w = std::max(40.f, s.h * e.InnerText().size());
            } else {
                attrs(e, " x y width height fill ");
                s.w = number(e, L"width");
                s.h = number(e, L"height");
            }
            if (kind == "pen") {
                std::istringstream stream(to_string(e.InnerText()));
                Vec2 v;
                while (stream >> v.x >> v.y) {
                    require(std::abs(v.x) < 1e7f && std::abs(v.y) < 1e7f, "笔迹坐标无效");
                    s.points.push_back(v);
                }
                require(!s.points.empty(), "笔迹为空");
            } else if (kind != "rect")
                s.text = to_string(e.InnerText());
        }
        require(s.w > 0 && s.h > 0, "图形尺寸必须大于 0");
        result.items.push_back(std::move(s));
    }
    for (auto [i, j] : result.links)
        require(i < int(result.items.size()) && j < int(result.items.size()), "连线引用不存在的节点");
    return result;
}

struct Drawing final : InfiniteCanvas {
    Mode mode;
    Scene scene;
    std::deque<Scene> past, future;
    EditText* caption;
    int selected = -1, source = -1, palette = 0;
    bool pen = false;
    enum Drag { None, Move, Size, Ink } drag = None;
    Vec2 start;
    float origX = 0, origY = 0;
    Drawing(Mode m)
        : InfiniteCanvas(m == Mode::Flow  ? "Ink Flow"
                         : m == Mode::Svg ? "Ink SVG Editor"
                                          : "Ink 无限画布",
                         m == Mode::Flow  ? 0xff684bc5
                         : m == Mode::Svg ? 0xffbe4a62
                                          : green),
          mode(m) {
        camera = {80, 140, 1};
        tool("新建", [this] {
            if (discard()) reset({}, {});
        });
        tool("打开", [this] { browse(); });
        tool("保存", [this] { save(false); }, true);
        if (m == Mode::Flow) {
            tool("＋ 节点", [this] { add("node"); });
            tool("连线", [this] {
                require(selected >= 0, "请先选择起点");
                source = selected;
                notice("点击目标节点建立连线，再次连接可删除该连线");
            });
        } else {
            tool("矩形", [this] { add("rect"); });
            tool("椭圆", [this] { add("ellipse"); });
            tool(m == Mode::Svg ? "文字" : "便签", [this] { add(mode == Mode::Svg ? "text" : "note"); });
            if (m == Mode::Board)
                tool("画笔", [this] {
                    pen = !pen;
                    notice(pen ? "画笔已打开，拖动画线，Esc 退出" : "选择模式");
                });
        }
        tool("删除", [this] { erase(); });
        tool("撤销", [this] { undo(false); });
        tool("重做", [this] { undo(true); });
        tool("适应", [this] { fit(); });
        caption = input("选中文字、节点或便签后编辑");
        caption->onValueChanged = CLOSURE([this](EditText*) {
            if (!hasText()) return;
            checkpoint();
            auto& s = scene.items[selected];
            s.text = caption->value;
            if (s.kind == "text") s.w = std::max(40.f, s.h * to_hstring(s.text).size());
        });
        if (m == Mode::Flow) {
            scene.items = {{"node", 60, 140, 155, 66, colors[1], "开始"},
                           {"node", 300, 140, 170, 66, colors[0], "读取数据"},
                           {"node", 560, 140, 170, 66, colors[2], "生成报表"},
                           {"node", 560, 295, 170, 66, colors[1], "完成"}};
            scene.links = {{0, 1}, {1, 2}, {2, 3}};
        } else if (m == Mode::Svg) {
            scene.items = {{"rect", 100, 90, 360, 235, colors[0]},
                           {"ellipse", 337, 166, 216, 216, colors[1]},
                           {"text", 136, 146, 210, 44, paper, "Ink SVG"}};
        } else
            scene.items = {{"note", 160, 120, 230, 110, colors[1], "双击空白处添加便签"},
                           {"note", 455, 225, 238, 110, colors[2], "试试画笔和滚轮缩放"}};
        select(0);
        help();
    }
    void help() {
        notice("拖动图形移动    ·    拖右下角调整大小    ·    滚轮缩放    ·    拖空白平移    ·    "
               "Ctrl+Shift+S 另存");
    }
    bool hasText() const {
        if (selected < 0) return false;
        auto& k = scene.items[selected].kind;
        return k == "node" || k == "note" || k == "text";
    }
    void select(int i) {
        selected = i;
        source = -1;
        drag = None;
        caption->visible = hasText();
        set(caption, hasText() ? scene.items[i].text : "");
    }
    void reset(Scene value, Path path) {
        select(-1);
        scene = std::move(value);
        past.clear();
        future.clear();
        dirty = pen = false;
        file = path;
        fit();
        help();
    }
    const wchar_t* ext() const {
        return mode == Mode::Flow ? L"inkflow" : mode == Mode::Svg ? L"svg" : L"inkboard";
    }
    void browse() override {
        auto p = choose(ext());
        if (!p.empty() && discard()) open(p);
    }
    void open(const Path& p) override { reset(parseScene(read(p), mode), p); }
    void save(bool as) override {
        auto p = as || file.empty() ? choose(ext(), true) : file;
        if (p.empty()) return;
        auto data = serialize(scene, mode);
        require(data.size() <= 8 * 1024 * 1024, "文档超过 8 MB");
        write(p, data);
        dirty = false;
        file = p;
        notice("已保存  ·  " + nameOf(file));
    }
    void checkpoint() {
        past.push_back(scene);
        if (past.size() > 50) past.pop_front();
        future.clear();
        dirty = true;
        updateTitle();
        invalidDraw();
    }
    void undo(bool redo) {
        auto& from = redo ? future : past;
        if (from.empty()) return;
        select(-1);
        (redo ? past : future).push_back(std::move(scene));
        scene = std::move(from.back());
        from.pop_back();
        dirty = true;
    }
    void add(string kind, Vec2 pos = {}) {
        require(scene.items.size() < 3000, "图形数量超过上限");
        pen = false;
        checkpoint();
        if (!pos.x && !pos.y)
            pos = camera.world(W / 2 - 70 + (scene.items.size() % 6) * 16,
                               (top + H) / 2 - 30 + (scene.items.size() % 6) * 16);
        Shape s{kind, pos.x, pos.y, 170, 80, colors[palette]};
        if (kind == "text") {
            s.text = "文字";
            s.h = 32;
            s.w = 80;
        } else if (kind == "node")
            s.text = "新节点";
        else if (kind == "note")
            s.text = "新便签";
        scene.items.push_back(s);
        select(int(scene.items.size()) - 1);
        if (hasText()) set(caption, s.text, true);
    }
    void erase() {
        if (selected < 0) return;
        checkpoint();
        scene.items.erase(scene.items.begin() + selected);
        std::erase_if(scene.links, [&](auto e) { return e.first == selected || e.second == selected; });
        for (auto& [a, b] : scene.links) {
            if (a > selected) --a;
            if (b > selected) --b;
        }
        select(-1);
    }
    void fit() {
        if (scene.items.empty()) {
            camera = {80, 140, 1};
            return;
        }
        float l = infinity, t = infinity, r = -infinity, b = -infinity;
        for (auto& s : scene.items) {
            l = std::min(l, s.x);
            t = std::min(t, s.y);
            r = std::max(r, s.x + s.w);
            b = std::max(b, s.y + s.h);
        }
        float w = W ? W : 1150, h = H ? H : 680;
        float z = std::clamp(std::min((w - 140) / (r - l), (h - 215) / (b - t)), .08f, 1.5f);
        camera = {(w - (l + r) * z) / 2, (h + top + 48 - (t + b) * z) / 2, z};
    }
    void arrange() override { place(caption, 16, 69, 330, 36); }
    void arrow(Canvas* c, const Shape& a, const Shape& b) {
        auto p = camera.screen(a.x + a.w / 2, a.y + a.h / 2), q = camera.screen(b.x + b.w / 2, b.y + b.h / 2);
        float dx = q.x - p.x, dy = q.y - p.y, len = std::hypot(dx, dy);
        if (len < 1) return;
        dx /= len;
        dy /= len;
        float cut = camera.scale * .5f / std::max(std::abs(dx) / b.w, std::abs(dy) / b.h);
        q.x -= dx * cut;
        q.y -= dy * cut;
        line(c, p.x, p.y, q.x, q.y, muted, 2);
        for (int i : {-1, 1})
            line(c, q.x, q.y, q.x - 10 * dx + 5 * i * dy, q.y - 10 * dy - 5 * i * dx, muted, 2);
    }
    void paint(Canvas* c) override {
        c->save();
        c->intersectScissor(0, 114, W, H - 114);
        backdrop(c, H);
        float z = camera.scale;
        for (auto [a, b] : scene.links)
            arrow(c, scene.items[a], scene.items[b]);
        for (int i = 0; i < int(scene.items.size()); ++i) {
            auto& s = scene.items[i];
            auto [x, y] = camera.screen(s.x, s.y);
            float w = s.w * z, h = s.h * z;
            if (x > W || y > H || x + w < 0 || y + h < 110) continue;
            if (s.kind == "ellipse") {
                c->beginPath();
                c->ellipse(x + w / 2, y + h / 2, w / 2, h / 2);
                c->fillColorByInt32(s.color);
                c->fill();
            } else if (s.kind == "pen") {
                c->beginPath();
                c->moveTo(x + s.points[0].x * z, y + s.points[0].y * z);
                for (auto p : s.points)
                    c->lineTo(x + p.x * z, y + p.y * z);
                c->strokeColorByInt32(s.color);
                c->strokeWidth(3 * z);
                c->stroke();
            } else if (s.kind == "text")
                label(c, x, y + h / 2, s.text, s.color, h);
            else {
                box(c, x, y, w, h, s.color, s.kind == "rect" ? 0 : 9 * z);
                if (!s.text.empty() && w > 20 * z)
                    label(c, x + 12 * z, y + h / 2, s.text, paper, std::min(h * .62f, 16 * z), w - 20 * z);
            }
            if (i == selected) {
                c->beginPath();
                c->rect(x - 4, y - 4, w + 8, h + 8);
                c->strokeColorByInt32(source >= 0 ? red : blue);
                c->strokeWidth(1.5f);
                c->stroke();
                if (s.kind != "pen") box(c, x + w - 2, y + h - 2, 11, 11, blue, 2);
            }
        }
        c->restore();
        box(c, 0, top, W, 54, paper);
        if (!hasText())
            label(c, 18, 86,
                  mode == Mode::Flow ? "选择节点，点「连线」后选择目标" : "选中图形后点击色块更改填充色",
                  muted);
        for (int i = 0; i < int(std::size(colors)); ++i) {
            float x = 370 + 36.f * i;
            if (i == palette) box(c, x - 3, 71, 32, 32, ink, 8);
            box(c, x, 74, 26, 26, colors[i], 5);
        }
        label(c, W - 296, 86,
              format("{}     {} 个对象     {}%",
                     pen           ? "画笔"
                     : source >= 0 ? "连线"
                                   : "选择",
                     scene.items.size(), int(z * 100 + .5f)),
              accent, 14);
        info = selected < 0
                   ? "双击空白处添加对象"
                   : format("X {:.0f}    Y {:.0f}    {:.0f} × {:.0f}", scene.items[selected].x,
                            scene.items[selected].y, scene.items[selected].w, scene.items[selected].h);
    }
    bool key(int k, bool ctrl, bool shift) override {
        if (ctrl && (k == 'Z' || k == 'Y'))
            undo(shift || k == 'Y');
        else if (k == VK_ESCAPE) {
            insFocus()->blur();
            select(-1);
            pen = false;
            help();
        } else if (k == VK_RETURN && insFocus()->isFocus(caption))
            insFocus()->blur();
        else if (insFocus()->isFocus(caption))
            return false;
        else if (k == VK_DELETE)
            erase();
        else if (k == '0')
            fit();
        else if (selected >= 0 && k >= VK_LEFT && k <= VK_DOWN) {
            checkpoint();
            auto& s = scene.items[selected];
            float d = shift ? 10.f : 1.f;
            s.x += d * ((k == VK_RIGHT) - (k == VK_LEFT));
            s.y += d * ((k == VK_DOWN) - (k == VK_UP));
        } else
            return false;
        return true;
    }
    void endDrag() override {
        panning = false;
        drag = None;
    }
    void mouse(MouseEvent& e, float x, float y) override {
        if (e.isMouseDown && y < 114) {
            int i = int((x - 370) / 36);
            if (x >= 370 && i < int(std::size(colors))) {
                palette = i;
                if (selected >= 0 && !pen) {
                    checkpoint();
                    scene.items[selected].color = colors[i];
                }
            }
            return;
        }
        auto p = camera.world(x, y);
        if (e.isDblClick && panning && e.button == 0 && y >= 114 && y < H) {
            panning = false;
            add(mode == Mode::Svg ? "rect" : mode == Mode::Flow ? "node" : "note", p);
            return;
        }
        if (navigate(e, x, y, false)) return;
        if (e.isMouseDown) {
            if (pen) {
                add("pen", p);
                pen = true;
                auto& s = scene.items.back();
                s.w = s.h = 1;
                s.points = {{0, 0}};
                drag = Ink;
                return;
            }
            int hit = -1;
            bool size = false;
            for (int i = int(scene.items.size()) - 1; i >= 0; --i) {
                auto& s = scene.items[i];
                size = i == selected && s.kind != "pen" &&
                       std::hypot(p.x - s.x - s.w, p.y - s.y - s.h) * camera.scale < 13;
                if (size || (p.x >= s.x && p.x <= s.x + s.w && p.y >= s.y && p.y <= s.y + s.h)) {
                    hit = i;
                    break;
                }
            }
            if (source >= 0 && hit >= 0 && hit != source) {
                auto pair = std::pair{source, hit};
                checkpoint();
                if (!std::erase(scene.links, pair)) {
                    require(scene.links.size() < 10000, "连线过多");
                    scene.links.push_back(pair);
                }
                select(hit);
                help();
                return;
            }
            select(hit);
            if (hit == -1) {
                navigate(e, x, y, true);
                return;
            }
            auto& s = scene.items[hit];
            start = p;
            origX = size ? s.w : s.x;
            origY = size ? s.h : s.y;
            drag = size ? Size : Move;
            recorded = false;
        } else if (e.isMouseUp) {
            drag = None;
        } else if (e.isMouseMove && selected >= 0 && drag != None) {
            auto& s = scene.items[selected];
            float dx = p.x - start.x, dy = p.y - start.y;
            if (drag == Ink) {
                if (p.x < s.x || p.y < s.y) {
                    float a = std::max(0.f, s.x - p.x), b = std::max(0.f, s.y - p.y);
                    s.x -= a;
                    s.y -= b;
                    s.w += a;
                    s.h += b;
                    for (auto& v : s.points) {
                        v.x += a;
                        v.y += b;
                    }
                }
                s.points.push_back({p.x - s.x, p.y - s.y});
                s.w = std::max(s.w, p.x - s.x);
                s.h = std::max(s.h, p.y - s.y);
            } else {
                if (!recorded) {
                    if (std::hypot(dx, dy) * camera.scale < 2) return;
                    checkpoint();
                    recorded = true;
                }
                if (drag == Move) {
                    s.x = origX + dx;
                    s.y = origY + dy;
                } else {
                    s.w = std::max(10.f, origX + dx);
                    s.h = std::clamp(origY + dy, 10.f, s.kind == "text" ? 512.f : 1e6f);
                }
            }
        }
    }
    bool recorded = false;
};
} // namespace
Ref<Workspace> flow() {
    return gc::make<Drawing>(Mode::Flow);
}
Ref<Workspace> svg() {
    return gc::make<Drawing>(Mode::Svg);
}
Ref<Workspace> board() {
    return gc::make<Drawing>(Mode::Board);
}
} // namespace studio
