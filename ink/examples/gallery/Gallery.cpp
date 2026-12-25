#include "Gallery.h"
#include "Core/Clipboard.h"
#include "Naga/Utf8Util.h"
#include <commctrl.h>

namespace gallery {
using namespace inkui;
namespace {
const std::vector<std::string> categories = {"全部",       "基础控件", "输入与编辑",
                                             "导航与布局", "数据展示", "状态与反馈"};
constexpr int teal = 0xff087963;
class ReadOnlySource final : public CodeEditor {
    void onEvent(Event* e) override {
        if (dynamic_cast<TextEventBase*>(e)) return;
        if (auto k = dynamic_cast<KeyEvent*>(e)) {
            int n = k->char_code;
            if (n == VK_RETURN || n == VK_BACK || n == VK_DELETE || (k->ctrl && (n == 'V' || n == 'X')))
                return;
        }
        CodeEditor::onEvent(e);
    }
};
class Directory final : public VirtualList {
    void drawRow(Canvas* c, int i, float y, float w) override {
        auto s = rowText->invoke(i);
        auto p = s.find('\n');
        bool active = i == current;
        if (active) box(c, 0, y + 6, 3, 20, accent, 2);
        label(c, 13, y + 16, 90, s.substr(0, p), active ? accent : text, 14);
        label(c, 105, y + 16, w - 108, s.substr(p + 1), active ? accent : muted, 12, false, "Consolas");
    }
};
Ref<Button> action(const char* title, Ref<Closure<void(MouseEvent*)>> fn, bool primary = false) {
    auto b = gc::make<Button>();
    b->setLabel(title);
    b->fontSize = 13;
    b->onClick = fn;
    b->normalBg = primary ? accent : surface;
    b->hoverBg = primary ? 0xff1548b2 : tint;
    b->labelColor = primary ? white : accent;
    b->react();
    return b;
}
LRESULT CALLBACK windowHook(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto page = reinterpret_cast<Gallery*>(data);
    if (msg == WM_GETMINMAXINFO) {
        reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {984, 708};
        return 0;
    }
    if (msg == WM_KEYDOWN && GetKeyState(VK_CONTROL) < 0) {
        if (wp == 'F') {
            page->focusSearch();
            return 0;
        }
        if (wp == VK_TAB) {
            page->step(GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
            return 0;
        }
    }
    if (msg == WM_DESTROY) {
        blurInside(page);
        RemoveWindowSubclass(hwnd, windowHook, id);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}
} // namespace
Gallery::Gallery() {
    backgroundColor = 0xfff3f6fa;
    needClip = true;
    auto self = pinRef(this);
    search = gc::make<SearchBox>();
    search->placeholder = "搜索控件   Ctrl+F";
    search->onValueChanged = CLOSURE([self](EditText*) { self->filter(); });
    search->onSearch = CLOSURE([self](std::string) {
        if (!self->matches.empty()) {
            self->open(self->matches.front());
            insFocus()->focus(self->menu.get());
        }
    });
    menu = gc::make<Directory>();
    menu->cursor = "pointer";
    menu->onChanged = CLOSURE([self](int i) {
        if (i >= 0 && i < int(self->matches.size()) && self->matches[i] != self->index)
            self->open(self->matches[i]);
    });
    groups = gc::make<SegmentedControl>();
    groups->setItems(categories);
    groups->onChanged = CLOSURE([self](int) {
        self->search->setValue("");
        self->search->selection.set_collapse_pos(0);
        self->search->draw_offset = 0;
        self->filter();
    });
    source = gc::make<ReadOnlySource>();
    source->font_size = 14;
    source->backgroundColor = 0xfffbfcfe;
    reset = action("重置示例", CLOSURE([self](MouseEvent*) { self->open(self->index); }));
    copy = action("复制代码", CLOSURE([self](MouseEvent*) {
                      self->record(self->copyCode(self->source->value) ? "已复制示例代码" : "剪贴板不可用");
                  }),
                  true);
    clear = action("清空", CLOSURE([self](MouseEvent*) {
                       self->events.clear();
                       self->invalidDraw();
                   }));
    appendChild(search.get());
    appendChild(menu.get());
    appendChild(groups.get());
    appendChild(source.get());
    appendChild(reset.get());
    appendChild(copy.get());
    appendChild(clear.get());
    filter();
    for (int i = 0; i < int(catalog().size()); ++i)
        if (catalog()[i].name == "DataGrid") open(i);
}
bool Gallery::copyCode(const std::string& code) {
    Clipboard_setText(code.c_str());
    return Clipboard_getText() == code;
}
void Gallery::filter() {
    auto lower = [](std::string s) {
        for (char& c : s)
            if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        return s;
    };
    matches.clear();
    auto q = lower(search->value);
    for (int i = 0; i < int(catalog().size()); ++i) {
        auto& e = catalog()[i];
        if (groups->selected() > 0 && categories[groups->selected()] != e.group) continue;
        if (q.empty() ||
            lower(e.name + " " + e.group + " " + e.title + " " + e.hint).find(q) != std::string::npos)
            matches.push_back(i);
    }
    menu->setSource(int(matches.size()), CLOSURE([self = pinRef(this)](int i) {
                        auto& e = catalog()[self->matches[i]];
                        return e.title + "\n" + e.name;
                    }));
    auto it = std::find(matches.begin(), matches.end(), index);
    if (it != matches.end())
        menu->select(int(it - matches.begin()));
    else if (!matches.empty())
        open(matches.front());
    invalidDraw();
}
void Gallery::record(std::string message) {
    for (auto& c : message)
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    events.insert(events.begin(), std::format("{:02}   {}", ++serial, message));
    if (events.size() > 16) events.pop_back();
    invalidDraw();
}
void Gallery::open(int i) {
    if (i < 0 || i >= int(catalog().size())) return;
    if (sample) {
        if (catalog()[index].name == "Toast") dismissToast(getWindow());
        blurInside(sample.get());
        removeChild(sample.get());
    }
    if (adjust) {
        blurInside(adjust.get());
        removeChild(adjust.get());
        adjust = nullptr;
    }
    index = i;
    const auto& e = catalog()[i];
    sample = e.create();
    appendChild(sample.get());
    wire();
    if (adjust) appendChild(adjust.get());
    source->setValue(e.code);
    source->selection.set_collapse_pos(0);
    source->revealSelection();
    events.clear();
    serial = 0;
    record("加载  " + e.name);
    invalidLayout();
    auto it = std::find(matches.begin(), matches.end(), i);
    if (it != matches.end()) menu->select(int(it - matches.begin()));
}
void Gallery::focusSearch() {
    insFocus()->focus(search.get());
    search->selection.set_collapse_pos(0);
    search->selection.set_end(INT_MAX);
    search->invalidDraw();
}
void Gallery::step(int d) {
    if (matches.empty()) return;
    int n = int(matches.size());
    open(matches[(menu->selected() + d % n + n) % n]);
}
void Gallery::layoutContent(Frame* f) {
    float w = f->width, h = f->height;
    left = side + 24;
    body = w - left - 24;
    divider = std::clamp(h * .59f, 389.f, 482.f);
    logWidth = std::clamp(body * .32f, 224.f, 360.f);
    place(search.get(), 15, 71, side - 30, 38);
    place(menu.get(), 12, 156, side - 21, h - 200);
    place(groups.get(), left, 14, std::min(body, 740.f), 39);
    place(reset.get(), w - 138, 86, 94, 32);
    float center = 158 + (divider - 158) / 2;
    float sw = std::min(sample->width, body - 52),
          sh = std::min(sample->height, divider - 177 - (adjust ? 48 : 0));
    if (dynamic_cast<EditText*>(sample.get()) && !dynamic_cast<SearchBox*>(sample.get())) {
        sample->radius.setAll(6);
        sample->border.setAll(1, edge);
    }
    place(sample.get(), left + (body - sw) / 2, center - sh / 2 - (adjust ? 24 : 0), sw, sh);
    if (adjust)
        place(adjust.get(), left + (body - adjust->width) / 2, center + sh / 2, adjust->width,
              adjust->height);
    float codeWidth = body - logWidth - 16;
    place(copy.get(), left + codeWidth - 108, divider + 28, 90, 31);
    place(clear.get(), w - 102, divider + 28, 60, 31);
    place(source.get(), left + 1, divider + 71, codeWidth - 2, h - divider - 96);
}
void Gallery::draw_self(Canvas* c) {
    View::draw_self(c);
    float w = frame.width, h = frame.height;
    if (w < 500 || h < 400) return;
    box(c, 0, 0, side, h, white);
    box(c, side - 1, 0, 1, h, edge);
    box(c, 18, 17, 34, 34, accent, 9);
    for (int i = 0; i < 4; ++i)
        box(c, 25 + i % 2 * 12, 24 + i / 2 * 12, 8, 8, i == 3 ? 0xff9cdad8 : white, 2);
    label(c, 65, 34, 190, "Ink Gallery", text, 22);
    label(c, 20, 134, 140, "控件目录", muted, 13);
    label(c, side - 86, 134, 70, std::format("{} / {}", matches.size(), catalog().size()), muted, 12, true,
          "Consolas");
    label(c, 21, h - 22, side - 30, "Ctrl+Tab   切换示例", muted, 13);
    box(c, side, 0, w - side, 67, white);
    box(c, side, 66, w - side, 1, edge);
    const auto& e = catalog()[index];
    float x = left + Utf8Util_length(e.title.c_str()) * 23 + 15;
    label(c, left, 101, x - left, e.title, text, 22);
    label(c, x, 103, w - x - 155, e.name, accent, 17, false, "Consolas");
    label(c, left, 135, body, matches.empty() ? "没有匹配项，当前保留上一个示例。" : e.hint, muted, 14);
    auto card = [&](float x, float y, float cw, float ch) {
        box(c, x, y, cw, ch, edge, 10);
        box(c, x + 1, y + 1, cw - 2, ch - 2, white, 9);
    };
    card(left, 158, body, divider - 158);
    if (!sample->visible) label(c, left, 210, body, "提示已关闭", muted, 14, true);
    float codeWidth = body - logWidth - 16, logX = w - 24 - logWidth;
    card(left, divider + 16, codeWidth, h - divider - 40);
    card(logX, divider + 16, logWidth, h - divider - 40);
    label(c, left + 18, divider + 43, codeWidth - 138, "C++ 示例", text, 16);
    label(c, logX + 16, divider + 43, logWidth - 96, "事件记录", text, 16);
    box(c, left + 1, divider + 70, codeWidth - 2, 1, edge);
    box(c, logX + 1, divider + 70, logWidth - 2, 1, edge);
    float y = divider + 94;
    if (events.empty()) label(c, logX + 16, y, logWidth - 32, "操作控件后在这里查看事件", muted, 13);
    for (auto& line : events) {
        if (y > h - 38) break;
        label(c, logX + 16, y, logWidth - 32, line, y == divider + 94 ? teal : muted, 13);
        y += 27;
    }
}
void Gallery::onEvent(Event* e) {
    if (auto m = dynamic_cast<MouseEvent*>(e); m && m->isCapture && m->isMouseDown) {
        if (!dynamic_cast<EditText*>(m->target.get())) insFocus()->blur();
    }
}
Ref<Window> createWindow(Gallery* page) {
    auto window = gc::make<Window>();
    window->setRootView(page);
    window->showFps = false;
    window->setSize(1230, 820);
    window->setTitle("Ink Gallery");
    SetWindowSubclass(HWND(window->id), windowHook, 1, DWORD_PTR(page));
    return window;
}
} // namespace gallery
