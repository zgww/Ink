#pragma once
#pragma push_macro("small")
#undef small
#include <vterm.h>
#pragma pop_macro("small")
#include "Core/View.h"
#include "Core/Window.h"
#include "Core/Timer.h"
#include "Session.h"
#include <deque>
#include <vector>

class KeyEvent;
namespace cmd {
class Terminal final : public View {
public:
    Terminal();
    ~Terminal() override;
    void draw_self(Canvas* canvas) override;
    void onEvent(Event* e) override;
    void windowEvent(Event* e);
    void tick();
    void shutdown();
    void feed(std::string_view bytes);
    std::string text() const;
    bool active = false;
    int cols = 0, rows = 0;
    std::string status;
private:
    using Line = std::vector<VTermScreenCell>;
    std::deque<Line> history;
    Session session;
    VTerm* vt = nullptr;
    VTermScreen* screen = nullptr;
    Ref<Timer> timer{this};
    int scroll = 0, anchor = -1, edge = -1;
    int font = 17;
    float cw = 9, ch = 23;
    bool caret = true, focused = false, selecting = false, alternate = false;
    std::string composition;
    void start();
    void fit(Canvas* canvas);
    void key(KeyEvent& key);
    void send(std::string_view input);
    void paste();
    void copy();
    void moveScroll(int lines);
    void selectAt(float x,float y,bool begin);
    VTermScreenCell cell(int r,int c) const;
    std::string extract(int first,int last) const;
    void drawLine(Canvas* canvas,int row);
};
Ref<Window> createWindow();
}
