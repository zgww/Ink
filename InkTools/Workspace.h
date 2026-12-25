#pragma once
#include "Core/Window.h"
#include "View/TextArea.h"
#include <algorithm>
#include <deque>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <vector>
#include <winrt/base.h>

namespace studio {
namespace fs = std::filesystem;
using std::string, std::vector, std::format;
using winrt::to_string, winrt::to_hstring;
using Path = fs::path;
using Action = std::function<void()>;
constexpr int paper = 0xffffffff, ink = 0xff203047, muted = 0xff617388, edge = 0xffdce3ed, fog = 0xfff4f7fb,
              blue = 0xff245eda, sky = 0xffe5efff, green = 0xff087963, red = 0xffbd3749;
constexpr float top = 60, footer = 30;
void box(Canvas*, float x, float y, float w, float h, int color, float radius = 0);
void line(Canvas*, float x, float y, float xx, float yy, int color, float width = 1);
void label(Canvas*, float x, float y, const string&, int color = ink, float size = 14, float limit = 0,
           bool mono = false);
void place(View*, float x, float y, float w, float h);
string read(const Path& path, size_t max = 8 * 1024 * 1024);
void write(const Path& path, const string& text);
inline string utf(const Path& p) {
    return to_string(p.native());
}
inline string nameOf(const Path& p) {
    return utf(p.filename());
}
inline void require(bool ok, const string& why) {
    if (!ok) throw std::runtime_error(why);
}
void set(EditText* e, const string& value, bool select = false);

class Workspace : public View {
    struct Tool {
        string title;
        Action run;
        float x, w;
        bool primary;
    };
    vector<Tool> tools;
    int hoverTool = -1;
    int hit(float x, float y) const;
    string title;

  public:
    int accent;
    Path file;
    string status, info;
    bool dirty = false, failed = false;
    float W = 0, H = 0;
    Workspace(string title, int accent = blue);
    void tool(string text, Action action, bool primary = false);
    void run(Action action);
    void notice(string text, bool error = false);
    bool discard();
    Path choose(const wchar_t* ext = L"", bool save = false);
    Path folder();
    HWND hwnd() { return HWND(getWindow()->id); }
    template <class T = EditText> T* input(const string& hint, bool mono = false) {
        auto e = gc::make<T>();
        e->placeholder = hint;
        e->font_size = 15;
        e->font_face = mono ? "Consolas" : "sans";
        e->color = ink;
        e->caret_color = accent;
        e->padding.setAll(8);
        e->backgroundColor = paper;
        e->border.setAll(1, edge);
        e->radius.setAll(5);
        e->width = e->height = NAN_F;
        appendChild(e.get());
        return e.get();
    }
    virtual void start() {}
    virtual void open(const Path&) = 0;
    virtual void browse();
    virtual void save(bool as) {}
    virtual void arrange() {}
    virtual void paint(Canvas*) = 0;
    virtual void mouse(MouseEvent&, float x, float y) {}
    virtual void endDrag() {}
    virtual bool canClose() { return true; }
    virtual bool key(int vk, bool ctrl, bool shift) { return false; }
    virtual void cleanup() {}
    void layoutContent(Frame*) override;
    void draw_self(Canvas*) override;
    void onEvent(Event*) override;
    void updateTitle();
};
Ref<Window> mount(Ref<Workspace> app, const vector<Path>& args);
Ref<Workspace> code(), database(), flow(), diff(), svg(), pdf(), sheet(), graph(), board(), disk(), kanban();
Ref<Workspace> files(), gantt(), charts(), mind(), json();
TextArea* sourceInput(Workspace& owner);
} // namespace studio
