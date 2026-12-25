#pragma once
#include "../Core/View.h"
#include "../Core/Focus.h"
#include "../Core/KeyEvent.h"
#include "../Core/Canvas.h"
#include "Drag.h"

// Shared interaction and drawing for owner-drawn Ink controls. Coordinates below
// are relative to the view's content box, including when nested or transformed.
namespace inkui {
constexpr int text = 0xff1d3046, muted = 0xff61738b, surface = 0xfff2f5f9, edge = 0xffdce4ed,
              white = 0xffffffff, accent = 0xff285ed6, tint = 0xffe7efff;
void box(Canvas*, float x, float y, float w, float h, int fill, float radius = 0);
void label(Canvas*, float x, float y, float w, const std::string&, int color = text, float size = 14,
           bool center = false, const char* font = "sans");
void place(ViewBase*, float x, float y, float w, float h);
void blurInside(Node*);
} // namespace inkui

class Control : public View {
    Ref<Drag> drag{this};

  protected:
    virtual void paint(Canvas*, float w, float h) = 0;
    virtual void press(float x, float y, MouseEvent*) {}
    virtual void move(float x, float y) {}
    virtual bool key(int code) { return false; }
    virtual bool wheel(float delta) { return false; }
    virtual void dragged(float x, float y) {}
    virtual void dragEnded() {}
    void startDrag(MouseEvent*);
    Vec2 local(float x, float y);
    float cw() { return getContentRect().w; }
    float ch() { return getContentRect().h; }

  public:
    int accent = inkui::accent;
    bool focusable = true;
    Control(float w, float h);
    void onEvent(Event*) override;
    void draw_self(Canvas*) override;
    void onUnmounting() override;
};
