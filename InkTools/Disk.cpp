#include "DiskScan.h"
#include "Async.h"
#include "Core/Clipboard.h"
#include <shlobj.h>
#include <numeric>

namespace studio {
namespace {
using namespace storage;
constexpr int teal = 0xff087b78;
constexpr int colors[] = {teal,       0xff3868c7, 0xff7559bc, 0xffb65e2d,
                          0xff16739e, 0xffb24968, 0xff407e55, 0xff596b8a};
struct Drive {
    Path path;
    Bytes capacity, free;
};
struct Tile {
    float x, y, w, h;
    int rank;
};
enum class Page { Folders, Largest, Types };
struct Disk final : Async<Report> {
    vector<Drive> drives;
    Report report;
    std::shared_ptr<Progress> progress;
    Path scanning;
    bool home = true, physical = true;
    Page page = Page::Folders;
    int current = 0, selected = -1, first = 0, driveOffset = 0;
    vector<int> order;
    vector<std::pair<std::wstring, Usage>> types;
    vector<Tile> tiles;
    ULONGLONG started = 0;
    static constexpr float rowTop = 262, rowHeight = 36;
    Disk() : Async("Ink Disk", teal) {
        tool("选择文件夹", [this] { browse(); }, true);
        tool("磁盘概览", [this] { overview(); });
        tool("重新扫描", [this] { refresh(); });
        tool("停止", [this] { stop(); });
        tool("上一级", [this] { up(); });
        tool("定位文件", [this] { locate(); });
        tool("复制路径", [this] { copy(); });
        tool("导出 CSV", [this] { save(true); });
        overview();
    }
    void idle() const { require(!task.valid(), "正在扫描，按 Esc 可停止"); }
    void overview() {
        idle();
        home = true;
        driveOffset = 0;
        drives.clear();
        auto mask = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            if (!(mask & (1u << i))) continue;
            std::wstring p = L"A:\\";
            p[0] += wchar_t(i);
            auto type = GetDriveTypeW(p.c_str());
            if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE) continue;
            ULARGE_INTEGER capacity{}, free{};
            if (GetDiskFreeSpaceExW(p.c_str(), nullptr, &capacity, &free) && capacity.QuadPart)
                drives.push_back({p, capacity.QuadPart, free.QuadPart});
        }
        notice("单击磁盘开始分析    ·    Ctrl+O 选择文件夹    ·    仅读取文件系统元数据");
    }
    void browse() override {
        idle();
        auto p = folder();
        if (!p.empty()) open(p);
    }
    void open(const Path& path) override {
        idle();
        scanning = path;
        started = GetTickCount64();
        progress = std::make_shared<Progress>();
        submit([path, state = progress] { return scan(path, *state); },
               [this](Report result) {
                   if (progress->cancel || result.entries.empty()) {
                       notice("扫描已停止，未替换原有结果");
                       return;
                   }
                   report = std::move(result);
                   file = report.root;
                   home = false;
                   types.assign(report.types.begin(), report.types.end());
                   show(Page::Folders, 0);
                   notice(format("完成  {:.1f} s    ·    跳过 {} 个重解析点、{} 个读取错误    ·    {}",
                                 (GetTickCount64() - started) / 1000., report.links, report.errors,
                                 report.deduplicated ? format("已扣除 {} 个重复硬链接的占用", report.shared)
                                                     : "未对硬链接去重"));
               });
        notice("正在分析    ·    按 Esc 或点「停止」可取消扫描");
    }
    void onWaiting() override { invalidDraw(); }
    void stop() {
        if (task.valid()) {
            progress->cancel = true;
            notice("正在停止扫描…");
        }
    }
    void cleanup() override {
        if (progress) progress->cancel = true;
        Async::cleanup();
    }
    void refresh() {
        idle();
        if (home)
            overview();
        else
            open(file);
    }
    const Usage& usage(int id) const {
        return page == Page::Types ? types[id].second : report.entries[id].usage;
    }
    Bytes sizeAt(int rank) const { return usage(order[rank]).size(physical); }
    string titleAt(int rank) const {
        auto id = order[rank];
        if (page == Page::Types) return types[id].first.empty() ? "无扩展名" : to_string(types[id].first);
        auto& e = report.entries[id];
        return (e.incomplete ? "[不完整] " : e.shared ? "[硬链接] " : string{}) + to_string(e.name);
    }
    void show(Page next, int index = 0) {
        page = next;
        current = index;
        first = 0;
        tiles.clear();
        auto& e = report.entries[index];
        if (page == Page::Largest)
            order = report.largest[physical];
        else {
            order.resize(page == Page::Types ? types.size() : e.end - e.begin);
            std::iota(order.begin(), order.end(), page == Page::Types ? 0 : e.begin);
        }
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            auto x = usage(a).size(physical), y = usage(b).size(physical);
            return x == y ? a < b : x > y;
        });
        selected = order.empty() ? -1 : 0;
    }
    void up() {
        idle();
        if (home) return;
        if (page != Page::Folders)
            show(Page::Folders);
        else if (current) {
            int old = current;
            show(Page::Folders, report.entries[old].parent);
            select(int(std::find(order.begin(), order.end(), old) - order.begin()));
        } else
            overview();
    }
    Path location() const {
        require(!home && page != Page::Types, "请先从目录或大文件列表中选择一项");
        return report.path(selected < 0 ? current : order[selected]);
    }
    void copy() {
        idle();
        Clipboard_setText(utf(location()).c_str());
        notice("已复制完整路径");
    }
    void locate() {
        idle();
        auto p = location();
        auto item = ILCreateFromPathW(p.c_str());
        require(item != nullptr, "无法定位该路径，请重新扫描");
        auto hr = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
        ILFree(item);
        require(SUCCEEDED(hr), "资源管理器无法定位该项目");
    }
    void activate() {
        if (selected < 0 || page == Page::Types) return;
        auto id = order[selected];
        if (report.entries[id].directory)
            show(Page::Folders, id);
        else
            locate();
    }
    void save(bool) override {
        idle();
        require(!home, "请先扫描目录");
        auto p = choose(L"csv", true);
        if (p.empty()) return;
        write(p, report.csvFor(order, page == Page::Types));
        notice(format("已导出当前列表，共 {} 项", order.size()));
    }
    int visibleRows() const { return std::max(1, int((H - rowTop - 65) / rowHeight)); }
    float split() const { return std::round(W * .55f); }
    void select(int rank) {
        if (order.empty()) return;
        selected = std::clamp(rank, 0, int(order.size()) - 1);
        first = std::clamp(first, std::max(0, selected - visibleRows() + 1), selected);
    }
    bool key(int k, bool ctrl, bool) override {
        if (k == VK_ESCAPE)
            stop();
        else if (k == VK_F5)
            refresh();
        else if (task.valid() || home)
            return false;
        else if (k == VK_BACK)
            up();
        else if (k == VK_RETURN)
            activate();
        else if (k == VK_UP || k == VK_DOWN)
            select(selected + (k == VK_UP ? -1 : 1));
        else if (k == VK_PRIOR || k == VK_NEXT)
            select(selected + (k == VK_PRIOR ? -1 : 1) * visibleRows());
        else if (k == VK_HOME || k == VK_END)
            select(k == VK_HOME ? 0 : int(order.size()) - 1);
        else if (ctrl && k == 'C')
            copy();
        else
            return false;
        return true;
    }
    int driveRows() const { return std::max(1, int((H - 178) / 145)); }
    void drawDrives(Canvas* c) {
        label(c, 30, 100, "磁盘空间分析", ink, 25);
        label(c, 30, 137, "选择一个磁盘查看空间分布，或从工具栏选择文件夹。", muted, 15);
        if (!file.empty()) {
            box(c, W - 188, 90, 158, 38, sky, 6);
            label(c, W - 170, 109, "返回上次分析结果  →", blue, 14);
        }
        float width = (W - 76) / 2;
        for (int i = driveOffset; i < int(drives.size()) && i < driveOffset + 2 * driveRows(); ++i) {
            auto& d = drives[i];
            auto used = d.capacity - d.free;
            float ratio = float(double(used) / d.capacity);
            float x = 30 + ((i - driveOffset) % 2) * (width + 16), y = 169 + 145.f * ((i - driveOffset) / 2);
            int color = ratio > .9f ? red : colors[i % 8];
            box(c, x, y, width, 129, paper, 10);
            c->beginPath();
            c->circle(x + 69, y + 64, 43);
            c->strokeWidth(10);
            c->strokeColorByInt32(edge);
            c->stroke();
            if (ratio > 0) {
                c->beginPath();
                for (int j = 0; j < 4; ++j)
                    c->arc(x + 69, y + 64, 43, 1.5707963f * (ratio * j - 1),
                           1.5707963f * (ratio * (j + 1) - 1), CANVAS_CW);
                c->strokeWidth(10);
                c->strokeColorByInt32(color);
                c->stroke();
            }
            label(c, x + 48, y + 64, format("{:.0f}%", 100 * ratio), color, 19);
            label(c, x + 141, y + 33, format("磁盘  {}", utf(d.path)), ink, 19);
            label(c, x + 141, y + 66, "已用  " + human(used) + "    /    " + human(d.capacity), ink, 15,
                  width - 155);
            label(c, x + 141, y + 96, "可用  " + human(d.free), muted, 14);
            label(c, x + width - 93, y + 96, "开始分析  →", color, 14);
        }
        if (drives.empty()) label(c, 30, 200, "没有可用的本地磁盘，请选择文件夹。", muted, 16);
        info = format("{} 个可用磁盘    ·    F5 刷新", drives.size());
    }
    void drawProgress(Canvas* c) {
        float x = (W - 680) / 2, y = H / 2 - 80;
        box(c, x, y, 680, 213, paper, 12);
        label(c, x + 32, y + 38, progress->cancel ? "正在停止…" : "正在分析磁盘空间", ink, 22);
        label(c, x + 32, y + 80, utf(scanning), muted, 14, 616);
        box(c, x + 32, y + 108, 616, 6, edge, 3);
        auto ms = GetTickCount64() - started;
        box(c, x + 32 + float(244 * (1 - std::cos(ms * .003))), y + 108, 128, 6, teal, 3);
        label(c, x + 32, y + 146,
              format("{} 个文件    ·    {} 个文件夹    ·    逻辑大小 {}", progress->files.load(),
                     progress->folders.load(), human(progress->bytes.load())),
              ink, 16);
        label(c, x + 32, y + 183, "可随时按 Esc 停止", muted, 13);
        info = format("扫描用时  {:.1f} 秒", ms / 1000.);
    }
    // Split the longer axis at the nearest half of the accumulated byte weight.
    void partition(Canvas* c, Tile bounds, const vector<Bytes>& sums, int lo, int hi) {
        auto [x, y, w, h, rank] = bounds;
        if (w < 3 || h < 3) return;
        Bytes total = sums[hi] - sums[lo];
        if (hi - lo == 1) {
            int color = lo == 24 ? muted : colors[lo % 8];
            if (lo != 24) {
                bounds.rank = lo;
                tiles.push_back(bounds);
            }
            float pad = lo == selected ? 4.f : 1.f;
            if (lo == selected) box(c, x, y, w, h, ink, 4);
            box(c, x + pad, y + pad, w - 2 * pad, h - 2 * pad, color, 3);
            if (w > 60 && h > 30)
                label(c, x + 10, y + 17, lo == 24 ? "其他" : titleAt(lo), paper, 14, w - 20);
            if (w > 95 && h > 55) label(c, x + 10, y + 40, human(total), paper, 13, w - 20);
            return;
        }
        int mid = lo + 1;
        while (mid < hi - 1 && sums[mid] - sums[lo] < total / 2)
            ++mid;
        if (mid > lo + 1 && (sums[mid] - sums[lo]) - (total / 2) > total / 2 - (sums[mid - 1] - sums[lo]))
            --mid;
        float ratio = float(double(sums[mid] - sums[lo]) / total);
        if (w >= h) {
            partition(c, {x, y, w * ratio, h}, sums, lo, mid);
            partition(c, {x + w * ratio, y, w * (1 - ratio), h}, sums, mid, hi);
        } else {
            partition(c, {x, y, w, h * ratio}, sums, lo, mid);
            partition(c, {x, y + h * ratio, w, h * (1 - ratio)}, sums, mid, hi);
        }
    }
    void drawReport(Canvas* c) {
        float side = split();
        auto& u = report.entries[current].usage;
        label(c, 22, 85, utf(report.path(current)), ink, 16, W - 292);
        for (int i = 0; i < 2; ++i) {
            float x = W - 246 + i * 112.f;
            bool on = physical == (i == 0);
            box(c, x, 69, 109, 32, on ? teal : paper, 5);
            label(c, x + 25, 85, i ? "逻辑大小" : "占用空间", on ? paper : muted, 14);
        }
        box(c, 18, 115, W - 36, 61, paper, 7);
        auto metric = [&](int i, string name, string value) {
            float x = 36 + i * (W - 36) / 4;
            label(c, x, 145, name, muted, 14);
            label(c, x + 76, 145, value, i == int(!physical) ? teal : ink, 18, W / 4 - 103);
        };
        metric(0, "占用空间", human(u.allocated));
        metric(1, "逻辑大小", human(u.logical));
        metric(2, "文件", std::to_string(u.files));
        metric(3, "文件夹", std::to_string(u.folders));
        for (int i = 0; i < 3; ++i) {
            float x = 18 + i * 110.f;
            bool on = i == int(page);
            label(c, x + 10, 201,
                  i == 0   ? "目录明细"
                  : i == 1 ? "大文件排行"
                           : "文件类型",
                  on ? teal : muted, 15);
            if (on) box(c, x + 6, 219, 84, 3, teal, 1);
        }
        label(c, side + 16, 201, "空间分布", ink, 16);
        label(c, side + 108, 201,
              page == Page::Largest ? "按最大的 200 个文件绘制，前 24 项单独显示"
                                    : "按大小绘制，前 24 项单独显示",
              muted, 13, W - side - 128);
        box(c, 18, 226, side - 24, H - 291, paper, 5);
        box(c, 18, 226, side - 24, 36, edge, 4);
        label(c, 32, 244, page == Page::Types ? "扩展名" : "名称", muted);
        label(c, side - 287, 244, physical ? "占用空间 ↓" : "逻辑大小 ↓", muted);
        label(c, side - 179, 244, "占比", muted);
        label(c, side - 87, 244, "文件数", muted);
        auto total = u.size(physical);
        int count = int(order.size());
        first = std::clamp(first, 0, std::max(0, count - visibleRows()));
        for (int rank = first; rank < std::min(count, first + visibleRows()); ++rank) {
            float y = rowTop + (rank - first) * rowHeight;
            auto id = order[rank];
            if (rank == selected) box(c, 18, y, side - 24, rowHeight, sky);
            bool folder = page != Page::Types && report.entries[id].directory;
            auto color = rank < 24 ? colors[rank % 8] : muted;
            box(c, 31, y + 13, 10, 10, color, 2);
            label(c, 50, y + 18, (folder ? "▸  " : string{}) + titleAt(rank), ink, 14, side - 349);
            label(c, side - 287, y + 18, human(sizeAt(rank)), ink, 13, 102);
            double ratio = total ? double(sizeAt(rank)) / total : 0;
            label(c, side - 179, y + 13, format("{:.1f}%", ratio * 100), muted, 12);
            box(c, side - 179, y + 24, 66, 4, edge, 2);
            box(c, side - 179, y + 24, float(66 * ratio), 4, color, 2);
            label(c, side - 87, y + 18, std::to_string(usage(id).files), muted, 13, 70);
        }
        if (count > visibleRows()) {
            float h = visibleRows() * rowHeight, thumb = std::max(15.f, h * visibleRows() / count);
            box(c, side - 12, rowTop + (h - thumb) * first / (count - visibleRows()), 5, thumb, muted, 2);
        }
        if (!count) label(c, 36, 295, "没有可显示的项目", muted);
        tiles.clear();
        vector<Bytes> sums{0};
        for (int i = 0; i < count && i < 24 && sizeAt(i); ++i)
            sums.push_back(sums.back() + sizeAt(i));
        Bytes area = total;
        if (page == Page::Largest) {
            area = 0;
            for (int id : order)
                area += usage(id).size(physical);
        }
        if (area > sums.back()) sums.push_back(area);
        if (area)
            partition(c, {side + 14, 226, W - side - 32, H - 292}, sums, 0, int(sums.size()) - 1);
        else
            label(c, side + 30, 297, "当前大小为零，可切换统计方式查看。", muted);
        box(c, 18, H - 58, W - 36, 49, paper, 6);
        if (selected >= 0) {
            auto& item = usage(order[selected]);
            label(c, 30, H - 34, page == Page::Types ? titleAt(selected) : utf(location()), ink, 14, W - 458);
            label(c, W - 417, H - 34,
                  "占用  " + human(item.allocated) + "     逻辑大小  " + human(item.logical), teal, 14, 380);
        }
        info = format("{} 项    ·    跳过 {}    ·    读取错误 {}", count, report.links, report.errors);
    }
    void paint(Canvas* c) override {
        if (task.valid())
            drawProgress(c);
        else if (home)
            drawDrives(c);
        else
            drawReport(c);
    }
    void mouse(MouseEvent& e, float x, float y) override {
        if (task.valid()) return;
        if (auto wheel = dynamic_cast<WheelEvent*>(&e)) {
            int d = wheel->deltaY > 0 ? -1 : 1;
            if (home)
                driveOffset = std::clamp(driveOffset + d * 2, 0,
                                         std::max(0, 2 * ((int(drives.size()) + 1) / 2 - driveRows())));
            else
                first = std::clamp(first + 3 * d, 0, std::max(0, int(order.size()) - visibleRows()));
            return;
        }
        if (e.button != 0 || (!e.isMouseDown && !e.isDblClick)) return;
        if (home) {
            if (!e.isMouseDown) return;
            if (!file.empty() && x >= W - 188 && x < W - 30 && y >= 90 && y < 128) {
                home = false;
                notice("已返回上次扫描结果    ·    F5 重新扫描");
                return;
            }
            float width = (W - 76) / 2;
            if (x < 30 || y < 169 || x >= W - 30 || y >= 169 + driveRows() * 145) return;
            int index = driveOffset + int((y - 169) / 145) * 2 + int((x - 30) / (width + 16));
            if (index < int(drives.size()) && std::fmod(x - 30, width + 16) < width &&
                std::fmod(y - 169, 145.f) < 129)
                open(drives[index].path);
            return;
        }
        if (y >= 69 && y < 101 && x >= W - 246 && x < W - 22) {
            physical = x < W - 134;
            show(page, current);
            return;
        }
        if (y >= 180 && y < 222 && x >= 18 && x < 348) {
            show(Page(int((x - 18) / 110)));
            return;
        }
        int rank = -1;
        if (x >= 18 && x < split() - 6 && y >= rowTop && y < rowTop + visibleRows() * rowHeight)
            rank = first + int((y - rowTop) / rowHeight);
        else
            for (auto t : tiles)
                if (x >= t.x && x < t.x + t.w && y >= t.y && y < t.y + t.h) rank = t.rank;
        if (rank < 0 || rank >= int(order.size())) return;
        select(rank);
        if (e.isDblClick)
            activate();
        else
            notice(page == Page::Types
                       ? "按扩展名汇总扫描范围内的所有文件"
                       : "双击进入目录或定位文件    ·    Backspace 返回    ·    Ctrl+C 复制路径");
    }
};
} // namespace
Ref<Workspace> disk() {
    return gc::make<Disk>();
}
} // namespace studio
