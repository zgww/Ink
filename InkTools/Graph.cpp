#include "Graph.h"
#include "Async.h"
#include "Core/Clipboard.h"
#include <sstream>
namespace studio {
void layoutGraph(vector<Commit>& commits) {
    vector<string> lanes;
    for (auto& item : commits) {
        auto it = std::find(lanes.begin(), lanes.end(), item.hash);
        item.lane = int(it - lanes.begin());
        if (it == lanes.end()) lanes.push_back(item.hash);
        vector<string> next = lanes;
        next.erase(next.begin() + item.lane);
        int k = item.lane;
        for (auto& p : item.parents)
            if (std::find(next.begin(), next.end(), p) == next.end()) next.insert(next.begin() + k++, p);
        auto index = [&](auto& h) { return int(std::find(next.begin(), next.end(), h) - next.begin()); };
        item.edges.clear();
        for (int j = 0; j < int(lanes.size()); ++j)
            if (j != item.lane) item.edges.emplace_back(j, index(lanes[j]));
        for (auto& h : item.parents)
            item.edges.emplace_back(item.lane, index(h));
        lanes = std::move(next);
    }
}
namespace {
struct Handle {
    HANDLE h{};
    void close() {
        if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
        h = nullptr;
    }
    ~Handle() { close(); }
};
Path gitPath() {
    std::wstring path(32768, 0);
    auto n = GetEnvironmentVariableW(L"PATH", path.data(), DWORD(path.size()));
    require(n && n < path.size(), "无法获取 PATH");
    path.resize(n);
    std::wistringstream paths(path);
    std::wstring dir;
    while (std::getline(paths, dir, L';')) {
        std::erase(dir, L'"');
        auto exe = Path(dir) / L"git.exe";
        std::error_code error;
        if (exe.is_absolute() && fs::is_regular_file(exe, error)) return exe;
    }
    throw std::runtime_error("未找到 git.exe，请将 Git for Windows 加入 PATH");
}
vector<Commit> log(const Path& repo) {
    auto exe = gitPath();
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    Handle in, out;
    require(CreatePipe(&in.h, &out.h, &sa, 0) && SetHandleInformation(in.h, HANDLE_FLAG_INHERIT, 0),
            "创建 Git 输出管道失败");
    Handle null{CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                            OPEN_EXISTING, 0, nullptr)};
    STARTUPINFOW si{sizeof(si)};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = out.h;
    si.hStdError = si.hStdInput = null.h;
    PROCESS_INFORMATION pi{};
    std::wstring args = L"git --no-pager --no-optional-locks log --all --topo-order --max-count=2500 "
                        L"--date=short --encoding=UTF-8 --no-show-signature --decorate=short "
                        L"--format=%H%x00%P%x00%an%x00%ad%x00%D%x00%s%x00";
    require(CreateProcessW(exe.c_str(), args.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                           repo.c_str(), &si, &pi),
            "Git 启动失败");
    Handle process{pi.hProcess};
    CloseHandle(pi.hThread);
    out.close();
    string data;
    auto deadline = GetTickCount64() + 12000;
    for (;;) {
        if (data.size() > 16 * 1024 * 1024 || GetTickCount64() > deadline) {
            TerminateProcess(process.h, 1);
            throw std::runtime_error("Git 读取超时或输出过大");
        }
        DWORD n{};
        if (!PeekNamedPipe(in.h, nullptr, 0, nullptr, &n, nullptr)) break;
        if (!n) {
            if (WaitForSingleObject(process.h, 10) == WAIT_OBJECT_0) {
                if (!PeekNamedPipe(in.h, nullptr, 0, nullptr, &n, nullptr) || !n) break;
            }
            continue;
        }
        char buf[16384];
        if (!ReadFile(in.h, buf, std::min<DWORD>(n, sizeof(buf)), &n, nullptr)) break;
        data.append(buf, n);
    }
    DWORD rc{};
    WaitForSingleObject(process.h, 1000);
    GetExitCodeProcess(process.h, &rc);
    require(rc == 0, "Git 无法读取该目录，请确认它是可访问的本地仓库");
    vector<Commit> result;
    size_t pos = 0;
    auto field = [&] {
        auto end = data.find('\0', pos);
        require(end != data.npos, "Git 输出不完整");
        auto text = data.substr(pos, end - pos);
        pos = end + 1;
        return text;
    };
    while ((pos = data.find_first_not_of("\n\r", pos)) != data.npos) {
        Commit item;
        item.hash = field();
        std::istringstream parents(field());
        string p;
        while (parents >> p)
            item.parents.push_back(p);
        item.author = field();
        item.date = field();
        item.refs = field();
        item.subject = field();
        result.push_back(std::move(item));
    }
    layoutGraph(result);
    return result;
}
struct Graph final : Async<vector<Commit>> {
    vector<Commit> commits;
    int first = 0, selected = 0;
    float gutter = 110;
    EditText* search;
    Graph() : Async("Ink Git GraphView", 0xffb4512d) {
        search = input("搜索提交、作者、分支或哈希");
        tool("打开仓库", [this] { browse(); }, true);
        tool("刷新", [this] { open(file.empty() ? fs::current_path() : file); });
        tool("下一匹配", [this] { find(); });
        tool("复制哈希", [this] {
            if (!commits.empty()) {
                Clipboard_setText(commits[selected].hash.c_str());
                notice("已复制提交哈希");
            }
        });
        tool("定位父提交", [this] {
            require(!commits.empty() && !commits[selected].parents.empty(), "当前提交没有父提交");
            auto id = commits[selected].parents.front();
            for (int i = 0; i < int(commits.size()); ++i)
                if (commits[i].hash == id) {
                    reveal(i);
                    return;
                }
            notice("父提交超出当前历史范围");
        });
        notice("选择本地仓库，或点刷新读取当前工作目录");
    }
    void browse() override {
        auto p = folder();
        if (!p.empty()) open(p);
    }
    void open(const Path& p) override {
        submit([p] { return log(p); },
               [this, p](vector<Commit> result) {
                   file = p;
                   commits = std::move(result);
                   selected = first = 0;
                   gutter = 104;
                   for (auto& c : commits)
                       gutter = std::max(gutter, std::min(290.f, 58 + 20.f * c.lane));
                   notice(format("已载入 {} 条提交    ·    所有分支    ·    最多 2500 条", commits.size()));
               });
        notice("正在读取本地仓库…");
    }
    void reveal(int i) {
        selected = i;
        first = std::max(0, i - 3);
    }
    void find() {
        string term = search->value;
        for (int k = 1; k <= int(commits.size()); ++k) {
            int i = (selected + k) % commits.size();
            auto& v = commits[i];
            if ((v.author + " " + v.subject + " " + v.refs + " " + v.hash).find(term) != string::npos) {
                reveal(i);
                notice("已定位匹配提交");
                return;
            }
        }
        notice("无匹配提交", true);
    }
    bool key(int k, bool, bool) override {
        if (k == VK_RETURN)
            find();
        else if (k == VK_F5)
            open(file.empty() ? fs::current_path() : file);
        else if ((k == VK_UP || k == VK_DOWN) && !commits.empty())
            reveal(std::clamp(selected + (k == VK_UP ? -1 : 1), 0, int(commits.size()) - 1));
        else
            return false;
        return true;
    }
    void arrange() override { place(search, W - 339, 68, 326, 36); }
    void paint(Canvas* c) override {
        label(c, 18, 86, file.empty() ? "本地 Git 历史" : utf(file), ink, 15, W - 370);
        box(c, 0, 112, W, 34, edge);
        label(c, 16, 129, "分支图", muted);
        label(c, gutter, 129, "提交说明", muted);
        label(c, W - 396, 129, "作者", muted);
        label(c, W - 236, 129, "日期", muted);
        label(c, W - 104, 129, "提交", muted);
        if (commits.empty()) {
            label(c, 40, 206, task.valid() ? "正在加载…" : "没有提交。点击「打开仓库」选择项目所在目录。",
                  muted, 16);
            return;
        }
        constexpr int palette[] = {blue, green, 0xff9850d5, red, 0xffbb6713};
        constexpr float h = 44;
        box(c, 0, 146, W, H - 146, paper);
        c->save();
        c->intersectScissor(0, 146, W, H - 252);
        for (int i = first; i < int(commits.size()); ++i) {
            float y = 146 + (i - first) * h;
            if (y >= H - 100) break;
            if (i == selected) box(c, 0, y, W, h, sky);
            line(c, gutter, y, W, y, edge);
        }
        for (int i = std::max(0, first - 1); i < int(commits.size()); ++i) {
            float y = 168 + (i - first) * h;
            if (y >= H - 68) break;
            auto& v = commits[i];
            auto x = [&](int lane) { return std::min(gutter - 18, 29 + 20.f * lane); };
            for (auto [a, b] : v.edges)
                line(c, x(a), y, x(b), y + h, palette[std::max(a, b) % 5], 2);
            c->beginPath();
            c->circle(x(v.lane), y, 6);
            c->fillColorByInt32(palette[v.lane % 5]);
            c->fill();
            float left = gutter;
            if (!v.refs.empty()) {
                box(c, gutter, y - 13, 176, 26, 0xffe4f5ef, 4);
                label(c, gutter + 6, y, v.refs, green, 12, 164);
                left += 184;
            }
            label(c, left, y, v.subject, ink, 14, W - left - 409);
            label(c, W - 396, y, v.author, muted, 14, 148);
            label(c, W - 236, y, v.date, muted, 14, 126, true);
            label(c, W - 104, y, v.hash.substr(0, 8), accent, 14, 0, true);
        }
        c->restore();
        auto& item = commits[selected];
        string parents;
        for (auto& p : item.parents)
            parents += p.substr(0, 10) + "   ";
        box(c, 0, H - 106, W, 106, fog);
        label(c, 18, H - 84, item.subject, ink, 16, W - 36);
        label(c, 18, H - 53, item.hash + "    " + item.refs, green, 14, W - 36, true);
        label(c, 18, H - 23, "父提交    " + (parents.empty() ? "无" : parents), muted, 13, W - 36);
        info = format("{} / {}    ·    只读", selected + 1, commits.size());
    }
    void mouse(MouseEvent& e, float, float y) override {
        if (auto w = dynamic_cast<WheelEvent*>(&e))
            first = std::clamp(first + (w->deltaY > 0 ? -3 : 3), 0, std::max(0, int(commits.size()) - 1));
        int i = first + int((y - 146) / 44);
        if (e.isMouseDown && y >= 146 && y < H - 106 && i < int(commits.size())) selected = i;
    }
};
} // namespace
Ref<Workspace> graph() {
    return gc::make<Graph>();
}
} // namespace studio
