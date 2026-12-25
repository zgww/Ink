#include "Rpa.h"
#include "View/Button.h"
#include "View/EditText.h"
#include "View/ScrollArea.h"
#include "View/TextView.h"
#include "Desktop.h"
#include "resource.h"
#include <commctrl.h>
#include <commdlg.h>
#include <winrt/base.h>
#include <format>

namespace rpa {
namespace fs = std::filesystem;
namespace {
constexpr int ink = 0xff192841, muted = 0xff607187, blue = 0xff3458cc, white = 0xffffffff;
constexpr int line = 0xffdce3ed, fog = 0xfff3f6fa, tint = 0xffe9efff, red = 0xffb82e45;
constexpr int stopId = 0x492;

HWND handle(Editor& editor) { return HWND(editor.getWindow()->id); }

void setWindowIcons(HWND hwnd, UINT dpi) {
    for (int kind : {ICON_SMALL, ICON_BIG}) {
        int size = GetSystemMetricsForDpi(kind == ICON_SMALL ? SM_CXSMICON : SM_CXICON, dpi);
        auto icon = LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_INK_RPA),
                               IMAGE_ICON, size, size, LR_SHARED);
        if (icon) SendMessageW(hwnd, WM_SETICON, kind, LPARAM(icon));
    }
}

fs::path choose(HWND hwnd, bool save, bool program = false) {
    wchar_t buf[32768]{};
    OPENFILENAMEW dlg{sizeof(dlg)};
    dlg.hwndOwner = hwnd;
    dlg.lpstrFilter = program ? L"应用程序 (*.exe)\0*.exe\0" : L"Ink RPA 流程 (*.json)\0*.json\0";
    dlg.lpstrDefExt = program ? L"exe" : L"json";
    dlg.lpstrFile = buf;
    dlg.nMaxFile = DWORD(std::size(buf));
    dlg.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (save ? GetSaveFileNameW(&dlg) : GetOpenFileNameW(&dlg)) return buf;
    return {};
}

LRESULT CALLBACK hook(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto& editor = *reinterpret_cast<Editor*>(data);
    if (msg == WM_DPICHANGED) setWindowIcons(hwnd, LOWORD(wp));
    if (msg == WM_HOTKEY && wp == stopId) { editor.command("stop"); return 0; }
    if (msg == WM_GETMINMAXINFO) {
        reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {990, 640};
        return 0;
    }
    if (msg == WM_CLOSE && !editor.confirmClose()) return 0;
    if (msg == WM_DESTROY) {
        editor.cleanup();
        RemoveWindowSubclass(hwnd, hook, id);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void label(LayoutLinear& o, const std::string& key, const std::string& value, int size = 14,
           int color = ink, float h = 0, bool grow = false) {
    RN(TextView, key) {
        if (grow) { RN(LayoutLinearCell) { o.grow = 1; } REND; }
        o.setText(value);
        o.setFontSize(float(size));
        o.color = color;
        o.needClip = true;
        o.setMaxLine(1);
        o.overflowEllipsis = true;
        if (h) o.height = h;
    } REND;
}

class StepRow final : public Button {
public:
    std::string detail, badge;
    int number = 0;
    void react() override {
        startInnerReact();
        auto& o = *this;
        backgroundColor = isActive ? tint : hover ? hoverBg : normalBg;
        RN(LayoutLinear, "num") {
            o.width = o.height = 32;
            o.jcc(); o.radius.setAll(8);
            o.backgroundColor = isActive ? blue : fog;
            o.margin.right = 14;
            rpa::label(o, "index", std::format("{:02}", number), 13, isActive ? white : muted);
        } REND;
        RN(LayoutLinear, "description") {
            RN(LayoutLinearCell) { o.grow = 1; } REND;
            o.column().aiStretch();
            rpa::label(o, "title", label, 15, isActive ? blue : ink, 24);
            rpa::label(o, "detail", detail, 12, muted, 20);
        } REND;
        rpa::label(o, "delay", badge, 12, muted);
        endInnerReact();
    }
};
}

Editor::Editor() {
    initInnerReact();
    timer = mkTimerInterval_notStart(CLOSURE([self = pinRef(this)] { self->tick(); }), 30);
}

void Editor::select(int index) {
    selected = index;
    reveal = true;
    invalidReact();
}

void Editor::changed() {
    dirty = true;
    runner.index = -1;
    status("已修改 · 参数自动应用");
}

void Editor::status(std::string message) {
    runner.status = std::move(message);
    invalidReact();
}

bool Editor::save(bool saveAs) {
    auto target = saveAs || path.empty() ? choose(handle(*this), true) : path;
    if (target.empty()) return false;
    try {
        flow.save(target);
        path = target;
        dirty = false;
        status("已保存 · " + winrt::to_string(path.wstring()));
        return true;
    } catch (...) { status("保存失败，请检查目录权限和流程大小"); return false; }
}

bool Editor::confirmClose() {
    command("stop");
    if (!dirty) return true;
    int answer = MessageBoxW(handle(*this), L"保存当前流程的修改？", L"Ink RPA", MB_YESNOCANCEL | MB_ICONQUESTION);
    return answer == IDNO || (answer == IDYES && save(false));
}

void Editor::cleanup() {
    timer->cancel();
    if (hotkey) UnregisterHotKey(handle(*this), stopId);
    hotkey = false;
    pickingUntil = 0;
}

void Editor::start(bool simulate) {
    if (!simulate && !flow.steps.empty()) {
        std::wstring prompt = L"流程将操作当前桌面，键盘输入会发送到前台窗口。请确认所有步骤来源可信。\n\n";
        for (auto& step : flow.steps) {
            if (step.kind == Kind::Launch) prompt += L"启动：" + std::wstring(winrt::to_hstring(step.value)) + L"\n";
            if (step.kind == Kind::Capture) prompt += L"保存全屏截图到图片目录\n";
        }
        prompt += std::format(L"\n共 {} 步，循环 {} 次。确认后 3 秒开始，按 F8 停止。", flow.steps.size(), flow.repeats);
        if (MessageBoxW(handle(*this), prompt.c_str(), L"确认执行流程", MB_OKCANCEL | MB_DEFBUTTON2 | MB_ICONWARNING) != IDOK) return;
    }
    if (runner.start(flow, simulate, GetTickCount64())) {
        if (!simulate) {
            hotkey = RegisterHotKey(handle(*this), stopId, MOD_NOREPEAT, VK_F8) != FALSE;
            if (!hotkey) { runner.stop("F8 被占用，无法启动，请先释放该快捷键"); invalidReact(); return; }
        }
        timer->start();
    } else if (runner.index >= 0) select(runner.index);
    invalidReact();
}

void Editor::tick() {
    auto now = GetTickCount64();
    if (pickingUntil) {
        POINT p{};
        if (!GetCursorPos(&p)) { cleanup(); status("无法读取鼠标位置"); return; }
        if (now < pickingUntil) {
            status(std::format("{} 秒后拾取坐标 · X: {}   Y: {}", (pickingUntil - now + 999) / 1000, p.x, p.y));
        } else {
            auto& step = flow.steps[selected];
            step.x = std::to_string(p.x); step.y = std::to_string(p.y);
            cleanup(); changed(); status("已拾取 · " + step.detail());
        }
        return;
    }
    auto before = runner.status;
    auto previous = runner.index;
    runner.advance(now, [&](const Step& step) { return executeDesktop(step, handle(*this)); });
    if (previous != runner.index) select(runner.index);
    if (!runner.active) cleanup();
    if (before != runner.status) invalidReact();
}

void Editor::command(const std::string& id) {
    if (id == "stop") {
        if (pickingUntil) status("已取消拾取");
        runner.stop(); cleanup(); invalidReact(); return;
    }
    if (id == "pause") { runner.pause(GetTickCount64()); invalidReact(); return; }
    if (runner.active || pickingUntil) return;
    if (id == "run" || id == "simulate") { start(id == "simulate"); return; }
    if (id == "save" || id == "saveAs") { save(id == "saveAs"); return; }
    if (id == "open" || id == "new") {
        if (!confirmClose()) return;
        auto file = id == "open" ? choose(handle(*this), false) : fs::path{};
        if (id == "open" && file.empty()) return;
        try {
            flow = file.empty() ? Workflow{} : Workflow::load(file);
            runner = {};
            path = file; dirty = false;
            select(flow.steps.empty() ? -1 : 0);
            status(file.empty() ? "已新建流程" : "已打开 · 运行前请核对所有步骤");
        } catch (...) { status("打开失败：请选择有效的 Ink RPA 流程文件"); }
        return;
    }
    auto& steps = flow.steps;
    if (id == "sample" && steps.empty()) {
        steps.emplace_back(Kind::Wait).name = "等待输入框就绪";
        steps.emplace_back(Kind::Text).value = "你好，Ink RPA！";
        steps.emplace_back(Kind::Key).value = "End";
        select(1); changed();
        status("示例已载入 · 可先模拟运行。实际运行时请在倒计时内切到空白文本编辑器。");
        return;
    }
    if (id.starts_with("add:")) {
        if (steps.size() >= 500) { status("最多添加 500 个步骤"); return; }
        for (const auto& action : actions) if (id.substr(4) == action.id) {
            steps.emplace_back(action.kind);
            select(int(steps.size()) - 1); changed(); return;
        }
    }
    if (id == "more" || id == "less") {
        flow.repeats = std::clamp(flow.repeats + (id == "more" ? 1 : -1), 1, 100);
    } else if (selected < 0) return;
    else if (id == "pick") {
        pickingUntil = GetTickCount64() + 3000;
        timer->start(); status("请把鼠标移到目标位置，3 秒后自动读取"); return;
    } else if (id == "browse") {
        auto file = choose(handle(*this), false, true);
        if (file.empty()) return;
        steps[selected].value = winrt::to_string(file.wstring());
    } else if (id == "delete") {
        steps.erase(steps.begin() + selected);
        select(std::min(selected, int(steps.size()) - 1));
    } else if (id == "copy") {
        if (steps.size() >= 500) { status("最多添加 500 个步骤"); return; }
        auto copy = steps[selected];
        steps.insert(steps.begin() + selected + 1, copy);
        select(selected + 1);
    } else if (id == "up" || id == "down") {
        int to = selected + (id == "up" ? -1 : 1);
        if (to < 0 || to >= int(steps.size())) return;
        std::swap(steps[selected], steps[to]); select(to);
    } else return;
    changed();
}

void Editor::button(LayoutLinear& o, const std::string& id, const std::string& text, float width, bool enabled) {
    bool add = id.starts_with("add:");
    bool primary = id == "run" || id == "pick";
    bool danger = id == "stop" || id == "delete";
    bool file = id == "open" || id == "new" || id == "save" || id == "saveAs";
    RN(Button, id) {
        o.hitTestType = "nochildren";
        o.height = add ? 38 : 34;
        if (width) o.width = width;
        o.padding.setAxis(0, add ? 12 : 9);
        o.fontSize = add ? 14 : 13;
        if (add) { o.jcs(); o.margin.bottom = 5; }
        else if (width) o.margin.left = 6;
        o.label = add ? "+    " + text : text;
        o.normalBg = !enabled ? fog : primary ? blue : file ? 0xff293951 : danger ? 0xffffecf0 : add ? fog : tint;
        o.hoverBg = !enabled ? fog : primary ? 0xff2646b0 : file ? 0xff40526d : danger ? 0xffffdce1 : 0xffdce6ff;
        o.labelColor = !enabled ? 0xffa1adbe : primary || file ? white : danger ? red : add ? ink : blue;
        o.cursor = enabled ? "pointer" : "normal";
        o.onClick = CLOSURE([self=pinRef(this), id, enabled](MouseEvent* me) {
            if (enabled && me->button == 0) self->command(id);
        });
    } REND;
}

void Editor::field(LayoutLinear& o, const char* key, const char* title, std::string Step::*member) {
    label(o, std::string(key) + "-label", title, 13, muted, 27);
    RN(EditText, key) {
        o.height = 36;
        o.margin.bottom = 8;
        o.padding.setAxis(0, 9);
        o.font_size = 14;
        o.color = ink;
        o.border.setAll(1, 0xffc7d2e2);
        o.radius.setAll(6);
        o.setValue(flow.steps[selected].*member);
        o.onValueChanged = CLOSURE([self=pinRef(this), i=selected, member](EditText* input) {
            if (self->runner.active || self->pickingUntil || self->selected != i) return;
            self->flow.steps[i].*member = input->value;
            self->changed();
        });
    } REND;
}

void Editor::palette(LayoutLinear& o) {
    RN(ScrollArea, "palette") {
        o.column().aiStretch(); o.useMaxWidthConstraint = true;
        o.width = 202; o.padding.setAll(16); o.backgroundColor = white;
        label(o, "library", "动作库", 18, ink, 36);
        for (auto& action : actions) {
            const char* group = action.kind == Kind::Move ? "鼠标" : action.kind == Kind::Text ? "键盘" :
                                action.kind == Kind::Wait ? "流程与系统" : nullptr;
            if (group) label(o, group, group, 13, muted, 38);
            button(o, std::string("add:") + action.id, action.label, 0, !runner.active && !pickingUntil);
        }
    } REND;
}

void Editor::sequence(LayoutLinear& o) {
    int n = int(flow.steps.size());
    bool editable = !runner.active && !pickingUntil;
    RN(LayoutLinear, "sequence") {
        RN(LayoutLinearCell) { o.grow = 1; } REND;
        o.column().aiStretch(); o.padding.setAxis(12, 20);
        RN(LayoutLinear, "sequence-toolbar") {
            o.height = 48;
            label(o, "count", std::format("流程步骤  ·  {}", n), 17, ink, 0, true);
            button(o, "up", "上移", 54, editable && selected > 0);
            button(o, "down", "下移", 54, editable && selected >= 0 && selected + 1 < n);
            button(o, "copy", "复制", 54, editable && selected >= 0);
            button(o, "delete", "删除", 54, editable && selected >= 0);
        } REND;
        RN(ScrollArea, "steps") {
            RN(LayoutLinearCell) { o.grow = 1; } REND;
            o.column().aiStretch(); o.useMaxWidthConstraint = true;
            o.padding.right = 10;
            if (!n) {
                RN(LayoutLinear, "empty") {
                    o.column().jcc(); o.height = 220; o.backgroundColor = white;
                    o.radius.setAll(10); o.border.setAll(1, line);
                    label(o, "empty-title", "从左侧添加第一个动作", 18, ink, 36);
                    label(o, "empty-tip", "选择步骤编辑参数，模拟运行可检查顺序。", 13, muted, 30);
                    button(o, "sample", "载入文字输入示例", 156);
                } REND;
            }
            for (int i = 0; i < n; ++i) {
                auto& step = flow.steps[i];
                RN(StepRow, std::format("step:{}", i)) {
                    o.height = 66; o.margin.bottom = 8; o.padding.setAxis(0, 14);
                    o.number = i + 1;
                    o.label = step.name.empty() ? step.action().label : step.name;
                    o.detail = std::string(step.action().label) + "   /   " + step.detail();
                    o.badge = runner.active && runner.index == i ? (runner.paused ? "已暂停" : runner.preview ? "模拟中" : "执行中")
                              : step.kind == Kind::Wait ? "" : "+" + step.delay + " ms";
                    if (o.badge.size() > 18) o.badge = "检查时间";
                    o.isActive = selected == i; o.needClip = true;
                    o.normalBg = white; o.hoverBg = 0xfff8faff;
                    o.border.setAll(1, o.isActive ? blue : line);
                    o.radius.setAll(9); o.hitTestType = "nochildren";
                    o.onClick = CLOSURE([self=pinRef(this), i, editable](MouseEvent* me) {
                        if (editable && me->button == 0) self->select(i);
                    });
                } REND;
            }
            if (reveal) {
                auto& top = o.scroll_model.scroll_top;
                auto y = float(std::max(0, selected) * 74);
                if (y < top) top = y;
                if (o.frame.height > 0 && y + 74 > top + o.frame.height) top = y + 74 - o.frame.height;
                reveal = false;
            }
        } REND;
        RN(LayoutLinear, "log-panel") {
            o.column().aiStretch(); o.padding.setAxis(9, 14);
            o.height = 124; o.margin.top = 10; o.backgroundColor = white; o.radius.setAll(8);
            label(o, "log-title", "运行日志", 14, ink, 28);
            RN(ScrollArea, "logs") {
                RN(LayoutLinearCell) { o.grow = 1; } REND;
                o.column().aiStretch(); o.useMaxWidthConstraint = true;
                if (runner.log.empty()) label(o, "help", "模拟运行不会发送输入、启动程序或截图。", 13, muted, 24);
                int i = 0;
                for (auto it = runner.log.rbegin(); it != runner.log.rend(); ++it)
                    label(o, std::to_string(i++), *it, 13, muted, 24);
            } REND;
        } REND;
    } REND;
}

void Editor::inspector(LayoutLinear& o) {
    RN(ScrollArea, "inspector") {
        o.column().aiStretch(); o.useMaxWidthConstraint = true;
        o.width = 310; o.backgroundColor = white; o.padding.setAll(18);
        RN(LayoutLinear, "repeat") {
            o.height = 40;
            label(o, "repeat-title", "循环次数", 15, ink, 0, true);
            bool enabled = !runner.active && !pickingUntil;
            button(o, "less", "−", 34, enabled && flow.repeats > 1);
            label(o, "rounds", std::format("    {} ", flow.repeats));
            button(o, "more", "+", 34, enabled && flow.repeats < 100);
        } REND;
        RN(View, "rule") { o.height = 1; o.backgroundColor = line; o.margin.setAxis(14, 0); } REND;
        label(o, "inspector-title", "步骤属性", 18, ink, 38);
        if (runner.active || pickingUntil) {
            label(o, "state", pickingUntil ? "请移动鼠标，无需点击" : runner.paused ? "已暂停" : runner.preview ? "正在模拟" : "正在运行", 16, blue, 42);
            if (runner.active) {
                label(o, "progress", std::format("已完成 {} / {} 步", runner.completed, flow.steps.size() * flow.repeats), 14, ink, 38);
                if (!runner.preview) label(o, "hotkey", "按 F8 可在其他窗口停止流程", 13, muted, 36);
            }
        } else if (selected < 0) {
            label(o, "tip", "添加或选择步骤后，在这里配置参数。", 13, muted, 38);
            label(o, "safety", "实际运行前有 3 秒倒计时，F8 停止。", 13, muted, 38);
        } else {
            auto& s = flow.steps[selected];
            label(o, "kind", std::format("{:02}   /   {}", selected + 1, s.action().label), 14, blue, 32);
            RN(TextView, "hint") {
                o.setText(s.action().hint); o.setWrap(true); o.fontSize = 13; o.color = muted; o.margin.bottom = 12;
            } REND;
            field(o, "name", "步骤名称", &Step::name);
            if (s.mouse()) {
                field(o, "x", "屏幕 X", &Step::x);
                field(o, "y", "屏幕 Y", &Step::y);
                button(o, "pick", "3 秒后拾取鼠标位置");
            } else if (s.kind == Kind::Launch) {
                field(o, "path", "程序路径", &Step::value);
                button(o, "browse", "浏览程序…");
            } else if (s.kind == Kind::Text || s.kind == Kind::Key) {
                field(o, "value", s.kind == Kind::Text ? "输入内容" : "按键组合", &Step::value);
            }
            field(o, "delay", s.kind == Kind::Wait ? "等待时间（毫秒）" : "执行后等待（毫秒）", &Step::delay);
            auto error = s.error();
            label(o, "check", error.empty() ? "参数已自动应用" : error, 12, error.empty() ? muted : red, 34);
        }
    } REND;
}

void Editor::react() {
    startInnerReact();
    auto& o = *this;
    o.column().aiStretch(); o.backgroundColor = fog;
    bool editing = !runner.active && !pickingUntil;
    RN(LayoutLinear, "header") {
        o.height = 62; o.padding.setAxis(0, 16); o.backgroundColor = ink;
        label(o, "brand", "Ink RPA     ", 21, white);
        button(o, "new", "新建", 58, editing);
        button(o, "open", "打开", 58, editing);
        button(o, "save", "保存", 58, editing);
        button(o, "saveAs", "另存为", 72, editing);
        auto title = path.empty() ? std::string("未命名流程") : winrt::to_string(path.filename().wstring());
        label(o, "filename", "     " + title + (dirty ? "   • 未保存" : ""), 13, 0xffdce6ff, 0, true);
        button(o, "simulate", "模拟运行", 88, editing);
        button(o, "run", "运行", 74, editing);
        button(o, "pause", runner.paused ? "继续" : "暂停", 62, runner.active);
        button(o, "stop", "停止", 62, !editing);
    } REND;
    RN(LayoutLinear, "body") {
        RN(LayoutLinearCell) { o.grow = 1; } REND;
        o.row().aiStretch();
        palette(o); sequence(o); inspector(o);
    } REND;
    RN(LayoutLinear, "footer") {
        o.height = 34; o.padding.setAxis(0, 16); o.backgroundColor = 0xffe4ebf7;
        label(o, "status", runner.status, 13, ink, 0, true);
        label(o, "emergency", "实际运行时  F8  停止", 12, muted);
    } REND;
    endInnerReact();
    invalidLayout();
}
}

Ref<Window> createRpaWindow() {
    auto window = gc::make<Window>();
    auto editor = gc::make<rpa::Editor>();
    window->setRootView(editor.get());
    rpa::setWindowIcons(HWND(window->id), GetDpiForWindow(HWND(window->id)));
    window->setTitle("Ink RPA  ·  桌面流程自动化");
    window->showFps = false;
    window->setSize(1200, 760);
    if (!SetWindowSubclass(HWND(window->id), rpa::hook, 1, DWORD_PTR(editor.get())))
        throw std::runtime_error("无法初始化窗口快捷键");
    editor->react();
    return window;
}
