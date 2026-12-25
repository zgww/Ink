#include "Workspace.h"
#include "Core/App.h"
#include "Data.h"
#include "DiskScan.h"
#include "Graph.h"
#include "InfiniteCanvas.h"
#include "KanbanModel.h"
#include "VectorArt.h"
#include <fstream>
#include <iostream>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Data.Xml.Dom.h>
#include <winsqlite/winsqlite3.h>

using namespace studio;
#define CHECK(x) require(bool(x), #x)
namespace {
string pdfFixture() {
    string pdf = "%PDF-1.4\n";
    vector<size_t> offsets;
    auto object = [&](string text) {
        offsets.push_back(pdf.size());
        pdf += std::to_string(offsets.size()) + " 0 obj\n" + text + "\nendobj\n";
    };
    object("<< /Type /Catalog /Pages 2 0 R >>");
    object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>");
    for (int i : {5, 6})
        object(format("<< /Type /Page /MediaBox [0 0 420 560] /Parent 2 0 R "
                      "/Resources << /Font << /F1 7 0 R "
                      ">> >> /Contents {} 0 R >>",
                      i));
    for (int i : {1, 2}) {
        auto content = format("0.12 0.36 0.7 rg 32 385 356 105 re f\n1 1 1 rg BT "
                              "/F1 26 Tf 56 440 Td (Ink PDF Reader) "
                              "Tj ET\n0.12 0.2 0.35 rg BT /F1 18 Tf 32 344 Td "
                              "(Test page {} of 2) Tj ET\n",
                              i);
        object(format("<< /Length {} >>\nstream\n{}endstream", content.size(), content));
    }
    object("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>");
    auto xref = pdf.size();
    pdf += "xref\n0 8\n0000000000 65535 f \n";
    for (auto offset : offsets)
        pdf += format("{:010} 00000 n \n", offset);
    return pdf + format("trailer\n<< /Root 1 0 R /Size 8 >>\nstartxref\n{}\n%%EOF\n", xref);
}
void test(const string& id, Workspace& app, Window& w, const Path& dir) {
    auto frame = [&] {
        w.layout();
        w.draw();
    };
    frame();
    CHECK(app.W > 950);
    auto click = [&](int x, int y) {
        auto h = HWND(w.id);
        SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
        frame();
    };
    auto drag = [&](int x, int y, int dx, int dy) {
        auto h = HWND(w.id);
        SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x + dx, y + dy));
        SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(x + dx, y + dy));
        frame();
    };
    auto type = [&](std::wstring_view s) {
        for (wchar_t ch : s)
            SendMessageW(HWND(w.id), WM_CHAR, ch, 1);
        frame();
    };
    auto wait = [&](auto done) {
        auto deadline = GetTickCount64() + 16000;
        while (!done()) {
            require(!app.failed && GetTickCount64() < deadline, app.status + " " + app.info);
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            App_use()->processMessageList();
            frame();
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 15, QS_ALLINPUT);
        }
    };
    auto edit = [&](int i = 0) {
        auto e = dynamic_cast<EditText*>(app.getChild(i));
        CHECK(e);
        return e;
    };
    auto p = dir / L"测试.txt";
    auto svgOutput = [&] {
        auto text = dynamic_cast<SvgDocument&>(app).svgText();
        winrt::Windows::Data::Xml::Dom::XmlDocument xml;
        xml.LoadXml(to_hstring(text));
        CHECK(xml.DocumentElement().NodeName() == L"svg");
        return text;
    };
    if (id == "files") {
        auto src = dir / L"来源", dst = dir / L"目标";
        fs::create_directories(src / L"子目录");
        fs::create_directory(dst);
        write(src / L"子目录" / "nested.txt", "nested");
        write(src / L"中文.txt", "original");
        app.open(src);
        app.open(dst);
        frame();
        CHECK(edit()->value == utf(src) && edit(2)->value == utf(dst));
        click(90, 201);
        CHECK(app.key(VK_RETURN, false, false));
        CHECK(edit()->value == utf(src / L"子目录"));
        CHECK(app.key(VK_BACK, false, false));
        CHECK(edit()->value == utf(src));
        CHECK(app.key('A', true, false));
        click(380, 30);
        wait([&] { return app.status == "文件操作完成"; });
        CHECK(read(dst / L"中文.txt") == "original" && read(dst / L"子目录" / "nested.txt") == "nested");
        write(dst / L"中文.txt", "keep");
        click(126, 236);
        click(380, 30);
        CHECK(app.failed && read(dst / L"中文.txt") == "keep");
        CHECK(app.key(VK_F2, false, false));
        CHECK(edit(4)->visible && !edit(1)->visible);
        set(edit(4), "../escape");
        app.run([&] { app.key(VK_RETURN, false, false); });
        CHECK(app.failed && fs::exists(src / L"中文.txt"));
        set(edit(4), "renamed.txt");
        app.key(VK_RETURN, false, false);
        CHECK(read(src / "renamed.txt") == "original");
        app.key(VK_TAB, false, false);
        app.key(VK_F7, false, false);
        set(edit(4), "new");
        app.key(VK_RETURN, false, false);
        CHECK(fs::is_directory(dst / "new"));
        app.key('L', true, false);
        set(edit(2), utf(src / L"子目录"));
        app.key(VK_RETURN, false, false);
        click(150, 202);
        click(380, 30);
        CHECK(app.failed && app.status.find("源目录") != string::npos);
    } else if (id == "gantt") {
        app.file = p;
        app.save(false);
        auto original = parseCsv(read(p));
        CHECK(original.size() == 7);
        drag(440, 190, 60, 0);
        CHECK(app.dirty);
        app.save(false);
        CHECK(parseCsv(read(p))[1][2] == tasks::localDate(-3));
        drag(589, 190, 30, 0);
        app.save(false);
        CHECK(parseCsv(read(p))[1][3] == "5");
        app.key('Z', true, false);
        CHECK(edit(3)->value == "4");
        app.key('Y', true, false);
        CHECK(edit(3)->value == "5");
        auto good = read(p);
        set(edit(2), edit(2)->value, true);
        type(L"2025-02-29");
        app.run([&] { app.save(false); });
        CHECK(app.failed && read(p) == good);
        app.key(VK_ESCAPE, false, false);
        app.open(p);
        CHECK(edit(3)->value == "5");
        click(80, 234);
        app.key(VK_DELETE, false, false);
        app.save(false);
        CHECK(parseCsv(read(p))[2][5] == "0");
        auto invalid = dir / "invalid.inkgantt";
        original[1][5] = "1";
        write(invalid, csv(original));
        app.run([&] { app.open(invalid); });
        CHECK(app.failed && app.file == p);
        tasks::Board board;
        board[3].push_back({"完成", "", "王", "", "2024-02-29"});
        board[0].push_back({"隐藏", "", "", "", "", 1, true});
        auto source = dir / "source.inkkanban";
        auto initial = tasks::encode(board);
        write(source, initial);
        app.open(source);
        CHECK(app.dirty && app.file.empty());
        app.file = p;
        app.save(false);
        auto imported = parseCsv(read(p));
        CHECK(read(source) == initial && imported.size() == 2);
        CHECK(imported[1][2] == "2024-02-29" && imported[1][4] == "100");
        app.key(VK_DELETE, false, false);
        app.save(false);
        app.open(p);
        CHECK(!edit()->visible);
        app.key('N', true, false);
        type(L"新计划");
        app.save(false);
        CHECK(parseCsv(read(p))[1][0] == "新计划");
    } else if (id == "charts") {
        auto source = dir / L"订单.csv";
        auto raw = csv({{"月份", "A&B", "门店"}, {"1 月", "10", "2"}, {"2 月", "12", "6"}});
        write(source, raw);
        app.open(source);
        frame();
        CHECK(app.file.empty() && app.dirty && !app.failed);
        app.file = p;
        for (int i = 0; i < 6; ++i) {
            click(350 + i * 93, 87);
            auto svg = svgOutput();
            CHECK(svg.find("A&amp;B") != string::npos);
            if (i == 1 || i == 2) CHECK(svg.find("<polyline") != string::npos);
            if (i >= 4) CHECK(svg.find("<polygon") != string::npos);
            app.save(false);
            app.open(p);
            CHECK(svgOutput() == svg);
        }
        CHECK(read(source) == raw);
        auto saved = read(p);
        click(565, 191);
        CHECK(svgOutput().find("25.0%") != string::npos);
        app.key('Z', true, false);
        CHECK(svgOutput().find("45.5%") != string::npos);
        set(edit(1), edit(1)->value, true);
        type(L"bad");
        app.run([&] { app.save(false); });
        CHECK(app.failed && read(p) == saved);
        write(source, "名称,盈亏\nA,-20\nB,3\n");
        app.open(source);
        click(635, 89);
        CHECK(!app.failed);
        click(722, 90);
        CHECK(app.failed);
        write(source, "x,y\na,nan");
        app.run([&] { app.open(source); });
        CHECK(app.failed && edit(1)->value.find("盈亏") != string::npos);
    } else if (id == "mind") {
        auto source = dir / "map.md";
        string outline = "# A & B\n- 左\n  - 叶\n- 右\n";
        write(source, outline);
        app.open(source);
        frame();
        CHECK(app.file.empty() && app.dirty && svgOutput().find("A &amp; B") != string::npos);
        auto& view = dynamic_cast<InfiniteCanvas&>(app);
        auto a = view.camera.screen(436, 0), b = view.camera.screen(-218, 0);
        drag(int(a.x), int(a.y), int(b.x - a.x), 0);
        app.file = p;
        app.save(false);
        auto table = parseCsv(read(p));
        CHECK(table[3][1] == "右" && table[4][1] == "叶" && table[4][0] == "2");
        app.key('Z', true, false);
        app.save(false);
        CHECK(parseCsv(read(p))[3][1] == "叶");
        app.key(VK_RIGHT, false, false);
        app.key(VK_SPACE, false, false);
        CHECK(svgOutput().find("叶") == string::npos);
        app.save(false);
        app.open(p);
        CHECK(svgOutput().find("叶") == string::npos);
        app.key(VK_TAB, false, false);
        type(L"新增");
        app.key(VK_RETURN, false, false);
        app.save(false);
        CHECK(parseCsv(read(p)).back()[1] == "新增" && read(source) == outline);
        write(source, "# root\n    - invalid");
        app.run([&] { app.open(source); });
        CHECK(app.failed && app.file == p);
    } else if (id == "json") {
        string raw = R"({"中文":[true,123456789012345678901234567890,1.2e-05],"x":"\u0041","x":null})";
        write(p, raw);
        app.open(p);
        frame();
        CHECK(!app.failed);
        app.key('L', true, false);
        CHECK(edit()->value.find('\n') != string::npos);
        app.key('L', true, true);
        CHECK(edit()->value == raw);
        set(edit(1), "123456");
        app.key(VK_F3, false, false);
        CHECK(edit()->selection.get_range_value() == "123456789012345678901234567890");
        CHECK(app.status.find(R"($["中文"][1])") != string::npos);
        int x = int(app.W * .54f) + 35, y = int(app.H) - 32;
        set(edit(3), "false");
        click(x, y);
        CHECK(edit()->value.find("true,false,") != string::npos);
        click(x + 216, y);
        CHECK(edit()->value.find("true,1.2") != string::npos);
        set(edit(3), "42");
        click(x + 108, y);
        CHECK(edit()->value.find("05, 42]") != string::npos);
        click(x + 216, y);
        click(x + 70, 163);
        set(edit(2), "a\"b");
        set(edit(3), "{}");
        click(x + 108, y);
        CHECK(edit()->value.find(R"("a\"b": {})") != string::npos);
        app.save(false);
        auto saved = read(p);
        app.key('Z', true, false);
        CHECK(app.dirty);
        app.key('Y', true, false);
        CHECK(!app.dirty);
        for (auto s :
             {"[1,]", "01", "-", "1e+", "\"\\u0x00\"", "{\n \"x\": true false}", "null x", "\"abc"}) {
            set(edit(), s);
            app.save(false);
            CHECK(app.failed && read(p) == saved && app.status.find("行") != string::npos);
        }
        app.open(p);
        write(p, "null");
        app.run([&] { app.save(false); });
        CHECK(app.failed && read(p) == "null");
    } else if (id == "code") {
        CHECK(insFocus()->isFocus(edit()));
        write(p, "int x = 42;\n");
        app.open(p);
        frame();
        set(edit(), edit()->value, true);
        type(L"int 变量 = 1;");
        CHECK(app.dirty);
        app.save(false);
        CHECK(read(p) == "int 变量 = 1;");
        app.key('Z', true, false);
        CHECK(app.dirty);
        app.key('Y', true, false);
        CHECK(!app.dirty);
        set(edit(1), "变量");
        app.key(VK_F3, false, false);
        CHECK(edit()->selection.get_range_value() == "变量");
    } else if (id == "kanban") {
        using namespace tasks;
        Card card{"确认需求", "看板\nReview", "林", "产品", "2024-02-29", 2};
        validate(card);
        CHECK(matches(card, 0, Filter::High, "2026-01-01", "review"));
        CHECK(matches(card, 0, Filter::Today, card.due, "林"));
        CHECK(matches(card, 0, Filter::Late, "2024-03-01", "产品"));
        CHECK(!matches(card, done, Filter::Late, "2024-03-01", ""));
        Board board;
        board[0] = {card, Card{"检查布局"}, Card{"修复问题"}};
        CHECK(decode(encode(board)) == board);
        moveCard(board, 0, 0, 0, 3);
        CHECK(board[0].back() == card);
        moveCard(board, 0, 2, 0, 0);
        CHECK(board[0].front() == card);
        auto path = app.file;
        CHECK(!app.failed && path == dir / L"测试.inkkanban");
        auto stored = [&] { return decode(read(path)); };
        CHECK(app.key('N', true, false));
        frame();
        CHECK(insFocus()->isFocus(edit(1)));
        type(L"上线准备");
        CHECK(app.dirty);
        CHECK(app.key(VK_TAB, false, false));
        type(L"李明");
        CHECK(app.key(VK_TAB, false, false));
        type(L"发布");
        set(edit(4), "2025-02-29");
        app.run([&] { app.save(false); });
        CHECK(app.failed && app.dirty && stored() == Board{});
        set(edit(4), localDate(-1));
        set(edit(5), "同步版本\n检查文档");
        int left = int((app.W - 620) / 2), base = int(top + (app.H - top - 444) / 2);
        click(left + 390, base + 236);
        click(left + 520, base + 409);
        CHECK(!app.failed && !app.dirty && edit()->visible);
        auto created = stored();
        CHECK(created[0].size() == 1);
        auto task = created[0][0];
        CHECK(task.title == "上线准备" && task.owner == "李明" && task.priority == 2 && task.tag == "发布");
        CHECK(app.key('N', true, false));
        type(L"另一项");
        app.save(false);
        frame();
        drag(120, 240, 0, 200);
        CHECK(stored()[0].front() == task);
        drag(120, 240, 300, 0);
        CHECK(stored()[1].size() == 1 && stored()[1].front() == task);
        CHECK(app.key('Z', true, false));
        CHECK(stored()[1].empty());
        CHECK(app.key('Y', true, false));
        CHECK(stored()[1].front() == task);
        click(512, 95);
        CHECK(app.info.starts_with("显示 1 张"));
        CHECK(app.key('F', true, false));
        type(L"未知");
        CHECK(app.info.starts_with("显示 0 张"));
        click(int(app.W) - 330, 95);
        CHECK(edit()->value.empty() && app.info.starts_with("显示 1 张"));
        CHECK(app.key(VK_ESCAPE, false, false));
        frame();
        CHECK(app.info.starts_with("显示 2 张"));
        click(420, 250);
        CHECK(edit(1)->visible && edit(1)->value == task.title);
        click(left + 140, base + 408);
        CHECK(stored()[1].front().archived);
        click(739, 30);
        CHECK(app.info.find("归档区") != string::npos);
        click(420, 250);
        click(left + 140, base + 408);
        CHECK(!stored()[1].front().archived);
        app.open(path);
        frame();
        click(420, 250);
        click(left + 490, base + 195);
        app.save(false);
        frame();
        CHECK(stored()[done].size() == 1 && stored()[done].front() == task);
        click(512, 95);
        CHECK(app.info.starts_with("显示 0 张"));
        auto bad = dir / "bad.inkkanban";
        write(bad, "{}");
        app.run([&] { app.open(bad); });
        CHECK(app.failed && app.file == path);
        write(path, encode(board));
        app.run([&] { app.save(false); });
        CHECK(app.failed && stored() == board);
        app.open(path);
        frame();
        CHECK(app.info.starts_with("显示 3 张"));
        click(350, 95);
        CHECK(app.info.starts_with("显示 1 张"));
        drag(120, 240, 0, 160);
        CHECK(stored() == board);
        click(260, 95);
        auto wheel = gc::make<WheelEvent>();
        wheel->deltaY = WHEEL_DELTA;
        app.mouse(*wheel.get(), 120, 240);
        click(120, 240);
        CHECK(edit(1)->visible && edit(1)->value == card.title);
        CHECK(app.key(VK_ESCAPE, false, false));
    } else if (id == "disk") {
        using namespace storage;
        auto root = dir / L"分析目录";
        auto nested = root / L"子目录";
        fs::create_directories(nested / L"空目录");
        auto big = nested / L"大文件.BIN";
        write(big, string(65536, 'A'));
        write(nested / "zero.bin", "");
        write(root / "notes.txt", "abcd");
        Progress state;
        auto result = scan(root, state);
        CHECK(result.errors == 0 && result.entries.size() == 6);
        auto totals = result.entries[0].usage;
        CHECK(totals.files == 3 && totals.folders == 2 && totals.logical == 65540);
        CHECK(state.files == 3 && state.folders == 2 && state.bytes == totals.logical);
        CHECK(result.types.at(L".bin").files == 2 && result.types.at(L".bin").logical == 65536);
        CHECK(totals.allocated > 0 && result.largest[0].size() == 3);
        CHECK(human(65536) == "64.00 KiB");
        bool found = false;
        for (int index : result.largest[0]) {
            if (result.path(index) == big) {
                found = true;
                CHECK(result.entries[index].usage.logical == 65536);
            }
        }
        CHECK(found);
        auto out = dir / L"分析结果.csv";
        write(out, result.csvFor(result.largest[0], false));
        auto rows = parseCsv(read(out));
        CHECK(rows.size() == 4 && rows[0].size() == 6);
        CHECK(std::any_of(rows.begin(), rows.end(),
                          [&](auto& row) { return row[0] == utf(big) && row[1] == "65536"; }));
        auto byType = parseCsv(result.csvFor({0, 1}, true));
        CHECK(byType[1][0] == ".bin" && byType[1][1] == "65536" && byType[1][3] == "2");
        if (result.deduplicated) {
            auto alias = root / "alias.bin";
            fs::create_hard_link(big, alias);
            auto linked = scan(root, state);
            CHECK(linked.shared == 1 && linked.entries[0].usage.allocated == totals.allocated);
            CHECK(linked.entries[0].usage.logical == totals.logical + 65536);
            fs::remove(alias);
        }
        auto link = root / "link";
        std::error_code error;
        fs::create_directory_symlink(nested, link, error);
        if (!error) {
            auto linked = scan(root, state);
            CHECK(linked.links == 1 && linked.entries[0].usage.files == 3);
            fs::remove(link);
        }
        Progress cancelled;
        cancelled.cancel = true;
        CHECK(scan(root, cancelled).entries.empty());
        bool rejected = false;
        try {
            scan(big, state);
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        CHECK(rejected);
        app.open(root);
        wait([&] { return app.file == root; });
        CHECK(app.info.starts_with("2 项"));
        click(int(app.W) - 90, 85);
        click(850, 320);
        click(850, 320);
        frame();
        CHECK(app.info.starts_with("3 项"));
        CHECK(app.key(VK_BACK, false, false));
        frame();
        CHECK(app.info.starts_with("2 项"));
        click(170, 200);
        CHECK(app.info.starts_with("3 项"));
        click(260, 200);
        CHECK(app.info.starts_with("2 项"));
        app.open(nested);
        app.key(VK_ESCAPE, false, false);
        wait([&] { return app.status.starts_with("扫描已停止"); });
        CHECK(app.file == root);
        app.open(nested / L"空目录");
        wait([&] { return app.info.starts_with("0 项"); });
        auto many = dir / "many";
        fs::create_directory(many);
        for (int n = 1; n <= 320; ++n) {
            std::ofstream stream(many / std::to_string(n), std::ios::binary);
            stream << string(n, 'x');
        }
        auto ranked = scan(many, state);
        CHECK(ranked.entries[0].usage.files == 320 && ranked.largest[0].size() == 200);
        for (int id : ranked.largest[0])
            CHECK(ranked.entries[id].usage.logical >= 121);
    } else if (id == "sheet") {
        CHECK(calculate({{"数量"}, {"10"}, {"=SUM(A1:A2)"}}, 2, 0) == "10");
        Table t = {
            {"a,\"\n中", "2", "=B1*3+4"}, {"", "5", "=SUM(B1:B2)"}, {"=A3", "=1/0", "=AVERAGE(B1:B2)"}};
        CHECK(parseCsv(csv(t)) == t);
        CHECK(calculate(t, 0, 2) == "10");
        CHECK(calculate(t, 1, 2) == "7");
        CHECK(calculate(t, 2, 0) == "#CYCLE!");
        CHECK(calculate(t, 2, 1) == "#DIV/0!");
        CHECK(calculate(t, 2, 2) == "3.5");
        write(p, csv(t));
        app.open(p);
        frame();
        click(220, 160);
        type(L"33");
        app.save(false);
        CHECK(parseCsv(read(p))[0][1] == "33");
        app.key('Z', true, false);
        CHECK(app.dirty);
    } else if (id == "database") {
        auto exec = [&](string s) {
            set(edit(), s);
            app.key(VK_RETURN, true, false);
            frame();
        };
        exec("CREATE TABLE sample(v INTEGER)");
        exec("INSERT INTO sample VALUES(9),(10)");
        exec("SELECT * FROM sample");
        CHECK(app.status.starts_with("2 行"));
        exec("BEGIN");
        CHECK(app.dirty);
        exec("ROLLBACK");
        CHECK(!app.dirty);
        sqlite3* db{};
        CHECK(sqlite3_open(utf(p).c_str(), &db) == SQLITE_OK);
        CHECK(sqlite3_exec(db, "CREATE TABLE sample(v)", nullptr, nullptr, nullptr) == SQLITE_OK);
        sqlite3_close(db);
        app.open(p);
        for (auto statement : {"DELETE FROM sample", "PRAGMA query_only=OFF", "ATTACH ':memory:' AS other"}) {
            bool denied = false;
            try {
                exec(statement);
            } catch (const std::runtime_error&) {
                denied = true;
            }
            CHECK(denied);
        }
        click(36, 124);
        click(550, 30);
        CHECK(edit()->value.starts_with("PRAGMA table_info"));
        CHECK(app.status.starts_with("1 行"));
        exec("SELECT * FROM sample");
        CHECK(app.status.starts_with("0 行"));
    } else if (id == "diff") {
        auto q = dir / "b.txt";
        write(p, "a\nb\nc\nd\n");
        write(q, "a\nB\nc\n");
        app.open(p);
        app.open(q);
        frame();
        CHECK(app.info.find("1 / 2") != string::npos);
        app.key(VK_RETURN, false, false);
        frame();
        CHECK(app.dirty && app.info.find("1 / 1") != string::npos);
        app.key(VK_RETURN, false, false);
        frame();
        CHECK(app.info.find("0 / 0") != string::npos);
        app.key('Z', true, false);
        frame();
        CHECK(app.info.find("1 / 1") != string::npos);
    } else if (id == "pdf") {
        auto doc = dir / L"测试.pdf";
        write(doc, pdfFixture());
        app.open(doc);
        wait([&] { return app.info.find("1 / 2") != string::npos; });
        click(580, 30);
        CHECK(app.info.find("120%") != string::npos);
        app.key('0', true, false);
        frame();
        CHECK(app.info.find("100%") != string::npos);
        app.key(VK_NEXT, false, false);
        wait([&] { return app.info.find("2 / 2") != string::npos; });
        app.key(VK_HOME, false, false);
        wait([&] { return app.info.find("1 / 2") != string::npos; });
    } else if (id == "graph") {
        vector<Commit> v(4);
        v[0].hash = "M";
        v[0].parents = {"L", "R"};
        v[1].hash = "L";
        v[2].hash = "R";
        v[1].parents = v[2].parents = {"A"};
        v[3].hash = "A";
        layoutGraph(v);
        CHECK(v[0].edges.size() == 2 && v[2].lane == 1 && v[2].edges[1].second == 0);
        auto root = Path(__FILE__).parent_path().parent_path();
        if (fs::exists(root / ".git")) {
            app.open(root);
            wait([&] { return !app.file.empty(); });
            CHECK(app.info.find("只读") != string::npos);
        }
    } else {
        Camera camera{42, -10, 2};
        auto v = camera.world(54, 123);
        camera.zoom(54, 123, 1.5);
        auto after = camera.screen(v.x, v.y);
        CHECK(std::abs(after.x - 54) < .01f && std::abs(after.y - 123) < .01f);
        auto& view = dynamic_cast<InfiniteCanvas&>(app);
        auto before = view.camera;
        drag(917, 470, 29, 22);
        CHECK(view.camera.x == before.x + 29 && view.camera.y == before.y + 22 && !view.panning &&
              !app.dirty);
        if (id == "flow") {
            click(200, 330);
            click(460, 30);
            click(700, 330);
            CHECK(app.dirty);
            app.file = p;
            app.save(false);
            CHECK(read(p).find("from=\"0\" to=\"2\"") != string::npos);
            app.key('Z', true, false);
        }
        app.file = p;
        app.save(false);
        auto original = read(p);
        app.open(p);
        frame();
        click(400, 30);
        CHECK(app.dirty);
        app.save(false);
        CHECK(read(p) != original);
        app.open(p);
        frame();
        if (id == "svg") {
            auto q = dir / "external.svg";
            write(q, "<svg><path d=\"M 0 0\"/></svg>");
            bool failed = false;
            try {
                app.open(q);
            } catch (...) {
                failed = true;
            }
            CHECK(failed && app.file == p);
            write(q, "<svg viewBox=\"0 0 40 40\"><circle cx=\"20\" cy=\"20\" "
                     "r=\"10\" fill=\"#369\"/></svg>");
            app.open(q);
            frame();
            app.save(false);
            CHECK(read(q).find("viewBox=\"0 0 40 40\"") != string::npos);
        }
        if (id == "flow") {
            CHECK(read(p).find("<link") != string::npos);
        }
        if (id == "board") {
            click(595, 30);
            drag(1020, 250, -32, 25);
            app.save(false);
            CHECK(read(p).find("<pen") != string::npos);
            app.open(p);
        }
    }
    w.setSize(1020, 630);
    frame();
}
} // namespace
int main(int argc, char** argv) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    if (argc == 3 && string(argv[1]) == "fixture") {
        write(argv[2], pdfFixture());
        return 0;
    }
    if (argc != 2) return 2;
    std::map<string, Ref<Workspace> (*)()> factories = {
        {"code", code},   {"database", database}, {"diff", diff},     {"graph", graph},
        {"sheet", sheet}, {"svg", svg},           {"board", board},   {"flow", flow},
        {"pdf", pdf},     {"disk", disk},         {"kanban", kanban}, {"files", files},
        {"gantt", gantt}, {"charts", charts},     {"mind", mind},     {"json", json}};
    auto dir = fs::temp_directory_path() / format("inktools-{}-{}", GetCurrentProcessId(), GetTickCount64());
    CHECK(fs::create_directory(dir));
    auto app = factories.at(argv[1])();
    vector<Path> args;
    if (string(argv[1]) == "kanban") {
        args.push_back(dir / L"测试.inkkanban");
        write(args.front(), tasks::encode({}));
    }
    auto w = mount(app, args);
    int result = 0;
    try {
        test(argv[1], *app.get(), *w.get(), dir);
    } catch (const std::exception& e) {
        std::cerr << e.what() << " : " << app->status << std::endl;
        result = 1;
    } catch (const winrt::hresult_error& e) {
        std::cerr << to_string(e.message()) << std::endl;
        result = 1;
    }
    app->dirty = false;
    w->close();
    w = nullptr;
    app = nullptr;
    std::error_code ec;
    fs::remove_all(dir, ec);
    return result;
}
