#include <winsock2.h>
#include "Desktop.h"
#include "Json.h"
#include "Stream.h"
#include "Core/App.h"
#include <fstream>
#include <iostream>
#include <future>

namespace {
using namespace agent;
namespace fs = std::filesystem;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::format("line {}: {}", __LINE__, #x)); } while (0)
template<class F> void rejects(F f) {
    try { f(); } catch (...) { return; }
    throw std::runtime_error("expected rejection");
}
const string call = R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","content":null,"tool_calls":[{"id":"a","type":"function","function":{"name":"calculate","arguments":"{\"expression\":\"(12+8)*3\"}"}},{"id":"b","type":"function","function":{"name":"todo_add","arguments":"{\"title\":\"整理周报\"}"}}]}}]})";
const string answer = R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"结果是 60，已添加待办。"}}]})";
Config model{"http://127.0.0.1:11434/v1/chat/completions", "test-model", "fake-test-token", false};
void localTests() {
    Config local;
    auto chat = run(local, {}, "计算 2 * (1.5 - -3) / 2");
    CHECK(chat.turns.back().answer.ends_with("= 4.5"));
    rejects([&] { run(local, {}, "计算 1 / 0"); });
    rejects([&] { run(local, {}, "计算 100xyz"); });
    rejects([&] { run(local, {}, "计算 " + string(100, '-')); });
    rejects([&] { run(local, {}, "  "); });
    chat = run(local, chat, "统计 甲🌱\n乙");
    CHECK(chat.turns.back().answer == "4 个字符，2 行，11 字节（UTF-8）");
    chat = run(local, chat, "添加待办：准备会谈");
    CHECK(chat.tasks.size() == 1 && !chat.tasks.front().done);
    chat = run(local, chat, "完成待办 1");
    CHECK(chat.tasks.front().done);
    CHECK(run(local, chat, "查看待办").turns.back().answer == "[完成] #1  准备会谈");
    CHECK(run(local, chat, "时间").turns.back().answer.size() == 20);
    rejects([&] { run(local, chat, "完成待办 2"); });
    rejects([&] { run(model, chat, "不要发送本地历史"); });
    for (auto url : {"http://example.com/path", "https://name:pass@example.com", "https://x?k=v"})
        rejects([&] { Config{url, "m", "", false}.validate(); });
    for (auto url : {"https://example.com", "https://example.com/", "https://example.com/v1", "https://example.com/v1/"}) {
        Config cfg{url};
        cfg.completeEndpoint();
        cfg.completeEndpoint();
        CHECK(cfg.endpoint == "https://example.com/v1/chat/completions");
    }
    Config custom{"https://example.com/api/v1/"};
    custom.completeEndpoint();
    CHECK(custom.endpoint == "https://example.com/api/v1/chat/completions");
    custom.endpoint = "https://example.com/custom/";
    custom.completeEndpoint();
    CHECK(custom.endpoint == "https://example.com/custom/");
    std::cout << "PASS local: arithmetic, Unicode, clock, task lifecycle, isolation, URL validation\n";
}
void protocolTests(const fs::path& file) {
    int count = 0;
    auto fake = [&](const Config&, const string& payload, std::stop_token, const Progress&) -> string {
        auto req = JsonObject::Parse(to_hstring(payload));
        CHECK(req.GetNamedBoolean(L"stream"));
        auto m = req.GetNamedArray(L"messages");
        CHECK(get(req, L"model") == model.model && req.GetNamedArray(L"tools").Size() == 6);
        CHECK(payload.find(model.key) == string::npos);
        CHECK(get(m.GetObjectAt(0), L"role") == "system");
        switch (++count) {
        case 1:
            CHECK(m.Size() == 2 && get(m.GetObjectAt(1), L"content") == "计算并添加待办");
            return call;
        case 2:
            CHECK(m.Size() == 5 && m.GetObjectAt(2).GetNamedArray(L"tool_calls").Size() == 2);
            CHECK(get(m.GetObjectAt(3), L"tool_call_id") == "a" && get(m.GetObjectAt(3), L"content") == "60");
            CHECK(get(m.GetObjectAt(4), L"tool_call_id") == "b" && get(m.GetObjectAt(4), L"content").ends_with("整理周报"));
            return answer;
        default:
            CHECK(m.Size() == 4 && get(m.GetObjectAt(2), L"content") == "结果是 60，已添加待办。");
            CHECK(get(m.GetObjectAt(3), L"content") == "继续");
            return answer;
        }
    };
    auto chat = run(model, {}, "计算并添加待办", {}, {}, fake);
    CHECK(chat.tasks.size() == 1 && chat.turns.front().trace.size() == 2);
    chat = run(model, chat, "继续", {}, {}, fake);
    CHECK(chat.turns.size() == 2 && count == 3);
    save(file, {chat});
    auto data = load(file);
    CHECK(data.size() == 1 && data[0].turns.size() == 2 && data[0].tasks[0].title == "整理周报");
    CHECK(data[0].turns.front().trace == chat.turns.front().trace);
    std::ifstream in(file, std::ios::binary);
    string raw(std::istreambuf_iterator<char>(in), {});
    CHECK(raw.find(model.key) == string::npos);
    in.close();
    std::ofstream(file) << "bad json";
    rejects([&] { load(file); });
    save(file, {});
    CHECK(load(file).empty());
    std::cout << "PASS agent: two tools in one turn, call IDs and results, follow-up context, history round-trip, no key in history\n";
    int loops = 0;
    rejects([&] { run(model, chat, "loop", {}, {}, [&](auto&, auto&, auto, auto&) { ++loops; return call; }); });
    CHECK(loops == 6 && chat.tasks.size() == 1);
    std::stop_source source;
    rejects([&] { run(model, {}, "stop", source.get_token(), {}, [&](auto&, auto&, auto, auto&) {
        source.request_stop(); return call;
    }); });
    string invalid = call;
    invalid.replace(invalid.find("calculate"), 9, "unavailable");
    int requests = 0;
    auto safe = run(model, {}, "unknown", {}, {}, [&](auto&, const string& body, auto, auto&) {
        if (!requests++) return invalid;
        auto m = JsonObject::Parse(to_hstring(body)).GetNamedArray(L"messages");
        CHECK(get(m.GetObjectAt(3), L"content").starts_with("错误"));
        return answer;
    });
    CHECK(safe.turns.front().trace[0].starts_with("未开放"));
    std::cout << "PASS safety: bounded loop, cancellation, unknown tool rejected\n";
}

const string streamedTools = R"(data: {"choices":[{"delta":{"role":"assistant","content":null},"finish_reason":null}]}

data: {"choices":[{"delta":{"tool_calls":[{"index":0,"id":"a","type":"function","function":{"name":"calcu","arguments":"{\"expression\":\"(12"}},{"index":1,"id":"b","type":"function","function":{"name":"todo_add","arguments":"{\"title\":\"整理"}}]}}]}

data: {"choices":[{"delta":{"tool_calls":[{"index":1,"function":{"arguments":"周报\"}"}},{"index":0,"function":{"name":"late","arguments":"+8)*3\"}"}}]},"finish_reason":"tool_calls"}]}

data: [DONE]

)";
const string firstText = ": keep-alive\r\n\r\ndata: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"结果是 60\"},\"finish_reason\":null}]}\r\n\r\n";
const string lastText = R"(data:{"choices":[{"delta":{"content":"，已添加待办。"}}]}

data: {"choices":[{"delta":{},"finish_reason":"stop"}]}

data: {"choices":[],"usage":{}}

data: [DONE]

)";
void streamTests() {
    string shown;
    CompletionStream decoder([&](auto& piece) { shown += piece; });
    for (char c : firstText) CHECK(!decoder.push({&c, 1}));
    CHECK(shown == "结果是 60");
    CHECK(decoder.push(lastText));
    auto reply = JsonObject::Parse(to_hstring(decoder.finish())).GetNamedArray(L"choices").GetObjectAt(0);
    CHECK(shown == "结果是 60，已添加待办。" && get(reply.GetNamedObject(L"message"), L"content") == shown);
    CompletionStream fallback({});
    CHECK(!fallback.push(answer) && fallback.finish() == answer);
    rejects([] { CompletionStream d({}); d.push(firstText); d.finish(); });
    rejects([] { CompletionStream d({}); d.push("data: {bad}\n\n"); });
    rejects([] { CompletionStream d({}); d.push("data: {\"error\":{}}\n\n"); });
    int rounds = 0;
    auto chat = run(model, {}, "test", {}, {}, [&](auto&, auto&, auto, const Progress& cb) {
        CompletionStream d(cb);
        if (!rounds++) for (char c : streamedTools) d.push({&c, 1});
        else d.push(firstText + lastText);
        return d.finish();
    });
    CHECK(rounds == 2 && chat.tasks.size() == 1 && chat.tasks[0].title == "整理周报");
    CHECK(chat.turns[0].trace.size() == 2 && chat.turns[0].trace[0].ends_with("60"));
    std::cout << "PASS SSE: byte-by-byte UTF-8, CRLF, interleaved tools, JSON fallback, interrupted stream\n";
}
struct Socket {
    SOCKET s;
    ~Socket() { closesocket(s); }
};
void waitFor(Desktop* d);
// Exercise the production HTTP stack against a loopback-only Chat Completions fixture.
void httpTests() {
    WSADATA data{};
    CHECK(WSAStartup(MAKEWORD(2, 2), &data) == 0);
    struct Cleanup { ~Cleanup() { WSACleanup(); } } cleanup;
    Socket server{socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)};
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int len = sizeof(addr);
    CHECK(bind(server.s, (sockaddr*)&addr, len) == 0 && getsockname(server.s, (sockaddr*)&addr, &len) == 0);
    CHECK(listen(server.s, 2) == 0);
    auto cfg = model;
    cfg.endpoint = std::format("http://127.0.0.1:{}/v1/chat/completions", ntohs(addr.sin_port));
    struct Reply { string path, status, body, location = "", type = "application/json"; };
    const string path = "/v1/chat/completions";
    const vector<Reply> script = {
        {path, "301 Moved Permanently", "", "completions/"},
        {path + "/", "200 OK", streamedTools, "", "text/event-stream"},
        {path, "308 Permanent Redirect", "", cfg.endpoint + "/"},
        {path + "/", "200 OK", firstText + lastText, "", "text/event-stream; charset=utf-8"},
        {path, "401 Unauthorized", ""},
        {path, "301 Moved Permanently", "", "http://127.0.0.1:1/other"},
        {path, "301 Moved Permanently", "", path},
        {path, "301 Moved Permanently", ""},
        {path, "200 OK", "<html>Welcome</html>", "", "text/html"}
    };
    std::promise<void> displayed;
    auto ready = displayed.get_future();
    auto service = std::async(std::launch::async, [&] {
        string previousBody;
        for (auto& step : script) {
            fd_set read{};
            FD_SET(server.s, &read);
            timeval timeout{6, 0};
            CHECK(select(0, &read, nullptr, nullptr, &timeout) > 0);
            Socket client{accept(server.s, nullptr, nullptr)};
            DWORD ms = 5000;
            setsockopt(client.s, SOL_SOCKET, SO_RCVTIMEO, (char*)&ms, sizeof(ms));
            string req;
            while (req.size() < 65536) {
                char buf[4096];
                int n = recv(client.s, buf, sizeof(buf), 0);
                CHECK(n > 0);
                req.append(buf, n);
                auto end = req.find("\r\n\r\n");
                if (end == string::npos) continue;
                auto headers = req.substr(0, end);
                for (auto& c : headers) c = char(std::tolower((unsigned char)c));
                auto at = headers.find("content-length:");
                CHECK(at != string::npos);
                if (req.size() >= end + 4 + std::stoul(headers.substr(at + 15))) break;
            }
            CHECK(req.starts_with("POST " + step.path + " ") && req.find("Bearer fake-test-token") != string::npos);
            auto payload = req.substr(req.find("\r\n\r\n") + 4);
            if (step.path != path) CHECK(!payload.empty() && payload == previousBody);
            previousBody = payload;
            CHECK(req.find("text/event-stream") != string::npos);
            auto location = step.location.empty() ? "" : "Location: " + step.location + "\r\n";
            auto msg = std::format("HTTP/1.1 {}\r\n{}Content-Type: {}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
                step.status, location, step.type, step.body.size(), step.body);
            if (step.body.starts_with(firstText)) {
                CHECK(req.find("tool_call_id") != string::npos && req.find("60") != string::npos);
                auto split = int(msg.size() - lastText.size());
                CHECK(send(client.s, msg.data(), split, 0) == split);
                CHECK(ready.wait_for(std::chrono::seconds(6)) == std::future_status::ready);
                msg.erase(0, split);
            }
            CHECK(send(client.s, msg.data(), int(msg.size()), 0) == int(msg.size()));
        }
    });
    auto desktop = gc::make<Desktop>(cfg, fs::path{});
    auto window = createWindow(desktop.get());
    window->layout(); window->draw();
    desktop->input->setValue("计算 (12+8)*3 并添加待办：整理周报");
    insFocus()->focus(desktop->input.get());
    SendMessageW(HWND(window->id), WM_KEYDOWN, VK_RETURN, 0);
    auto deadline = GetTickCount64() + 5000;
    while (desktop->busy() && !desktop->transcript->value.ends_with("结果是 60") && GetTickCount64() < deadline) {
        App_use()->processMessageList();
        Sleep(2);
    }
    window->layout(); window->draw();
    std::cout << "Live preview: " << desktop->transcript->value << '\n';
    CHECK(desktop->busy() && desktop->history().empty() && desktop->transcript->value.ends_with("结果是 60"));
    displayed.set_value();
    waitFor(desktop.get());
    window->layout(); window->draw();
    CHECK(desktop->history().size() == 1 && desktop->history()[0].tasks.size() == 1);
    CHECK(desktop->transcript->value.ends_with("结果是 60，已添加待办。"));
    CHECK(desktop->transcript->value.find("计算  ·  60") != string::npos);
    std::cout << "HTTP fixture -> Ink UI:\n" << desktop->transcript->value << '\n';
    desktop->input->setValue("故障");
    for (auto expected : {"密钥无效", "跨源重定向", "重定向循环", "缺少 Location", "返回了网页"}) {
        desktop->send();
        waitFor(desktop.get());
        std::cout << desktop->transcript->value.substr(desktop->transcript->value.rfind('\n') + 1) << '\n';
        CHECK(desktop->transcript->value.find(expected) != string::npos);
        CHECK(desktop->input->value == "故障" && desktop->history()[0].turns.size() == 1);
    }
    window->close();
    service.get();
    std::cout << "PASS loopback HTTP: 301/308 POST + Bearer, tool round-trip, HTTP 401, redirect guards, HTML\n";
}
void waitFor(Desktop* d) {
    auto deadline = GetTickCount64() + 5000;
    while (d->busy() && GetTickCount64() < deadline) {
        App_use()->processMessageList();
        Sleep(2);
    }
    CHECK(!d->busy());
}
void guiTests(const fs::path& file) {
    auto page = gc::make<Desktop>(Config{}, file);
    auto w = createWindow(page.get());
    w->layout(); w->draw();
    auto h = HWND(w->id);
    auto enter = [&](const wchar_t* task) {
        insFocus()->focus(page->input.get());
        for (; *task; ++task) SendMessageW(h, WM_CHAR, *task, 0);
        SendMessageW(h, WM_KEYDOWN, VK_RETURN, 0);
        CHECK(page->busy());
        waitFor(page.get());
        w->layout(); w->draw();
    };
    enter(L"计算 100*0.85");
    CHECK(page->transcript->value.ends_with("= 85") && page->history().size() == 1);
    enter(L"添加待办 整理资料");
    CHECK(load(file).front().tasks.front().title == "整理资料");
    page->newChat();
    CHECK(!page->transcript->visible);
    page->open(0);
    CHECK(page->transcript->value.ends_with("整理资料"));
    w->close();
    auto hanging = [](const Config&, const string&, std::stop_token stop, const Progress& publish) {
        publish("暂未完成的输出");
        while (!stop.stop_requested()) Sleep(1);
        return answer;
    };
    auto other = gc::make<Desktop>(model, file, Transport(hanging));
    auto win = createWindow(other.get());
    win->layout(); win->draw();
    other->input->setValue("cancel me");
    other->send();
    auto deadline = GetTickCount64() + 5000;
    while (other->busy() && !other->transcript->value.ends_with("暂未完成的输出") && GetTickCount64() < deadline) {
        App_use()->processMessageList();
        Sleep(2);
    }
    SendMessageW(HWND(win->id), WM_KEYDOWN, VK_ESCAPE, 0);
    waitFor(other.get());
    CHECK(other->input->value == "cancel me" && other->history().size() == 1);
    CHECK(other->transcript->value.find("暂未完成的输出") != string::npos && other->transcript->value.find("已停止") != string::npos);
    other->send();
    win->close();
    CHECK(!other->busy());
    std::cout << "PASS native UI: Enter, completion, new/reopen chat, persisted tasks, Esc and closing during work\n";
}
} // namespace
int main() {
    SetConsoleOutputCP(CP_UTF8);
    try {
        winrt::init_apartment(winrt::apartment_type::single_threaded);
        auto file = fs::temp_directory_path() / std::format("ink-agent-test-{}.json", GetCurrentProcessId());
        localTests();
        protocolTests(file);
        streamTests();
        httpTests();
        guiTests(file);
        fs::remove(file);
    } catch (const winrt::hresult_error& e) {
        std::cerr << winrt::to_string(e.message()) << '\n'; return 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n'; return 1;
    }
}
