#include "Desktop.h"
#include "Settings.h"
#include "Core/Clipboard.h"
#include "Naga/Utf8Util.h"
#include <commctrl.h>
#include <winrt/base.h>

namespace agent {
using namespace inkui;
namespace {
constexpr float side = 246;
constexpr int purple = 0xff5b46ce, pale = 0xffefecff, green = 0xff097b69, red = 0xffb03850;
const char* samples[] = {"计算 (128 + 36) * 0.85", "添加待办 周五前整理项目周报", "统计 Ink 让桌面开发更简单。"};
const char* prompts[] = {"计算 128 元和 36 元两件商品合计打八五折后的价格，并列出计算过程。",
    "帮我把准备周五的项目汇报拆成三条具体待办，添加后列出清单。", "请润色下面的文本并统计修改前后的字符数：\n"};
string shortTitle(string s) {
    s = s.substr(0, s.find_first_of("\r\n"));
    return Utf8Util::length(s) > 13 ? Utf8Util::substr(s, 0, 12) + "…" : s;
}
class ChatList : public VirtualList {
    void drawRow(Canvas* c, int i, float y, float w) override {
        label(c, 9, y + 16, 20, "\uE8BD", i == current ? purple : muted, 13, true, "Segoe MDL2 Assets");
        label(c, 35, y + 16, w - 48, rowText->invoke(i), i == current ? purple : text, 14);
    }
};
class Transcript : public TextArea {
    struct Span { int start, length, color; };
    vector<Span> spans;
    size_t liveStart = 0;
    void styleText(Canvas* c, IDWriteTextLayout* layout, const string&) override {
        for (auto& s : spans) {
            DWRITE_TEXT_RANGE r{offset(s.start), offset(s.start + s.length) - offset(s.start)};
            layout->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, r);
            layout->SetFontSize(14.f, r);
            c->colorRange(layout, r.startPosition, r.length, s.color);
        }
    }
    void onEvent(Event* e) override {
        if (dynamic_cast<TextEventBase*>(e)) return;
        if (auto k = dynamic_cast<KeyEvent*>(e)) {
            int n = k->char_code;
            if (n == VK_RETURN || n == VK_BACK || n == VK_DELETE || (k->ctrl && (n == 'V' || n == 'X'))) return;
        }
        TextArea::onEvent(e);
    }
  public:
    void updateLive(const string& body) {
        value.replace(liveStart, string::npos, body);
        selection.set_collapse_pos(INT_MAX);
        invalidateTextLayout();
        revealSelection();
    }
    void render(const Chat* chat, const string& pending, const string& body, const string& error) {
        spans.clear();
        string output;
        int n = 0;
        auto append = [&](const string& s) { output += s; n += Utf8Util_length(s.c_str()); };
        auto title = [&](const string& s, int color) {
            if (n) append("\n\n");
            spans.push_back({n, Utf8Util_length(s.c_str()), color});
            append(s + "\n");
        };
        if (chat) for (auto& turn : chat->turns) {
            title("你", muted);
            append(turn.prompt);
            if (!turn.trace.empty()) {
                title("工具调用  ·  " + std::to_string(turn.trace.size()), green);
                for (size_t i = 0; i < turn.trace.size(); ++i) {
                    if (i) append("\n");
                    append(turn.trace[i]);
                }
            }
            title(chat->endpoint.empty() ? "本地工具" : "Ink Agent", purple);
            append(turn.answer);
        }
        if (!pending.empty()) {
            title("你", muted);
            append(pending);
            title("Ink Agent", purple);
            liveStart = output.size();
            append(body);
        }
        if (!error.empty()) { title("本轮未完成", red); append(error); }
        setValue(std::move(output));
        selection.set_collapse_pos(n);
        invalidateTextLayout();
        revealSelection();
    }
};
INT_PTR CALLBACK dialog(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto cfg = reinterpret_cast<Config*>(GetWindowLongPtrW(h, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        cfg = reinterpret_cast<Config*>(lp);
        for (int id : {ID_URL, ID_MODEL, ID_KEY}) SendDlgItemMessageW(h, id, EM_SETLIMITTEXT, 4096, 0);
        SetDlgItemTextW(h, ID_URL, Utf8Util::toutf16(cfg->endpoint).c_str());
        SetDlgItemTextW(h, ID_MODEL, Utf8Util::toutf16(cfg->model).c_str());
        SetDlgItemTextW(h, ID_KEY, Utf8Util::toutf16(cfg->key).c_str());
        SetWindowLongPtrW(h, DWLP_USER, lp);
        return TRUE;
    }
    if (msg != WM_COMMAND || !cfg) return FALSE;
    int id = LOWORD(wp);
    if (id == ID_URL && HIWORD(wp) == EN_CHANGE) SetDlgItemTextW(h, ID_KEY, L"");
    if (id == IDCANCEL) EndDialog(h, IDCANCEL);
    if (id == ID_LOCAL) { cfg->local = true; EndDialog(h, IDOK); }
    if (id == IDOK) {
        auto field = [&](int control) {
            wchar_t buf[4097]{};
            GetDlgItemTextW(h, control, buf, 4097);
            return trim(Utf8Util::toutf8(buf));
        };
        Config next{field(ID_URL), field(ID_MODEL), field(ID_KEY), false};
        try {
            next.completeEndpoint();
            next.validate();
            *cfg = std::move(next);
            EndDialog(h, IDOK);
        } catch (const std::exception& e) {
            MessageBoxW(h, Utf8Util::toutf16(e.what()).c_str(), L"Ink Agent", MB_ICONWARNING);
        }
    }
    return FALSE;
}
} // namespace
struct Desktop::Job {
    std::mutex mutex;
    string status, error, text;
    bool changed = false;
    std::optional<Chat> result;
};

Ref<Button> Desktop::button(string title, Ref<Closure<void(MouseEvent*)>> action, bool primary) {
    auto b = gc::make<Button>();
    b->setLabel(title);
    b->normalBg = primary ? purple : surface;
    b->hoverBg = primary ? 0xff4732b2 : 0xffe8e5ff;
    b->labelColor = primary ? white : text;
    b->radius.setAll(9);
    b->onClick = action;
    b->react();
    appendChild(b.get());
    return b;
}
Desktop::Desktop(Config cfg, std::filesystem::path path, Transport sendRequest)
    : config(std::move(cfg)), file(std::move(path)), transport(std::move(sendRequest)) {
    backgroundColor = white;
    needClip = true;
    try { if (!file.empty()) chats = load(file); } catch (...) { readOnly = true; }
    auto self = pinRef(this);
    menu = gc::make<ChatList>();
    menu->cursor = "pointer";
    menu->onChanged = CLOSURE([self](int i) {
        if (i >= 0 && i < int(self->rows.size())) self->open(self->rows[i]);
    });
    appendChild(menu.get());
    transcript = gc::make<Transcript>();
    input = gc::make<TextArea>();
    for (auto e : {input.get(), transcript.get()}) {
        e->backgroundColor = white;
        e->font_size = 16;
        e->color = text;
        e->font_face = "Microsoft YaHei UI";
        e->padding.setAll(5);
        e->caret_color = e == input.get() ? purple : 0;
        e->placeholder = "";
        appendChild(e);
    }
    input->cbOnEvent = CLOSURE([self](Event* e) {
        auto k = dynamic_cast<KeyEvent*>(e);
        if (!k || !k->isKeyDown || self->input->text_editing) return;
        if (k->char_code == VK_RETURN && !k->shift) {
            k->stopImmediatePropagation();
            if (!self->busy()) self->send();
        }
    });
    create = button("＋   新建会话", CLOSURE([self](MouseEvent*) { self->newChat(); }), true);
    setup = button("模型设置", CLOSURE([self](MouseEvent*) { self->settings(); }));
    remove = button("删除会话", CLOSURE([self](MouseEvent*) { self->erase(); }));
    copy = button("复制回复", CLOSURE([self](MouseEvent*) {
        if (self->current < 0) return;
        const auto& s = self->chats[self->current].turns.back().answer;
        Clipboard_setText(s.c_str());
        showToast(self->getWindow(), Clipboard_getText() == s ? "已复制最近一条回复" : "剪贴板不可用");
    }));
    submit = button("发送  ↑", CLOSURE([self](MouseEvent*) {
        if (self->busy()) self->cancel(); else self->send();
    }), true);
    for (int i = 0; i < 3; ++i) {
        examples[i] = button("", CLOSURE([self, i](MouseEvent*) {
            auto e = self->input.get();
            e->setValue(self->config.local ? samples[i] : prompts[i]);
            e->selection.set_collapse_pos(INT_MAX);
            e->revealSelection();
            insFocus()->focus(e);
        }));
    }
    updateList();
    refresh();
}
void Desktop::updateList() {
    rows.clear();
    for (int i = 0; i < int(chats.size()); ++i)
        if (chats[i].matches(config)) rows.push_back(i);
    menu->setSource(int(rows.size()), CLOSURE([self = pinRef(this)](int i) {
        return shortTitle(self->chats[self->rows[i]].turns.front().prompt);
    }));
    auto it = std::find(rows.begin(), rows.end(), current);
    if (it != rows.end()) menu->select(int(it - rows.begin()));
}
void Desktop::refresh() {
    bool welcome = current < 0 && !busy() && error.empty();
    transcript->visible = !welcome;
    copy->visible = remove->visible = current >= 0 && !busy();
    input->placeholder = config.local ? "输入指令，例如：查看待办" : "描述你的任务，或继续追问…";
    submit->setLabel(busy() ? "停止  ■" : "发送  ↑");
    submit->normalBg = busy() ? red : purple;
    submit->react();
    const char* actions[] = {"计算折扣", "安排待办", config.local ? "统计文字" : "润色文字"};
    for (int i = 0; i < 3; ++i) {
        examples[i]->visible = welcome;
        examples[i]->setLabel(actions[i]);
        examples[i]->react();
    }
    static_cast<Transcript*>(transcript.get())->render(current < 0 ? nullptr : &chats[current], pending,
                                                       preview.empty() ? status : preview, error);
    invalidLayout();
}
void Desktop::newChat() {
    if (busy()) return showToast(getWindow(), "请先停止当前任务");
    current = -1;
    pending.clear();
    preview.clear();
    error.clear();
    input->setValue("");
    input->selection.set_collapse_pos(0);
    updateList();
    refresh();
    insFocus()->focus(input.get());
}
void Desktop::open(int i) {
    if (i == current || i < 0 || i >= int(chats.size()) || !chats[i].matches(config)) return;
    if (busy()) {
        updateList();
        return showToast(getWindow(), "请先停止当前任务");
    }
    current = i;
    pending.clear();
    preview.clear();
    input->setValue("");
    input->selection.set_collapse_pos(0);
    error.clear();
    refresh();
    insFocus()->focus(input.get());
}
void Desktop::settings() {
    if (busy()) return showToast(getWindow(), "请先停止当前任务");
    auto changed = DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(ID_SETTINGS),
                                   HWND(getWindow()->id), dialog, LPARAM(&config));
    if (changed == IDOK) newChat();
    else if (changed == -1) showToast(getWindow(), "无法打开模型设置");
}
void Desktop::persist() {
    if (readOnly || file.empty()) return;
    try { save(file, chats); unsaved = false; } catch (...) { unsaved = true; }
}
void Desktop::erase() {
    if (busy() || current < 0) return;
    if (MessageBoxW(HWND(getWindow()->id), L"删除此会话及其中的待办？", L"Ink Agent",
                    MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES) return;
    chats.erase(chats.begin() + current);
    persist();
    newChat();
}
void Desktop::send() {
    if (busy() || input->text_editing) return;
    auto prompt = trim(input->value);
    if (prompt.empty()) return showToast(getWindow(), "请先输入任务");
    if (current < 0 && chats.size() >= 100) return showToast(getWindow(), "请先删除旧会话，最多保留 100 个会话");
    Chat chat = current < 0 ? Chat{} : chats[current];
    pending = prompt;
    preview.clear();
    error.clear();
    status = config.local ? "正在运行本地工具" : "正在连接模型";
    job = std::make_shared<Job>();
    // The worker never accesses Ink views or the GC heap. Only poll() commits on the UI thread.
    worker = std::jthread([work = job, cfg = config, chat = std::move(chat), prompt,
                            transport = transport](std::stop_token stop) mutable {
        string error;
        try {
            winrt::init_apartment();
            struct Apartment { ~Apartment() { winrt::uninit_apartment(); } } apartment;
            auto result = run(cfg, std::move(chat), prompt, stop, [work](const string& s) {
                std::lock_guard lock(work->mutex);
                work->status = s;
                work->text.clear();
                work->changed = true;
            }, transport, [work](const string& piece) {
                std::lock_guard lock(work->mutex);
                work->text += piece;
                work->changed = true;
            });
            std::lock_guard lock(work->mutex);
            work->result = std::move(result);
            return;
        } catch (const winrt::hresult_error&) { error = "模型响应格式无效，请确认服务支持 Chat Completions 和工具调用"; }
        catch (const std::runtime_error& e) { error = e.what(); }
        catch (...) { error = "任务执行失败"; }
        std::lock_guard lock(work->mutex);
        work->error = error;
    });
    input->setValue("");
    input->selection.set_collapse_pos(0);
    insFocus()->focus(input.get());
    timer = mkTimerInterval(CLOSURE([self = pinRef(this)] { self->poll(); }), 40);
    refresh();
}
void Desktop::poll() {
    if (!job) return;
    auto work = job;
    std::unique_lock lock(work->mutex);
    if (!work->result && work->error.empty()) {
        if (work->changed && !worker.get_stop_token().stop_requested()) {
            work->changed = false;
            preview = work->text;
            status = preview.empty() ? work->status : "正在生成回复…";
            lock.unlock();
            static_cast<Transcript*>(transcript.get())->updateLive(preview.empty() ? status : preview);
            invalidDraw();
        }
        return;
    }
    lock.unlock();
    timer->cancel();
    timer.reset();
    bool stopped = worker.get_stop_token().stop_requested();
    worker.join();
    job.reset();
    if (stopped || !work->result) {
        // Leave partial text visible for copying, without including it in future context.
        preview = std::move(work->text);
        error = stopped ? "已停止，未保存本轮对话或待办更改。" : work->error;
        if (input->value.empty()) {
            input->setValue(pending);
            input->selection.set_collapse_pos(INT_MAX);
            input->revealSelection();
        }
        if (preview.empty()) pending.clear();
    } else {
        pending.clear();
        preview.clear();
        if (current >= 0) chats.erase(chats.begin() + current);
        chats.insert(chats.begin(), std::move(*work->result));
        current = 0;
        persist();
        updateList();
    }
    refresh();
}
void Desktop::cancel() {
    if (!job) return;
    worker.request_stop();
    status = "正在停止…";
    refresh();
}
void Desktop::onUnmounting() {
    if (timer) timer->cancel();
    timer.reset();
    if (worker.joinable()) { worker.request_stop(); worker.join(); }
    job.reset();
}
void Desktop::onEvent(Event* e) {
    if (auto m = dynamic_cast<MouseEvent*>(e); m && m->isCapture && m->isMouseDown &&
        !dynamic_cast<EditText*>(m->target.get())) insFocus()->blur();
}
namespace {
struct Layout {
    float w, h, body, x, center, bottom, hero;
    Layout(float width, float height) : w(width), h(height), body(std::min(810.f, w - side - 72)),
        x((w + side - body) / 2), center(x + body / 2), bottom(h - 174), hero((bottom + 68) / 2) {}
};
void mark(Canvas* c, float x, float y, float size, int color) {
    c->beginPath();
    c->moveTo(x, y - size);
    c->quadTo(x + size * .14f, y - size * .14f, x + size, y);
    c->quadTo(x + size * .14f, y + size * .14f, x, y + size);
    c->quadTo(x - size * .14f, y + size * .14f, x - size, y);
    c->quadTo(x - size * .14f, y - size * .14f, x, y - size);
    c->closePath();
    c->fillColorByInt32(color);
    c->fill();
}
LRESULT CALLBACK hook(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto page = reinterpret_cast<Desktop*>(data);
    if (msg == WM_GETMINMAXINFO) {
        reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {900, 640};
        return 0;
    }
    if (msg == WM_KEYDOWN) {
        if (wp == 'N' && GetKeyState(VK_CONTROL) < 0) { page->newChat(); return 0; }
        if (wp == VK_ESCAPE && page->busy()) { page->cancel(); return 0; }
    }
    if (msg == WM_DESTROY) {
        blurInside(page);
        RemoveWindowSubclass(h, hook, id);
    }
    return DefSubclassProc(h, msg, wp, lp);
}
} // namespace
void Desktop::layoutContent(Frame* f) {
    Layout l(f->width, f->height);
    place(create.get(), 18, 84, side - 36, 42);
    menu->visible = !rows.empty();
    place(menu.get(), 14, 180, side - 24, l.h - 315);
    place(setup.get(), 18, l.h - 60, side - 36, 38);
    place(remove.get(), l.w - 120, 18, 94, 34);
    place(copy.get(), l.w - 224, 18, 94, 34);
    place(transcript.get(), l.x + 4, 90, l.body - 8, l.bottom - 108);
    place(input.get(), l.x + 15, l.bottom + 12, l.body - 30, 62);
    place(submit.get(), l.x + l.body - 106, l.bottom + 78, 90, 36);
    for (int i = 0; i < 3; ++i) place(examples[i].get(), l.center - 210 + 144 * i, l.hero + 68, 132, 42);
}
void Desktop::draw_self(Canvas* c) {
    View::draw_self(c);
    Layout l(frame.width, frame.height);
    if (l.w < 600 || l.h < 400) return;
    box(c, 0, 0, side, l.h, 0xfff6f7fb);
    box(c, side - 1, 0, 1, l.h, edge);
    box(c, 20, 22, 36, 36, purple, 11);
    mark(c, 36, 42, 12, white);
    mark(c, 46, 32, 5, 0xffcfcbff);
    label(c, 68, 39, 160, "Ink Agent", text, 23);
    label(c, 22, 158, 175, file.empty() ? "临时会话  ·  退出即清除" : "最近会话", muted, 13);
    label(c, side - 55, 158, 35, std::to_string(rows.size()), muted, 13, true);
    if (rows.empty()) label(c, 22, 200, side - 40, "发送消息后，会话将显示在这里", muted, 13);
    box(c, 18, l.h - 130, side - 36, 1, edge);
    box(c, 23, l.h - 108, 8, 8, config.local ? green : purple, 4);
    label(c, 41, l.h - 104, side - 60, config.local ? "本地工具" : config.model, text, 15);
    label(c, 23, l.h - 80, side - 44, config.local ? "离线运行  ·  未使用 AI 模型" : "Chat Completions  ·  AI 模式", muted, 12);
    box(c, side, 69, l.w - side, 1, edge);
    auto title = current < 0 ? string("新会话") : chats[current].turns.front().prompt;
    label(c, side + 30, 34, l.w - side - 270, title.substr(0, title.find_first_of("\r\n")), text, 18);
    if (!transcript->visible) {
        box(c, l.center - 33, l.hero - 121, 66, 66, pale, 21);
        mark(c, l.center - 4, l.hero - 85, 21, purple);
        mark(c, l.center + 13, l.hero - 103, 8, 0xff9889ed);
        label(c, l.x, l.hero - 14, l.body, config.local ? "先试试本地工具" : "今天想完成什么？", text, 29, true);
        label(c, l.x, l.hero + 25, l.body, config.local ? "无需联网即可使用。打开左下角的模型设置，开始 AI 对话。" :
              "我可以调用工具计算、统计文本，也能帮你拆解任务并跟进待办。", muted, 15, true);
    }
    bool focused = insFocus()->isFocus(input.get());
    box(c, l.x, l.bottom + 3, l.body, 129, 0xfff4f3fa, 17);
    box(c, l.x, l.bottom, l.body, 128, focused ? 0xff9d90ed : edge, 16);
    box(c, l.x + 1, l.bottom + 1, l.body - 2, 126, white, 15);
    label(c, l.x + 20, l.bottom + 96, l.body - 138, busy() ? status : "Enter 发送     Shift + Enter 换行", busy() ? purple : muted, 13);
    string foot = config.local ? "指令：计算、统计、时间、添加待办、查看待办、完成待办" : "发送后，近期对话和工具结果会提交至所选模型服务";
    if (readOnly) foot = "历史文件读取失败，已暂停保存以保护原始记录";
    else if (unsaved) foot = "保存失败，本次更改仅在内存中，请检查目录权限或清理历史会话";
    label(c, l.x, l.h - 23, l.body, foot, (readOnly || unsaved) ? red : muted, 12, true);
}
Ref<Window> createWindow(Desktop* page) {
    auto w = gc::make<Window>();
    w->setRootView(page);
    w->showFps = false;
    w->setTitle("Ink Agent");
    w->setSize(1140, 780);
    SetWindowSubclass(HWND(w->id), hook, 1, DWORD_PTR(page));
    return w;
}
} // namespace agent
