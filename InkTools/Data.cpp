#include "Data.h"
#include "Core/Clipboard.h"
#include <winsqlite/winsqlite3.h>
#include <charconv>
#include <set>

namespace studio {
constexpr int maxRows = 10000, maxCols = 256;
Table parseCsv(const string& s) {
    Table data;
    Row row;
    string field;
    bool quoted = false, closed = false;
    auto finish = [&] {
        require(row.size() < maxCols, "超过 256 列");
        row.push_back(std::move(field));
        field.clear();
        closed = false;
    };
    auto end = [&] {
        require(data.size() < maxRows, "超过 10000 行");
        finish();
        data.push_back(std::move(row));
        row.clear();
    };
    for (size_t i = s.starts_with("\xef\xbb\xbf") ? 3 : 0; i < s.size(); ++i) {
        char ch = s[i];
        if (quoted) {
            if (ch != '"')
                field += ch;
            else if (s[i + 1] == '"') {
                field += '"';
                ++i;
            } else {
                quoted = false;
                closed = true;
            }
        } else if (ch == ',')
            finish();
        else if (ch == '\r' || ch == '\n') {
            if (ch == '\r' && s[i + 1] == '\n') ++i;
            end();
        } else if (!closed && ch == '"' && field.empty())
            quoted = true;
        else {
            require(!closed && ch != '"', "CSV 引号格式不正确");
            field += ch;
        }
    }
    require(!quoted, "CSV 引号未闭合");
    if (!row.empty() || !field.empty() || closed) end();
    return data;
}
string csv(const Table& data) {
    string out = "\xef\xbb\xbf";
    for (auto& row : data) {
        bool first = true;
        for (auto& v : row) {
            if (!first) out += ',';
            first = false;
            out += '"';
            for (char c : v) {
                if (c == '"') out += c;
                out += c;
            }
            out += '"';
        }
        out += "\r\n";
    }
    return out;
}
namespace {
string column(int i) {
    string s;
    for (++i; i; i = (i - 1) / 26)
        s.insert(s.begin(), char('A' + (i - 1) % 26));
    return s;
}
string raw(const Table& t, int r, int c) {
    return r < int(t.size()) && c < int(t[r].size()) ? t[r][c] : "";
}
struct Calculator {
    const Table& t;
    std::set<std::pair<int, int>> visiting;
    std::map<std::pair<int, int>, double> cache;
    int budget = 100000, depth = 0;
    struct Parser {
        Calculator& calc;
        std::string_view s;
        void spaces() {
            while (!s.empty() && s.front() == ' ')
                s.remove_prefix(1);
        }
        bool take(char c) {
            spaces();
            if (!s.starts_with(c)) return false;
            s.remove_prefix(1);
            return true;
        }
        std::pair<int, int> ref() {
            spaces();
            int col = 0, r = 0;
            while (!s.empty() && s.front() >= 'A' && s.front() <= 'Z') {
                col = col * 26 + s.front() - 'A' + 1;
                s.remove_prefix(1);
                require(col <= maxCols, "#REF!");
            }
            auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), r);
            require(col > 0 && ec == std::errc{} && r > 0 && r <= maxRows, "#REF!");
            s.remove_prefix(p - s.data());
            return {r - 1, col - 1};
        }
        double factor() {
            require(++calc.depth <= 100, "#DEPTH!");
            double n = 0;
            if (take('-'))
                n = -factor();
            else if (take('+'))
                n = factor();
            else if (take('(')) {
                n = expression();
                require(take(')'), "#ERROR!");
            } else if (s.starts_with("SUM(") || s.starts_with("AVERAGE(")) {
                bool avg = s.front() == 'A';
                s.remove_prefix(avg ? 8 : 4);
                auto [a, b] = ref();
                require(take(':'), "#ERROR!");
                auto [r, c] = ref();
                require(take(')') && r >= a && c >= b, "#REF!");
                int count = 0;
                for (int y = a; y <= r; ++y)
                    for (int x = b; x <= c; ++x) {
                        require(--calc.budget >= 0, "#LIMIT!");
                        auto cell = raw(calc.t, y, x);
                        if (cell.empty()) continue;
                        // Range functions skip text labels, including column headers.
                        if (!cell.starts_with('=')) {
                            double value{};
                            auto [end, ec] = std::from_chars(cell.data(), cell.data() + cell.size(), value);
                            if (ec != std::errc{} || end != cell.data() + cell.size()) continue;
                        }
                        n += calc.eval(y, x);
                        ++count;
                    }
                if (avg) {
                    require(count > 0, "#DIV/0!");
                    n /= count;
                }
            } else if (!s.empty() && s.front() >= 'A' && s.front() <= 'Z') {
                auto [r, c] = ref();
                n = calc.eval(r, c);
            } else {
                auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
                require(ec == std::errc{}, "#VALUE!");
                s.remove_prefix(p - s.data());
            }
            --calc.depth;
            return n;
        }
        double term() {
            double n = factor();
            for (;;) {
                if (take('*'))
                    n *= factor();
                else if (take('/')) {
                    double d = factor();
                    require(d != 0, "#DIV/0!");
                    n /= d;
                } else
                    return n;
            }
        }
        double expression() {
            double n = term();
            for (;;) {
                if (take('+'))
                    n += term();
                else if (take('-'))
                    n -= term();
                else
                    return n;
            }
        }
    };
    double eval(int r, int c) {
        auto id = std::pair{r, c};
        if (cache.contains(id)) return cache.at(id);
        require(visiting.insert(id).second, "#CYCLE!");
        string s = raw(t, r, c);
        double n = 0;
        if (s.starts_with('=')) {
            for (char& ch : s)
                if (ch >= 'a' && ch <= 'z') ch -= 32;
            Parser p{*this, std::string_view(s).substr(1)};
            n = p.expression();
            p.spaces();
            require(p.s.empty(), "#ERROR!");
        } else if (!s.empty()) {
            auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
            require(ec == std::errc{} && p == s.data() + s.size(), "#VALUE!");
        }
        require(std::isfinite(n), "#NUM!");
        visiting.erase(id);
        return cache[id] = n;
    }
};
} // namespace
string calculate(const Table& t, int r, int c) {
    auto v = raw(t, r, c);
    if (!v.starts_with('=')) return v;
    try {
        return format("{:.12g}", Calculator{t}.eval(r, c));
    } catch (const std::runtime_error& e) {
        return e.what();
    }
}
namespace {
struct Grid : Workspace {
    using Workspace::Workspace;
    Table data;
    Row headers;
    int row = 0, col = 0, first = 0, left = 0;
    float gx = 0, gy = 112, cw = 136;
    static constexpr float rh = 32;
    virtual int rowCount() { return int(data.size()); }
    virtual int colCount() { return int(headers.size()); }
    virtual string display(int r, int c) { return raw(data, r, c); }
    int across() { return std::max(1, int((W - gx - 60) / cw)); }
    int down() { return std::max(1, int((H - gy) / rh) - 1); }
    void reset() { first = left = row = col = 0; }
    void reveal() {
        first = std::clamp(first, row - down() + 1, row);
        left = std::clamp(left, col - across() + 1, col);
    }
    void grid(Canvas* c) {
        box(c, gx, gy, W - gx, H - gy, paper);
        box(c, gx, gy, W - gx, rh, edge);
        box(c, gx, gy, 58, H - gy, edge);
        label(c, gx + 16, gy + 16, "#", muted);
        for (int j = left; j < colCount() && j <= left + across(); ++j) {
            float x = gx + 58 + (j - left) * cw;
            label(c, x + 10, gy + 16, headers.empty() ? column(j) : headers[j], j == col ? accent : ink, 14,
                  cw - 16);
            line(c, x, gy, x, H, edge);
        }
        for (int i = first; i < rowCount() && i <= first + down(); ++i) {
            float y = gy + rh * (1 + i - first);
            line(c, gx + 58, y, W, y, edge);
            label(c, gx + 8, y + 16, std::to_string(i + 1), i == row ? accent : muted, 13, 48);
            for (int j = left; j < colCount() && j <= left + across(); ++j) {
                float x = gx + 58 + (j - left) * cw;
                if (i == row && j == col) {
                    box(c, x, y, cw, rh, accent);
                    box(c, x + 2, y + 2, cw - 4, rh - 4, sky);
                }
                auto s = display(i, j);
                for (char& a : s)
                    if (a == '\n' || a == '\r') a = ' ';
                label(c, x + 9, y + 16, s, s.starts_with('#') ? red : ink, 14, cw - 14);
            }
        }
    }
    bool point(MouseEvent& e, float x, float y) {
        if (auto w = dynamic_cast<WheelEvent*>(&e)) {
            int d = w->deltaY < 0 ? 1 : -1;
            if (w->shift)
                left = std::clamp(left + d, 0, std::max(0, colCount() - across()));
            else
                first = std::clamp(first + d * 3, 0, std::max(0, rowCount() - down()));
        } else if ((e.isMouseDown || e.isDblClick) && x >= gx + 58 && y >= gy + rh) {
            int i = first + int((y - gy) / rh) - 1, j = left + int((x - gx - 58) / cw);
            if (i < rowCount() && j < colCount()) {
                row = i;
                col = j;
                return true;
            }
        }
        return false;
    }
};
struct Sheet final : Grid {
    EditText* formula;
    struct Change {
        int r, c;
        string before, after;
    };
    std::deque<Change> history, redo;
    std::map<std::pair<int, int>, string> results;
    Sheet() : Grid("Ink Spreadsheet", green) {
        formula = input("输入值或公式，如 =SUM(B2:B6) ，按 Enter 下移", true);
        formula->onValueChanged = CLOSURE([this](EditText*) { update(formula->value); });
        tool("新建", [this] {
            if (discard()) init({}, {});
        });
        tool("打开 CSV", [this] { browse(); });
        tool("保存", [this] { save(false); }, true);
        tool("另存为", [this] { save(true); });
        tool("撤销", [this] { undo(false); });
        tool("重做", [this] { undo(true); });
        tool("求和", [this] {
            require(row > 0, "请先选择数据下方的单元格");
            auto a = column(col);
            update(format("=SUM({}1:{}{})", a, a, row));
            sync();
        });
        init({}, {{"项目", "数量", "单价", "合计"},
                  {"笔记本", "8", "12.5", "=B2*C2"},
                  {"铅笔", "20", "2", "=B3*C3"},
                  {"总计", "", "", "=SUM(D2:D3)"}});
    }
    int rowCount() override { return maxRows; }
    int colCount() override { return maxCols; }
    string display(int r, int c) override {
        auto v = raw(data, r, c);
        if (!v.starts_with('=')) return v;
        auto& value = results[{r, c}];
        if (value.empty()) value = calculate(data, r, c);
        return value;
    }
    void sync() { set(formula, raw(data, row, col)); }
    void init(Path p, Table t) {
        file = p;
        data = std::move(t);
        reset();
        results.clear();
        history.clear();
        redo.clear();
        dirty = false;
        sync();
        notice("点击单元格编辑    ·    方向键移动    ·    Shift+滚轮 横向浏览    ·    CSV 保留公式");
    }
    void open(const Path& p) override { init(p, parseCsv(read(p))); }
    void save(bool as) override {
        auto p = as || file.empty() ? choose(L"csv", true) : file;
        if (p.empty()) return;
        auto text = csv(data);
        require(text.size() <= 8 * 1024 * 1024, "CSV 超过 8 MB，请减少数据量");
        write(p, text);
        file = p;
        dirty = false;
        notice("已保存 UTF-8 CSV（保留公式）");
    }
    void update(const string& s, bool record = true) {
        if (record) {
            history.push_back({row, col, raw(data, row, col), s});
            if (history.size() > 200) history.pop_front();
            redo.clear();
        }
        if (row >= int(data.size())) data.resize(row + 1);
        if (col >= int(data[row].size())) data[row].resize(col + 1);
        data[row][col] = s;
        dirty = true;
        results.clear();
        updateTitle();
        invalidDraw();
    }
    void undo(bool forward) {
        auto& source = forward ? redo : history;
        if (source.empty()) return;
        auto v = std::move(source.back());
        source.pop_back();
        row = v.r;
        col = v.c;
        update(forward ? v.after : v.before, false);
        (forward ? history : redo).push_back(std::move(v));
        reveal();
        sync();
    }
    void arrange() override { place(formula, 105, 68, W - 116, 36); }
    void paint(Canvas* c) override {
        auto address = column(col) + std::to_string(row + 1);
        label(c, 16, 86, address, green, 16);
        label(c, 77, 86, "fx", muted, 15, 0, true);
        grid(c);
        info = address + "    ·    " + display(row, col);
    }
    void mouse(MouseEvent& e, float x, float y) override {
        if (point(e, x, y)) set(formula, raw(data, row, col), true);
    }
    bool key(int k, bool ctrl, bool shift) override {
        if (ctrl && (k == 'Z' || k == 'Y')) {
            undo(k == 'Y');
            return true;
        }
        if (k == VK_F2) {
            insFocus()->focus(formula);
            formula->selection.set_collapse_pos(INT_MAX);
            return true;
        }
        if (k == VK_RETURN || k == VK_DOWN || k == VK_UP)
            row = std::clamp(row + (k == VK_UP || (k == VK_RETURN && shift) ? -1 : 1), 0, maxRows - 1);
        else if (k == VK_TAB || ((k == VK_LEFT || k == VK_RIGHT) &&
                                 (formula->selection.is_range() || formula->value.empty() || ctrl)))
            col = std::clamp(col + (k == VK_LEFT || shift ? -1 : 1), 0, maxCols - 1);
        else
            return false;
        reveal();
        set(formula, raw(data, row, col), true);
        return true;
    }
};

using Connection = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
struct Result {
    Row headers;
    Table rows;
    bool truncated = false;
};
Result query(sqlite3* db, const string& sql, bool permit) {
    sqlite3_stmt* ptr{};
    const char* end{};
    int rc = sqlite3_prepare_v2(db, sql.c_str(), -1, &ptr, &end);
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(ptr, sqlite3_finalize);
    require(rc == SQLITE_OK, sqlite3_errmsg(db));
    require(ptr, "请输入 SQL 语句");
    require(std::string_view(end).find_first_not_of(" \t\r\n") == string::npos, "每次只执行一条 SQL 语句");
    require(permit || sqlite3_stmt_readonly(ptr), "请先启用写入");
    Result result;
    int cols = sqlite3_column_count(ptr);
    require(cols <= 256, "请减少查询列数（最多 256 列）");
    for (int i = 0; i < cols; ++i)
        result.headers.emplace_back(sqlite3_column_name(ptr, i));
    size_t bytes = 0;
    while ((rc = sqlite3_step(ptr)) == SQLITE_ROW) {
        if (result.rows.size() == 5000 || bytes > 16 * 1024 * 1024) {
            result.truncated = true;
            break;
        }
        Row row;
        for (int j = 0; j < cols; ++j) {
            int type = sqlite3_column_type(ptr, j);
            if (type == SQLITE_NULL)
                row.emplace_back("NULL");
            else if (type == SQLITE_BLOB)
                row.push_back(format("[BLOB {} B]", sqlite3_column_bytes(ptr, j)));
            else {
                auto text = reinterpret_cast<const char*>(sqlite3_column_text(ptr, j));
                int len = sqlite3_column_bytes(ptr, j);
                bytes += len;
                row.emplace_back(len > 1024 * 1024 ? "[文本超过 1 MB]" : text ? text : "");
            }
        }
        result.rows.push_back(std::move(row));
    }
    require(rc == SQLITE_DONE || result.truncated, sqlite3_errmsg(db));
    return result;
}
struct DB final : Grid {
    Connection db{nullptr, sqlite3_close};
    TextArea* sql;
    Row tables;
    int offset = 0, active = -1;
    bool writable = false;
    DB() : Grid("Ink DB", 0xff6551bd) {
        gx = 222;
        gy = 243;
        cw = 166;
        sql = input<TextArea>("输入一条 SQL 语句，Ctrl+Enter 执行", true);
        sql->font_size = 16;
        tool("打开库", [this] { browse(); });
        tool("新建库", [this] {
            auto p = choose(L"db", true);
            if (!p.empty()) {
                require(!fs::exists(p), "请选择全新文件名");
                connect(p, true, true);
            }
        });
        tool("启用写入", [this] {
            if (!writable && MessageBoxW(hwnd(), L"允许修改当前数据库？写操作将直接提交。", L"Ink DB",
                                         MB_YESNO | MB_DEFBUTTON2) == IDYES)
                connect(file, true, false);
        });
        tool("执行 SQL", [this] { execute(); }, true);
        tool("表结构", [this] {
            require(active >= 0, "请先单击左侧表名");
            set(sql, "PRAGMA table_info(" + quotedTable(active) + ");");
            execute();
        });
        tool("导出 CSV", [this] {
            require(!headers.empty(), "请先查询数据");
            auto p = choose(L"csv", true);
            if (p.empty()) return;
            require(file.empty() || !fs::exists(p) || !fs::equivalent(file, p), "请勿覆盖当前数据库");
            Table out{headers};
            out.insert(out.end(), data.begin(), data.end());
            write(p, csv(out));
            notice(format("已导出 {} 行", data.size()));
        });
        connect({}, true, true);
        query(db.get(), "CREATE TABLE books(id INTEGER PRIMARY KEY, title TEXT, price REAL)", true);
        query(db.get(), "INSERT INTO books VALUES(1,'在山海之间',48),(2,'城市漫游',56)", true);
        set(sql, "SELECT * FROM books;");
        execute();
        notice("内存示例库，关闭后清空    ·    Ctrl+Enter 执行一条 SQL");
    }
    string quotedTable(int i) const {
        string s = "\"";
        for (char ch : tables.at(i)) {
            if (ch == '"') s += '"';
            s += ch;
        }
        return s + '"';
    }
    Row schema(sqlite3* cx) {
        Row names;
        for (auto& row :
             query(cx, "SELECT name FROM sqlite_master WHERE type IN ('table','view') ORDER BY name", false)
                 .rows)
            names.push_back(row[0]);
        return names;
    }
    void connect(Path p, bool allow, bool create) {
        require(!dirty, "请先执行 COMMIT 或 ROLLBACK 结束当前事务");
        sqlite3* rawDb{};
        int flags = allow ? SQLITE_OPEN_READWRITE : SQLITE_OPEN_READONLY;
        auto rc = sqlite3_open_v2(p.empty() ? ":memory:" : utf(p).c_str(), &rawDb,
                                  flags | (create ? SQLITE_OPEN_CREATE : 0), nullptr);
        Connection cx(rawDb, sqlite3_close);
        require(rc == SQLITE_OK, "无法打开数据库，请检查文件和权限");
        sqlite3_busy_timeout(cx.get(), 1200);
        if (!allow) {
            query(cx.get(), "PRAGMA query_only = ON", true);
            // sqlite3_stmt_readonly alone allows ATTACH and some state-changing PRAGMAs.
            auto authorize = [](void*, int op, const char* name, const char* arg, const char*, const char*) {
                if (op == SQLITE_ATTACH || op == SQLITE_DETACH) return SQLITE_DENY;
                if (op == SQLITE_PRAGMA && arg) {
                    for (auto allowed : {"table_info", "table_xinfo", "index_list", "index_info",
                                         "index_xinfo", "foreign_key_list"})
                        if (name && !_stricmp(name, allowed)) return SQLITE_OK;
                    return SQLITE_DENY;
                }
                return SQLITE_OK;
            };
            require(sqlite3_set_authorizer(cx.get(), authorize, nullptr) == SQLITE_OK, "无法启用只读模式");
        }
        active = -1;
        auto names = schema(cx.get());
        db = std::move(cx);
        file = p;
        writable = allow;
        tables = std::move(names);
        reset();
        offset = 0;
        data.clear();
        headers.clear();
        if (!allow || create) set(sql, "SELECT name, type FROM sqlite_master ORDER BY name;");
        notice(allow ? "已启用写入，写操作直接提交" : "只读模式    ·    单击左侧表名查询数据");
    }
    void open(const Path& p) override { connect(p, false, false); }
    void execute() {
        auto start = GetTickCount64();
        auto deadline = start + 4000;
        sqlite3_progress_handler(
            db.get(), 5000, [](void* t) -> int { return GetTickCount64() > *static_cast<ULONGLONG*>(t); },
            &deadline);
        struct Reset {
            sqlite3* db;
            ~Reset() { sqlite3_progress_handler(db, 0, nullptr, nullptr); }
        } guard{db.get()};
        Result r;
        try {
            r = query(db.get(), sql->value, writable);
        } catch (...) {
            dirty = writable && !sqlite3_get_autocommit(db.get());
            throw;
        }
        dirty = writable && !sqlite3_get_autocommit(db.get());
        headers = std::move(r.headers);
        data = std::move(r.rows);
        reset();
        auto names = schema(db.get());
        if (names != tables) {
            active = -1;
            offset = 0;
            tables = std::move(names);
        }
        notice(format("{} 行{}    ·    {} ms    ·    {}", data.size(), r.truncated ? "（结果截断）" : "",
                      GetTickCount64() - start,
                      dirty ? "事务未提交：COMMIT 或 ROLLBACK" : "Shift+滚轮 横向浏览"));
    }
    bool key(int k, bool ctrl, bool) override {
        if (k == VK_RETURN && ctrl) {
            execute();
            return true;
        }
        return false;
    }
    void arrange() override { place(sql, gx, 104, W - gx - 12, 128); }
    void paint(Canvas* c) override {
        box(c, 0, top, gx - 12, H - top, paper);
        label(c, 16, 85, format("表与视图   {}", tables.size()), muted);
        for (int i = offset; i < int(tables.size()) && 124 + 34 * (i - offset) < H; ++i) {
            if (i == active) box(c, 8, 108 + 34.f * (i - offset), gx - 28, 32, sky, 4);
            label(c, 18, 124 + 34.f * (i - offset), "▦   " + tables[i], accent, 14, gx - 40);
        }
        label(c, gx, 84, "SQL    /    " + (file.empty() ? "示例" : nameOf(file)), ink, 15, W - gx - 30);
        grid(c);
        info = format("SQLite    ·    {}    ·    {} 列", writable ? "可写" : "只读", headers.size());
    }
    void mouse(MouseEvent& e, float x, float y) override {
        if (x < gx) {
            if (auto w = dynamic_cast<WheelEvent*>(&e))
                offset =
                    std::clamp(offset + (w->deltaY < 0 ? 3 : -3), 0, std::max(0, int(tables.size()) - 1));
            int i = offset + int((y - 107) / 34);
            if (e.isMouseDown && y >= 107 && i < int(tables.size())) {
                active = i;
                set(sql, "SELECT * FROM " + quotedTable(i) + ";");
                execute();
            }
        } else if (point(e, x, y)) {
            auto value = display(row, col);
            notice(value);
            if (e.isDblClick) Clipboard_setText(value.c_str());
        }
    }
};
} // namespace
Ref<Workspace> sheet() {
    return gc::make<Sheet>();
}
Ref<Workspace> database() {
    return gc::make<DB>();
}
} // namespace studio
