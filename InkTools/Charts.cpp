#include "Documents.h"
#include "VectorArt.h"

namespace studio {
namespace {
constexpr const char* kinds[] = {"柱状图", "折线图", "面积图", "堆叠柱", "饼图", "环形图"};
struct Dataset {
    Row names, labels;
    vector<vector<double>> series;
    static Dataset parse(const string& text) {
        auto table = parseCsv(text);
        require(table.size() >= 2 && table.size() <= 1001, "需要表头和 1 至 1000 行数据");
        auto& head = table.front();
        require(head.size() >= 2 && head.size() <= 9, "第一列为分类，其后为 1 至 8 个数值系列");
        Dataset d;
        d.names.assign(head.begin() + 1, head.end());
        d.series.resize(d.names.size());
        for (auto& s : d.names)
            require(!s.empty() && s.size() <= 256, "系列名不能为空或超过 256 字节");
        for (size_t i = 1; i < table.size(); ++i) {
            auto& row = table[i];
            require(row.size() == head.size() && !row[0].empty() && row[0].size() <= 256,
                    format("第 {} 行分类或列数有误", i + 1));
            d.labels.push_back(row[0]);
            for (size_t j = 1; j < row.size(); ++j) {
                auto& s = row[j];
                double v{};
                auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
                require(ec == std::errc{} && end == s.data() + s.size() && std::isfinite(v) &&
                            std::abs(v) <= 1e15 && (v == 0 || std::abs(v) >= 1e-12),
                        format("第 {} 行第 {} 列需要有效数字", i + 1, j + 1));
                d.series[j - 1].push_back(v);
            }
        }
        return d;
    }
};
struct Chart {
    string title, source;
    int type = 0, palette = 0, hidden = 0, labels = 1;
    string encode() const {
        return csv({{"Ink Charts 1", title, std::to_string(type), std::to_string(palette),
                     std::to_string(hidden), std::to_string(labels), source}});
    }
    static Chart decode(const string& text) {
        auto rows = parseCsv(text);
        require(rows.size() == 1 && rows[0].size() == 7 && rows[0][0] == "Ink Charts 1", "图表文件格式错误");
        auto& r = rows[0];
        return {r[1],
                r[6],
                integer(r[2], 0, 5, "图表类型无效"),
                integer(r[3], 0, 7, "配色无效"),
                integer(r[4], 0, 255, "系列设置无效"),
                integer(r[5], 0, 1, "标注设置无效")};
    }
};
int pale(int color) {
    return int(0xff000000 | ((color & 0xfcfcfc) >> 2) + 0xbfbfbf);
}
struct Charts final : Workspace, SvgDocument {
    EditText* titleBox;
    TextArea* dataBox;
    Chart design;
    Dataset data;
    Revisions history;
    vector<int> enabled;
    string issue;
    static constexpr float panel = 318;
    Charts() : Workspace("Ink Charts", 0xff6450bf) {
        titleBox = input("图表标题");
        dataBox = input<TextArea>("分类,系列一,系列二", true);
        dataBox->font_size = 15;
        titleBox->onValueChanged = CLOSURE([this](EditText*) {
            design.title = titleBox->value;
            update();
        });
        dataBox->onValueChanged = CLOSURE([this](EditText*) {
            design.source = dataBox->value;
            update();
        });
        tool("新建", [this] {
            if (discard()) load({}, {"新图表", "分类,数值\nA,20\nB,40\nC,30"});
        });
        tool("打开", [this] { browse(); });
        tool("保存设计", [this] { save(false); }, true);
        tool("导入 CSV", [this] {
            auto p = choose(L"csv");
            if (!p.empty() && discard()) importData(p);
        });
        tool("导出 SVG", [this] {
            auto p = choose(L"svg", true);
            if (!p.empty()) {
                write(p, svgText());
                notice("已导出 SVG");
            }
        });
        tool("数据标注", [this] {
            design.labels ^= 1;
            update();
        });
        tool("撤销", [this] { undo(false); });
        tool("重做", [this] { undo(true); });
        load({}, {"季度业务概览  /  各渠道订单",
                  "月份,线上,门店,合作商\n1 月,128,81,46\n2 月,165,93,60\n3 "
                  "月,149,120,75\n4 月,201,119,82\n5 月,232,148,103\n6 月,258,172,122"});
    }
    void validate() {
        issue.clear();
        enabled.clear();
        try {
            require(design.title.size() <= 512 && design.title.find_first_of("\r\n") == string::npos,
                    "标题限单行 512 字节");
            require(design.source.size() <= 1024 * 1024, "CSV 上限 1 MiB");
            data = Dataset::parse(design.source);
            for (int i = 0; i < int(data.names.size()); ++i)
                if (!(design.hidden & (1 << i))) enabled.push_back(i);
            require(!enabled.empty(), "请点击图例启用数据系列");
            if (design.type >= 4) {
                auto& values = data.series[enabled.front()];
                require(values.size() <= 20, "圆形图最多展示 20 个分类");
                require(*std::min_element(values.begin(), values.end()) >= 0 &&
                            *std::max_element(values.begin(), values.end()) > 0,
                        "圆形图需要非负数且总和大于 0");
            }
        } catch (const std::exception& e) {
            issue = e.what();
        }
        if (issue.empty())
            notice("直接编辑 CSV 实时预览    ·    点击图例切换系列    ·    "
                   "Ctrl+Shift+S 另存设计");
        else
            notice(issue, true);
    }
    void update() {
        history.record(design.encode());
        dirty = true;
        validate();
        updateTitle();
        invalidDraw();
    }
    void sync() {
        set(titleBox, design.title);
        set(dataBox, design.source);
        dataBox->revealSelection();
        validate();
    }
    void load(Path p, Chart d) {
        file = std::move(p);
        design = std::move(d);
        history.reset(design.encode());
        dirty = false;
        sync();
    }
    void importData(const Path& p) {
        auto text = read(p, 1024 * 1024);
        Dataset::parse(text);
        if (text.starts_with("\xef\xbb\xbf")) text.erase(0, 3);
        load({}, {utf(p.stem()), text});
        dirty = true;
    }
    void open(const Path& p) override {
        if (!_wcsicmp(p.extension().c_str(), L".csv"))
            importData(p);
        else
            load(p, Chart::decode(read(p)));
    }
    void undo(bool redo) {
        if (history.undo(redo)) {
            design = Chart::decode(history.current);
            dirty = true;
            sync();
        }
    }
    void save(bool as) override {
        require(issue.empty(), issue);
        auto p = as || file.empty() ? choose(L"inkchart", true) : file;
        if (p.empty()) return;
        require(_wcsicmp(p.extension().c_str(), L".csv") != 0, "请用 .inkchart 保存设计");
        saveDocument(*this, p, design.encode());
    }
    string svgText() override {
        require(issue.empty(), issue);
        VectorArt art(nullptr, 1100, 630);
        draw(art, 1100, 630);
        return art.svg();
    }
    void arrange() override {
        place(titleBox, 18, 106, panel - 36, 36);
        place(dataBox, 18, 233, panel - 36, H - 284);
    }
    int color(int i) const { return hues[(i + design.palette) % 8]; }
    void pie(VectorArt& art, float w, float h) {
        auto& values = data.series[enabled.front()];
        double sum = 0;
        for (double v : values)
            sum += v;
        float cx = w * .31f, cy = (h + 78) / 2, r = std::min(w * .255f, (h - 120) * .47f);
        double phase = -1.57079632679;
        float step = std::min(32.f, (h - 112) / values.size());
        for (int i = 0; i < int(values.size()); ++i) {
            double part = values[i] / sum, angle = part * 6.28318530718;
            int n = std::max(2, int(part * 240));
            auto pt = [&](int j, float radius) {
                auto a = phase + angle * j / n;
                return Vec2{cx + radius * float(std::cos(a)), cy + radius * float(std::sin(a))};
            };
            vector<Vec2> polygon;
            for (int j = 0; j <= n; ++j)
                polygon.push_back(pt(j, r));
            if (design.type == 5) {
                for (int j = n; j >= 0; --j)
                    polygon.push_back(pt(j, r * .6f));
            } else
                polygon.push_back({cx, cy});
            if (part) art.path(polygon, color(i));
            phase += angle;
            float y = cy + (i - (float(values.size()) - 1) / 2) * step;
            art.rect(w * .61f, y - 5, 10, 10, color(i), 2);
            art.text(w * .61f + 17, y, data.labels[i], ink, 13, w * .18f - 16);
            art.text(w * .8f, y,
                     design.labels ? format("{:.4g}   {:.1f}%", values[i], 100 * part)
                                   : format("{:.1f}%", 100 * part),
                     muted, 12, w * .19f);
        }
        if (design.type == 5) {
            art.text(cx - 22, cy - 12, "合计", muted);
            art.text(cx - 35, cy + 16, format("{:.5g}", sum), ink, 20, r * .9f);
        }
    }
    void draw(VectorArt& art, float w, float h) {
        art.rect(0, 0, w, h, paper, 9);
        art.text(25, 34, design.title, ink, 22, w - 50);
        float cell = (w - 42) / 4;
        for (int i = 0; i < int(data.names.size()); ++i) {
            float x = 24 + i % 4 * cell, y = 71 + i / 4 * 26;
            bool on = design.type >= 4 ? (!enabled.empty() && enabled[0] == i) : !(design.hidden & (1 << i));
            art.rect(x, y - 6, 12, 12, on ? color(i) : edge, 3);
            art.text(x + 19, y, data.names[i], on ? ink : muted, 13, cell - 26);
        }
        if (!issue.empty()) {
            art.text(25, 155, issue, red, 15, w - 50);
            return;
        }
        if (design.type >= 4) return pie(art, w, h);
        int count = int(data.labels.size());
        double lo = 0, hi = 0;
        for (int j = 0; j < count; ++j) {
            double pos = 0, neg = 0;
            for (int i : enabled) {
                double v = data.series[i][j];
                if (design.type == 3)
                    (v >= 0 ? pos : neg) += v;
                else {
                    pos = std::max(pos, v);
                    neg = std::min(neg, v);
                }
            }
            lo = std::min(lo, neg);
            hi = std::max(hi, pos);
        }
        if (lo == hi) hi = 1;
        double tick = std::pow(10., std::floor(std::log10((hi - lo) / 5)));
        tick *= std::ceil((hi - lo) / (tick * 5));
        lo = std::floor(lo / tick) * tick;
        hi = std::ceil(hi / tick) * tick;
        float x = 82, y = 124, bottom = h - 55, step = (w - x - 25) / count;
        auto Y = [&](double v) { return bottom - float((v - lo) / (hi - lo)) * (bottom - y); };
        for (int j = 0; j <= int(std::round((hi - lo) / tick)); ++j) {
            double v = lo + tick * j;
            if (std::abs(v) < tick * .0001) v = 0;
            art.segment(x, Y(v), w - 20, Y(v), v ? edge : muted);
            art.text(14, Y(v), format("{:.4g}", v), muted, 12, 66);
        }
        int skip = std::max(1, int(std::ceil(64 / step)));
        for (int j = 0; j < count; j += skip)
            art.text(x + (j + .5f) * step - std::min(20.f, step * .4f), bottom + 25, data.labels[j], muted,
                     12, step * skip - 4);
        vector<double> pos(count), neg(count);
        vector<vector<Vec2>> traces(enabled.size());
        for (int k = 0; k < int(enabled.size()); ++k) {
            int i = enabled[k];
            auto& points = traces[k];
            for (int j = 0; j < count; ++j) {
                double v = data.series[i][j];
                float cx = x + (j + .5f) * step;
                double a = 0;
                if (design.type == 3) {
                    auto& base = v >= 0 ? pos[j] : neg[j];
                    a = base;
                    base += v;
                }
                float cy = Y(a + v), zero = Y(a);
                if (design.type == 0 || design.type == 3) {
                    float bw = step * .75f / (design.type == 0 ? enabled.size() : 1);
                    if (design.type == 0) cx += bw * (k - (float(enabled.size()) - 1) / 2);
                    art.rect(cx - bw * .45f, std::min(cy, zero), bw * .9f, std::abs(cy - zero), color(i),
                             std::min(3.f, bw * .2f));
                }
                points.push_back({cx, cy});
            }
            if (design.type == 2) {
                auto area = points;
                area.push_back({points.back().x, Y(0)});
                area.push_back({points.front().x, Y(0)});
                art.path(area, pale(color(i)));
            }
        }
        // Draw every series outline above all area fills, even when the series
        // cross.
        for (int k = 0; k < int(enabled.size()); ++k) {
            int i = enabled[k];
            auto& points = traces[k];
            if (design.type == 1 || design.type == 2) art.path(points, color(i), 2.5f);
            for (int j = 0; j < count; ++j) {
                auto pt = points[j];
                auto v = data.series[i][j];
                if ((design.type == 1 || design.type == 2) && step >= 9)
                    art.rect(pt.x - 3, pt.y - 3, 6, 6, color(i), 3);
                if (design.labels && step >= (design.type == 0 ? 36.f * enabled.size() : 46.f) &&
                    design.type != 3)
                    art.text(pt.x - 11, pt.y + (v < 0 ? 13.f : -12.f), format("{:.4g}", v), color(i), 11, 54);
            }
        }
    }
    void paint(Canvas* c) override {
        label(c, 18, 84, "图表标题", ink, 15);
        label(c, 18, 168, "配色", muted, 13);
        for (int i = 0; i < 8; ++i) {
            if (i == design.palette) box(c, 65 + i * 30, 154, 27, 27, ink, 6);
            box(c, 68 + i * 30, 157, 21, 21, hues[i], 4);
        }
        label(c, 18, 212, "数据源  /  CSV", ink, 15);
        label(c, 18, H - 28, "首列为分类，首行为系列名", muted, 13);
        for (int i = 0; i < 6; ++i) {
            float x = panel + i * 93;
            box(c, x, 73, 84, 34, i == design.type ? accent : paper, 6);
            label(c, x + 20, 90, kinds[i], i == design.type ? paper : ink);
        }
        c->save();
        c->translate(panel, 120);
        VectorArt art(c, W - panel - 16, H - 136);
        draw(art, W - panel - 16, H - 136);
        c->restore();
        info = format("{} 分类    ·    {} 系列    ·    标注{}", data.labels.size(), data.names.size(),
                      design.labels ? "开" : "关");
    }
    void mouse(MouseEvent& e, float x, float y) override {
        if (!e.isMouseDown) return;
        if (x >= panel && x < panel + 558 && y >= 73 && y < 107) {
            design.type = int((x - panel) / 93);
            design.hidden = 0;
        } else if (x >= 64 && x < 304 && y >= 154 && y < 182)
            design.palette = int((x - 64) / 30);
        else if (x >= panel + 24 && y >= 178 && y < 230) {
            float cell = (W - panel - 58) / 4;
            int col = int((x - panel - 24) / cell), i = col + 4 * int((y - 178) / 26);
            if (col >= 4 || i >= int(data.names.size())) return;
            if (design.type >= 4)
                design.hidden = 255 ^ (1 << i);
            else
                design.hidden ^= 1 << i;
        } else
            return;
        update();
    }
    bool key(int k, bool ctrl, bool shift) override {
        if (ctrl && (k == 'Z' || k == 'Y')) {
            undo(k == 'Y' || shift);
            return true;
        }
        return false;
    }
};
} // namespace
Ref<Workspace> charts() {
    return gc::make<Charts>();
}
} // namespace studio
