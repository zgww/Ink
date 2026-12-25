#include "Rpa.h"
#include "Core/App.h"
#include "View/EditText.h"
#include "View/ScrollArea.h"
#include "Desktop.h"
#include <winrt/base.h>
#include <iostream>

using namespace rpa;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

static void workflowTests() {
    Workflow flow;
    for (auto& a : actions) {
        auto& step = flow.steps.emplace_back(a.kind);
        if (step.mouse()) { step.x = "-12"; step.y = "345"; }
        if (step.kind == Kind::Text) step.value = "你好，Ink!";
        if (step.kind == Kind::Launch) step.value = "C:\\工具\\示例.exe";
        CHECK(step.error().empty());
    }
    flow.repeats = 2;
    CHECK(Workflow::decode(flow.encode()) == flow);
    auto file = std::filesystem::temp_directory_path() / (L"测试流程-" + std::to_wstring(GetCurrentProcessId()) + L".json");
    flow.save(file);
    flow.steps.front().name = "改名";
    flow.save(file);
    CHECK(Workflow::load(file) == flow);
    std::filesystem::remove(file);
    auto bad = flow.encode();
    bad.replace(bad.find("doubleClick"), 11, "unknown");
    bool failed = false;
    try { Workflow::decode(bad); } catch (...) { failed = true; }
    CHECK(failed);
    Step key(Kind::Key);
    key.value = "ctrl+Shift+S";
    auto inputs = keyboardInput(key);
    CHECK(inputs.size() == 6 && inputs[0].ki.wVk == VK_CONTROL && inputs[2].ki.wVk == 'S');
    CHECK(inputs[5].ki.wVk == VK_CONTROL && inputs[5].ki.dwFlags == KEYEVENTF_KEYUP);
    CHECK(chord("Ctrl+Ctrl+A").empty() && chord("A+B").empty() && chord("F8").empty());
    Step text(Kind::Text);
    text.value = "中😀";
    inputs = keyboardInput(text);
    CHECK(inputs.size() == 6 && inputs[0].ki.wScan == L'中' && inputs[0].ki.dwFlags == KEYEVENTF_UNICODE);
    // Deliver UTF-16 events to a private, hidden edit control without using global SendInput.
    auto control = CreateWindowW(L"EDIT", L"", WS_POPUP | ES_AUTOHSCROLL, 0, 0, 250, 40,
                                 nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(control);
    for (auto& input : inputs) if (!(input.ki.dwFlags & KEYEVENTF_KEYUP))
        SendMessageW(control, WM_CHAR, input.ki.wScan, 1);
    wchar_t result[32]{};
    GetWindowTextW(control, result, 32);
    DestroyWindow(control);
    CHECK(winrt::to_string(result) == text.value);

    int effects = 0;
    auto fake = [&](const Step&) { ++effects; return std::string(); };
    Runner runner;
    CHECK(runner.start(flow, true, 0));
    for (int i = 0; i <= 18; ++i) runner.advance(350 * i, fake);
    CHECK(!runner.active && runner.completed == 18 && effects == 0);
    flow.steps = {key, Step(Kind::Wait)};
    flow.repeats = 1;
    CHECK(runner.start(flow, false, 0));
    runner.advance(2999, fake);
    CHECK(effects == 0);
    runner.advance(3000, fake);
    CHECK(effects == 1);
    runner.advance(3300, fake);
    CHECK(runner.index == 1 && runner.active);
    runner.pause(3500);
    runner.advance(7000, fake);
    CHECK(runner.paused);
    runner.pause(7000);
    runner.advance(10799, fake);
    CHECK(runner.active);
    runner.advance(10800, fake);
    CHECK(!runner.active && runner.completed == 2 && effects == 1);
    CHECK(runner.start(flow, false, 0));
    runner.stop();
    runner.advance(9999, fake);
    CHECK(effects == 1);
    CHECK(runner.start(flow, false, 0));
    runner.advance(3000, [](const Step&) { return std::string("失败"); });
    CHECK(!runner.active && runner.completed == 0);
    flow.steps.back().delay = "-1";
    CHECK(!runner.start(flow, false, 0) && runner.index == 1);
}

static View* find(Node* node, const std::string& key) {
    if (node->gocKey == key) return dynamic_cast<View*>(node);
    for (int i = 0; i < node->getChildrenCount(); ++i)
        if (auto* view = find(node->getChild(i), key)) return view;
    return nullptr;
}

static void editorTests(Window* window) {
    auto hwnd = HWND(window->id);
    for (int kind : {ICON_SMALL, ICON_BIG}) {
        auto icon = HICON(SendMessageW(hwnd, WM_GETICON, kind, 0));
        ICONINFO info{};
        CHECK(icon && GetIconInfo(icon, &info));
        BITMAP bitmap{};
        auto bytes = GetObjectW(info.hbmColor, sizeof(bitmap), &bitmap);
        DeleteObject(info.hbmColor);
        DeleteObject(info.hbmMask);
        int size = GetSystemMetricsForDpi(kind == ICON_SMALL ? SM_CXSMICON : SM_CXICON, GetDpiForWindow(hwnd));
        CHECK(bytes && bitmap.bmWidth == size && bitmap.bmHeight == size);
    }
    auto* app = dynamic_cast<Editor*>(window->rootView.get());
    CHECK(app);
    auto frame = [&] {
        App_use()->processDirtyReacts();
        window->layout(); window->draw();
    };
    auto click = [&](const std::string& id) {
        auto* view = find(app, id);
        if (!view) throw std::runtime_error("Missing: " + id);
        auto rect = view->get_abs_rect();
        int x = int(rect.centerX()), y = int(rect.centerY());
        if (app->hitTest(float(x), float(y)) != view) throw std::runtime_error(id + " " + rect.toString());
        auto hwnd = HWND(window->id);
        SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(x, y));
        SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        frame();
        SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
        frame();
    };
    frame();
    CHECK(find(app, "steps")->frame.width > 500 && find(app, "steps")->frame.height > 300);
    click("sample");
    CHECK(app->flow.steps.size() == 3 && !app->runner.active);
    click("simulate");
    CHECK(app->runner.preview && app->runner.active);
    click("stop");
    for (int i = 0; i < 3; ++i) click("delete");
    click("add:click");
    CHECK(app->flow.steps.size() == 1 && app->dirty);
    click("pick");
    CHECK(app->timer->alive);
    click("stop");
    click("simulate");
    CHECK(!app->runner.active && app->runner.index == 0);
    click("delete");
    click("add:text");
    auto* value = dynamic_cast<EditText*>(find(app, "value"));
    CHECK(value && value->frame.width > 160);
    value->set_value("示例文字", true);
    frame();
    click("add:wait");
    click("up");
    CHECK(app->flow.steps[1].value == "示例文字");
    click("step:1");
    click("copy");
    CHECK(app->flow.steps.size() == 3 && app->selected == 2);
    click("delete");
    click("more");
    CHECK(app->flow.repeats == 2);
    click("simulate");
    app->tick(); frame();
    CHECK(app->runner.active && app->runner.preview && app->runner.index == 0);
    click("pause");
    CHECK(app->runner.paused);
    click("add:key");
    CHECK(app->flow.steps.size() == 2);
    SendMessageW(HWND(window->id), WM_HOTKEY, 0x492, 0);
    frame();
    CHECK(!app->runner.active && !app->timer->alive);
    for (int i = 0; i < 12; ++i) app->command("add:wait");
    frame();
    click("step:13");
    CHECK(app->selected == 13);
}

int main() {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    try {
        workflowTests();
        auto window = createRpaWindow();
        editorTests(window.get());
        window->close();
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; }
    catch (const winrt::hresult_error& e) { std::cerr << winrt::to_string(e.message()) << '\n'; }
    return 1;
}
