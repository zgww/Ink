#pragma once
#include "Core/View.h"
#include "Core/Image.h"
#include "Capture.h"

namespace snip {
enum class Mode { screenshot, ocr, color, region };
bool showOverlay(Mode mode, Ref<Closure<void(Pixels)>> done = nullptr);

class SnipView final : public View {
    enum Action {
        none, full, reset, cancel, save, copy, copyImage,
        pen, line, rectangle, arrow,
        colorBlack, colorRed, colorBlue, colorYellow
    };
    struct Annotation {
        enum Kind { freehand, line, rectangle, arrow } kind;
        POINT start{}, end{};
        std::vector<POINT> points;
        uint32_t color = 0xff202020;
    };
    enum Drag { idle = 0, left = 1, right = 2, top = 4, bottom = 8, move = 16, create = 32 };
    Pixels pixels, result;
    Mode mode;
    Ref<Image> background{this};
    RECT bounds{}, box{}, original{}, monitor{};
    POINT start{}, pointer{};
    int drag = idle;
    Action pressed = none;
    bool ready = false;
    Annotation::Kind tool = Annotation::freehand;
    bool toolActive = false;
    bool painting = false;
    uint32_t annotationColor = 0xff202020;
    std::vector<Annotation> annotations;
    Annotation current{};
    DWORD lastClick = 0;
    POINT clickAt{};
    float scale = 1;
    RECT toolbar() const;
    Action button(POINT p) const;
    int hit(POINT p) const;
    void shift(RECT from, int x, int y);
    void update(POINT point);
    void perform(Action action);
    Pixels selectedResult() const;
    void drawToolbar(Canvas* c);
    void drawLoupe(Canvas* c);
public:
    explicit SnipView(Pixels image, Mode mode = Mode::screenshot);
    Pixels takeResult() { return std::move(result); }
    RECT selection() const { return box; }
    RECT toolbarBoundsForTest() const { return toolbar(); }
    void pointerEvent(UINT message, POINT p);
    void endDrag();
    void key(Event* e);
    void draw_self(Canvas* c) override;
};
}
