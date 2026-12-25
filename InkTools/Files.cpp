#include "Async.h"
#include "Core/Clipboard.h"
#include "DiskScan.h"
#include "Documents.h"
#include <set>
#include <shlobj.h>
#include <wrl/client.h>

namespace studio {
namespace {
using Microsoft::WRL::ComPtr;
struct Item {
    Path path;
    string name, date;
    uint64_t size, time;
    bool folder, link;
};
struct Pane {
    Path dir;
    vector<Item> items;
    vector<int> shown;
    std::set<int> marks;
    int first = 0, cursor = -1, anchor = -1, sort = 0;
    bool reverse = false;
    vector<Path> back, forward;
};
struct FindHandle {
    HANDLE h;
    ~FindHandle() {
        if (h != INVALID_HANDLE_VALUE) FindClose(h);
    }
};
vector<Item> listFolder(const Path& dir) {
    vector<Item> items;
    require(fs::is_directory(dir), "目录不存在或无法访问");
    WIN32_FIND_DATAW d{};
    FindHandle search{
        FindFirstFileExW((dir / L"*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, 0)};
    if (search.h == INVALID_HANDLE_VALUE) {
        require(GetLastError() == ERROR_FILE_NOT_FOUND, "无法读取目录");
        return items;
    }
    do {
        std::wstring_view name = d.cFileName;
        if (name == L"." || name == L"..") continue;
        FILETIME local{};
        SYSTEMTIME t{};
        FileTimeToLocalFileTime(&d.ftLastWriteTime, &local);
        FileTimeToSystemTime(&local, &t);
        items.push_back(
            {dir / d.cFileName, to_string(name),
             format("{:04}-{:02}-{:02} {:02}:{:02}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute),
             (uint64_t(d.nFileSizeHigh) << 32) | d.nFileSizeLow,
             (uint64_t(d.ftLastWriteTime.dwHighDateTime) << 32) | d.ftLastWriteTime.dwLowDateTime,
             bool(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY),
             bool(d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)});
    } while (FindNextFileW(search.h, &d));
    require(GetLastError() == ERROR_NO_MORE_FILES, "目录读取中断");
    return items;
}
ComPtr<IShellItem> shellItem(const Path& path) {
    ComPtr<IShellItem> item;
    winrt::check_hresult(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item)));
    return item;
}
enum class Op { Copy, Move, Delete };
struct Outcome {
    HRESULT result;
    BOOL cancelled;
};
// Shell objects stay in the worker's STA. Only paths and the owner handle cross
// threads.
Outcome transfer(HWND owner, Op op, const vector<Path>& paths, const Path& dst) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    struct Apartment {
        ~Apartment() { winrt::uninit_apartment(); }
    } apartment;
    ComPtr<IFileOperation> ops;
    winrt::check_hresult(
        CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ops)));
    winrt::check_hresult(ops->SetOwnerWindow(owner));
    winrt::check_hresult(ops->SetOperationFlags(FOFX_ADDUNDORECORD | FOF_RENAMEONCOLLISION |
                                                (op == Op::Delete ? FOFX_RECYCLEONDELETE : 0)));
    ComPtr<IShellItem> folder;
    if (op != Op::Delete) folder = shellItem(dst);
    for (auto& path : paths) {
        auto src = shellItem(path);
        if (op == Op::Delete)
            winrt::check_hresult(ops->DeleteItem(src.Get(), nullptr));
        else
            winrt::check_hresult(op == Op::Copy ? ops->CopyItem(src.Get(), folder.Get(), nullptr, nullptr)
                                                : ops->MoveItem(src.Get(), folder.Get(), nullptr, nullptr));
    }
    auto result = ops->PerformOperations();
    BOOL cancelled = FALSE;
    auto state = ops->GetAnyOperationsAborted(&cancelled);
    return {FAILED(result) ? result : state, cancelled};
}
struct Files final : Async<Outcome> {
    Pane panels[2];
    EditText *address[2], *filter[2], *name;
    int active = 0, args = 0;
    enum Mode { Browse, NewDir, Rename } mode = Browse;
    static constexpr float startY = 186, rh = 32;
    Files() : Async("Ink Files") {
        for (int i = 0; i < 2; ++i) {
            address[i] = input("输入目录，按 Enter");
            filter[i] = input("筛选文件名");
            filter[i]->onValueChanged = CLOSURE([this, i](EditText*) {
                active = i;
                rebuild(i);
            });
        }
        name = input("输入名称，按 Enter 确认");
        name->visible = false;
        tool("选目录", [this] { browse(); }, true);
        tool("上一级", [this] { up(); });
        tool("复制到对面", [this] { operate(Op::Copy); });
        tool("移动到对面", [this] { operate(Op::Move); });
        tool("新建目录", [this] { prompt(NewDir); });
        tool("重命名", [this] { prompt(Rename); });
        tool("删除", [this] { operate(Op::Delete); });
        tool("刷新", [this] { refresh(); });
        tool("复制路径", [this] { copyPaths(); });
        auto home = fs::current_path();
        for (int i = 0; i < 2; ++i)
            run([&] { go(i, home, false); });
        active = 0;
    }
    void idle() const { require(mode == Browse, "请先按 Enter 确认名称，或按 Esc 取消"); }
    bool canClose() override {
        if (!task.valid()) return true;
        notice("文件操作进行中，请等待完成或在系统进度窗口中取消", true);
        return false;
    }
    int rows() const { return std::max(1, int((H - startY - 52) / rh)); }
    void rebuild(int s) {
        auto& p = panels[s];
        p.shown.clear();
        p.marks.clear();
        p.first = 0;
        p.cursor = p.anchor = -1;
        for (int i = 0; i < int(p.items.size()); ++i)
            if (containsText(p.items[i].name, filter[s]->value)) p.shown.push_back(i);
        std::sort(p.shown.begin(), p.shown.end(), [&](int a, int b) {
            auto& x = p.items[a];
            auto& y = p.items[b];
            if (x.folder != y.folder) return x.folder;
            if (p.sort == 1 && x.time != y.time) return p.reverse ? x.time < y.time : x.time > y.time;
            if (p.sort == 2 && x.size != y.size) return p.reverse ? x.size < y.size : x.size > y.size;
            int cmp = _wcsicmp(x.path.c_str(), y.path.c_str());
            return p.reverse ? cmp > 0 : cmp < 0;
        });
        invalidDraw();
    }
    void go(int s, Path dir, bool history = true) {
        idle();
        require(!dir.empty(), "请输入目录");
        dir = fs::absolute(dir).lexically_normal();
        if (!dir.has_filename() && dir != dir.root_path()) dir = dir.parent_path();
        auto items = listFolder(dir);
        auto& p = panels[s];
        if (history && !p.dir.empty() && dir != p.dir) {
            p.back.push_back(p.dir);
            p.forward.clear();
        }
        p.dir = dir;
        p.items = std::move(items);
        active = s;
        set(address[s], utf(dir));
        set(filter[s], "");
        rebuild(s);
        notice("Tab 切换栏    ·    Ctrl / Shift 多选    ·    双击打开    ·    F5 "
               "刷新    ·    F2 重命名");
    }
    void open(const Path& p) override {
        go(std::min(args, 1), p);
        ++args;
        if (args == 2) active = 0;
    }
    void browse() override {
        idle();
        auto p = folder();
        if (!p.empty()) go(active, p);
    }
    void refresh() {
        idle();
        for (int i = 0; i < 2; ++i) {
            auto& p = panels[i];
            if (p.dir.empty()) continue;
            p.items = listFolder(p.dir);
            rebuild(i);
            set(address[i], utf(p.dir));
        }
        notice("两栏已刷新");
    }
    void up() {
        auto& p = panels[active];
        if (p.dir.has_parent_path()) go(active, p.dir.parent_path());
    }
    void history(bool next) {
        auto& p = panels[active];
        auto& stack = next ? p.forward : p.back;
        if (stack.empty()) return;
        auto old = p.dir;
        go(active, stack.back(), false);
        stack.pop_back();
        (next ? p.back : p.forward).push_back(old);
    }
    void select(int rank, bool ctrl = false, bool shift = false) {
        auto& p = panels[active];
        if (p.shown.empty()) return;
        rank = std::clamp(rank, 0, int(p.shown.size()) - 1);
        if (!ctrl) p.marks.clear();
        if (shift && p.anchor >= 0) {
            for (int i = std::min(rank, p.anchor); i <= std::max(rank, p.anchor); ++i)
                p.marks.insert(i);
        } else {
            p.anchor = rank;
            if (!ctrl || !p.marks.erase(rank)) p.marks.insert(rank);
        }
        p.cursor = rank;
        p.first = std::clamp(p.first, std::max(0, rank - rows() + 1), rank);
    }
    void enter() {
        auto& p = panels[active];
        if (p.cursor < 0) return;
        auto& item = p.items[p.shown[p.cursor]];
        if (item.folder)
            go(active, item.path);
        else
            require(INT_PTR(ShellExecuteW(hwnd(), L"open", item.path.c_str(), nullptr, p.dir.c_str(),
                                          SW_SHOWNORMAL)) > 32,
                    "未能打开文件");
    }
    void copyPaths() {
        idle();
        auto& p = panels[active];
        string text;
        for (auto rank : p.marks) {
            if (!text.empty()) text += "\r\n";
            text += utf(p.items[p.shown[rank]].path);
        }
        Clipboard_setText((text.empty() ? utf(p.dir) : text).c_str());
        notice("已复制完整路径");
    }
    void prompt(Mode m) {
        idle();
        require(!task.valid(), "请等待文件操作完成");
        auto& p = panels[active];
        require(!p.dir.empty(), "请先进入目录");
        require(m == NewDir || p.marks.size() == 1, "重命名时请选择一个项目");
        for (int i = 0; i < 2; ++i) {
            address[i]->visible = false;
            filter[i]->visible = false;
        }
        mode = m;
        name->visible = true;
        set(name, m == NewDir ? "新建文件夹" : p.items[p.shown[*p.marks.begin()]].name, true);
        invalidLayout();
        notice("按 Enter 确认，Esc 取消    ·    不覆盖同名项目");
    }
    void finish(bool apply) {
        if (apply) {
            auto& p = panels[active];
            auto& n = name->value;
            require(!n.empty() && n.back() != '.' && n.back() != ' ' &&
                        n.find_first_of("<>:\"/\\|?*\r\n\t") == n.npos,
                    "请输入有效的单个文件名");
            auto target = p.dir / Path(to_hstring(n).c_str());
            if (mode == NewDir)
                require(CreateDirectoryW(target.c_str(), nullptr), "创建失败，请检查名称和权限");
            else
                require(MoveFileW(p.items[p.shown[*p.marks.begin()]].path.c_str(), target.c_str()),
                        "重命名失败，请检查重名或权限");
        }
        for (int i = 0; i < 2; ++i)
            address[i]->visible = filter[i]->visible = true;
        mode = Browse;
        insFocus()->blur();
        name->visible = false;
        invalidLayout();
        if (apply)
            refresh();
        else
            notice("已取消");
    }
    void operate(Op op) {
        idle();
        auto& p = panels[active];
        auto& dst = panels[1 - active].dir;
        require(!p.marks.empty(), "请先选择项目");
        require(!task.valid(), "请等待文件操作完成");
        vector<Path> paths;
        if (op != Op::Delete)
            require(!dst.empty() && !fs::equivalent(p.dir, dst), "请在另一栏选择不同的目标目录");
        for (int rank : p.marks) {
            const auto& item = p.items[p.shown[rank]];
            paths.push_back(item.path);
            if (op == Op::Delete) continue;
            require(!fs::exists(fs::symlink_status(dst / item.path.filename())), "目标已存在：" + item.name);
            if (item.folder) {
                auto base = fs::canonical(dst);
                for (;;) {
                    require(!fs::equivalent(item.path, base), "目标不能位于源目录内");
                    if (base == base.root_path()) break;
                    base = base.parent_path();
                }
            }
        }
        if (op != Op::Copy) {
            auto action =
                op == Op::Delete ? "删除（请求移入回收站，部分卷可能永久删除）" : "移动到 " + utf(dst);
            auto msg = format("{}\n\n来自 {} 的 {} 个项目，首项：{}\n确认继续？", action, utf(p.dir),
                              p.marks.size(), p.items[p.shown[*p.marks.begin()]].name);
            if (MessageBoxW(hwnd(), to_hstring(msg).c_str(), L"Ink Files",
                            MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) != IDYES)
                return;
        }
        notice(format("正在处理 {} 个项目，可在系统进度窗口取消", paths.size()));
        submit(
            [owner = hwnd(), op, paths = std::move(paths), dst] { return transfer(owner, op, paths, dst); },
            [this](Outcome out) {
                refresh();
                winrt::check_hresult(out.result);
                notice(out.cancelled ? "操作取消或部分未完成" : "文件操作完成", out.cancelled);
            });
    }
    void arrange() override {
        for (int s = 0; s < 2; ++s) {
            float x = 14 + s * W / 2;
            place(address[s], x + 100, 71, W / 2 - 128, 35);
            place(filter[s], x + W / 2 - 216, 113, 188, 32);
        }
        place(name, W / 2 - 200, H / 2, 400, 38);
    }
    void paint(Canvas* c) override {
        for (int s = 0; s < 2; ++s) {
            float x = 14 + s * W / 2, w = W / 2 - 28;
            auto& p = panels[s];
            for (int j = 0; j < 3; ++j) {
                box(c, x + j * 32, 72, 29, 33, paper, 5);
                label(c, x + 6 + j * 32, 88, j == 0 ? "←" : j == 1 ? "→" : "↑", blue, 17);
            }
            box(c, x, 113, w, H - 124, paper, 7);
            label(c, x + 11, 129,
                  format("{}栏   {} 项    已选 {}", s ? "右" : "左", p.shown.size(), p.marks.size()),
                  active == s ? blue : muted, 14, w - 205);
            box(c, x, 151, w, 34, s == active ? sky : edge, 4);
            for (int j = 0; j < 3; ++j)
                label(c,
                      x + (j == 0   ? 14
                           : j == 1 ? w - 243
                                    : w - 103),
                      168,
                      string(j == 0   ? "名称"
                             : j == 1 ? "修改时间"
                                      : "大小") +
                          (j == p.sort ? ((j == 0) != p.reverse ? " ↑" : " ↓") : ""),
                      ink, 13);
            int count = int(p.shown.size());
            p.first = std::clamp(p.first, 0, std::max(0, count - rows()));
            for (int r = 0; r < rows() && p.first + r < count; ++r) {
                int i = p.first + r;
                auto& item = p.items[p.shown[i]];
                float y = startY + r * rh;
                if (p.marks.contains(i)) box(c, x + 3, y, w - 10, rh, s == active ? sky : edge, 4);
                if (item.folder) {
                    box(c, x + 13, y + 9, 9, 5, 0xffd89626, 2);
                    box(c, x + 13, y + 12, 18, 12, 0xffefaf38, 2);
                } else {
                    box(c, x + 15, y + 8, 13, 17, 0xffb9cbe7, 2);
                    box(c, x + 18, y + 13, 7, 2, paper);
                    box(c, x + 18, y + 17, 7, 2, paper);
                }
                label(c, x + 40, y + 16, item.name, item.folder ? blue : ink, 14, w - 290);
                label(c, x + w - 243, y + 16, item.date, muted, 12, 135);
                label(c, x + w - 103, y + 16,
                      item.link     ? "链接"
                      : item.folder ? "文件夹"
                                    : storage::human(item.size),
                      muted, 12, 92);
            }
            if (!count) label(c, x + 16, startY + 30, "没有项目", muted);
            scrollBar(c, x + w - 6, startY, H - startY - 54, count, rows(), p.first);
            label(c, x + 12, H - 31, p.cursor < 0 ? utf(p.dir) : p.items[p.shown[p.cursor]].name, muted, 13,
                  w - 23);
        }
        if (mode != Browse) {
            box(c, 0, top, W, H - top, 0x70203146);
            box(c, W / 2 - 226, H / 2 - 62, 452, 155, paper, 12);
            label(c, W / 2 - 200, H / 2 - 30, mode == NewDir ? "新建文件夹" : "重命名", ink, 19);
            label(c, W / 2 - 200, H / 2 + 64, "Enter 确认    ·    Esc 取消", muted);
        }
        info = task.valid() ? "正在执行文件操作…"
               : active     ? "当前右栏    ·    目标 ← 左栏"
                            : "当前左栏    ·    目标 → 右栏";
    }
    void onEvent(Event* evt) override {
        if (auto e = dynamic_cast<MouseEvent*>(evt); e && e->isMouseDown && e->isCapture && mode == Browse)
            for (int i = 0; i < 2; ++i)
                if (e->target == address[i] || e->target == filter[i]) active = i;
        Workspace::onEvent(evt);
    }
    void mouse(MouseEvent& e, float x, float y) override {
        if (mode != Browse) return;
        int s = x >= W / 2;
        auto& p = panels[s];
        if (auto wheel = dynamic_cast<WheelEvent*>(&e)) {
            p.first = std::clamp(p.first + (wheel->deltaY > 0 ? -3 : 3), 0,
                                 std::max(0, int(p.shown.size()) - rows()));
            return;
        }
        if (e.button != 0 || (!e.isMouseDown && !e.isDblClick) || y < top) return;
        active = s;
        x -= 14 + s * W / 2;
        if (e.isMouseDown && y >= 71 && y < 106 && x >= 0 && x < 96) {
            if (x >= 64)
                up();
            else
                history(x >= 32);
            return;
        }
        if (e.isMouseDown && y >= 151 && y < 185) {
            int col = x >= W / 2 - 131 ? 2 : x >= W / 2 - 271 ? 1 : 0;
            p.reverse = col == p.sort && !p.reverse;
            p.sort = col;
            rebuild(s);
            return;
        }
        int rank = p.first + int((y - startY) / rh);
        if (y >= startY && y < startY + rows() * rh && rank < int(p.shown.size())) {
            if (e.isDblClick && !e.ctrl && !e.shift) {
                select(rank);
                enter();
            } else if (e.isMouseDown)
                select(rank, e.ctrl, e.shift);
        }
    }
    bool key(int k, bool ctrl, bool shift) override {
        if (mode != Browse) {
            if (k == VK_ESCAPE || k == VK_RETURN) {
                finish(k == VK_RETURN);
                return true;
            }
            return false;
        }
        auto& p = panels[active];
        if (ctrl && k == 'L')
            set(address[active], utf(p.dir), true);
        else if (ctrl && k == 'F')
            set(filter[active], filter[active]->value, true);
        else if (k == VK_TAB) {
            insFocus()->blur();
            active = 1 - active;
        } else if (k == VK_ESCAPE) {
            insFocus()->blur();
            set(address[active], utf(p.dir));
            set(filter[active], "");
            rebuild(active);
        } else if (insFocus()->getFocusNode()) {
            if (k != VK_RETURN) return false;
            for (int i = 0; i < 2; ++i)
                if (insFocus()->isFocus(address[i])) go(i, Path(to_hstring(address[i]->value).c_str()));
            insFocus()->blur();
        } else if (k == VK_BACK)
            up();
        else if (k == VK_RETURN)
            enter();
        else if (k == VK_F5)
            refresh();
        else if (k == VK_F2)
            prompt(Rename);
        else if (k == VK_F7)
            prompt(NewDir);
        else if (k == VK_DELETE)
            operate(Op::Delete);
        else if (k == VK_F6)
            operate(Op::Move);
        else if (ctrl && k == 'C')
            copyPaths();
        else if (ctrl && k == 'A') {
            for (int i = 0; i < int(p.shown.size()); ++i)
                p.marks.insert(i);
        } else if (k == VK_UP || k == VK_DOWN)
            select(p.cursor + (k == VK_UP ? -1 : 1), false, shift);
        else if (k == VK_HOME || k == VK_END)
            select(k == VK_HOME ? 0 : int(p.shown.size()) - 1);
        else
            return false;
        return true;
    }
};
} // namespace
Ref<Workspace> files() {
    return gc::make<Files>();
}
} // namespace studio
