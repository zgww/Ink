#include "Control.h"
#include "../Core/Window.h"

namespace inkui {
void box(Canvas* c, float x, float y, float w, float h, int fill, float r) {
    if (w <= 0 || h <= 0) return;
    c->beginPath();
    if (r > 0)
        c->roundRect(x, y, w, h, std::min({r, w / 2, h / 2}));
    else
        c->rect(x, y, w, h);
    c->fillColorByInt32(fill);
    c->fill();
}
void label(Canvas* c, float x, float y, float w, const std::string& s, int color, float size, bool center,
           const char* font) {
    if (w <= 0 || s.empty()) return;
    c->save();
    c->intersectScissor(x, y - size, w, 2 * size);
    c->fontFace(font);
    c->fontSize(size);
    c->fillColorByInt32(color);
    c->textAlign((center ? CANVAS_ALIGN_CENTER : CANVAS_ALIGN_LEFT) | CANVAS_ALIGN_MIDDLE);
    c->text(center ? x + w / 2 : x, y, s.c_str());
    c->restore();
}
void place(ViewBase* v, float x, float y, float w, float h) {
    v->frame.x = x;
    v->frame.y = y;
    v->frame.setTight(std::max(w, 0.f), std::max(h, 0.f));
    v->layout(&v->frame);
}
void blurInside(Node* n) {
    for (auto p = insFocus()->getFocusNode(); p; p = p->parent.get())
        if (p == n) {
            insFocus()->blur();
            return;
        }
}
} // namespace inkui
Control::Control(float w, float h) {
    width = w;
    height = h;
    needClip = true;
}
Vec2 Control::local(float x, float y) {
    auto p = worldToLocal(x, y);
    auto r = getContentRect();
    return mkVec2(p.x - r.x, p.y - r.y);
}
void Control::startDrag(MouseEvent* e) {
    if (!drag) {
        drag = gc::make<Drag>();
        drag->moveThreshold = 1;
        drag->onDrag = CLOSURE([self = pinRef(this)](Drag* d) {
            if (d->isDragStart || d->isDragging) {
                auto p = self->local(d->currentClientPos.x, d->currentClientPos.y);
                self->dragged(p.x, p.y);
            }
            if (d->isDragEnd) {
                d->mouseEvent = nullptr;
                self->dragEnded();
            }
        });
    }
    drag->onMouseDown(e);
}
void Control::onUnmounting() {
    insFocus()->blurNode(this);
    if (drag && drag->mouseEvent) {
        auto win = drag->mouseEvent->window;
        if (win && win->rootView) win->rootView->removeListener(drag.get());
        drag->mouseEvent = nullptr;
    }
}
void Control::onEvent(Event* e) {
    if (auto m = dynamic_cast<MouseEvent*>(e)) {
        if (m->isCapture) return;
        if (dynamic_cast<MouseLeaveEvent*>(m)) {
            move(-1, -1);
            return;
        }
        if (auto w = dynamic_cast<WheelEvent*>(m); w && w->deltaY && wheel(w->deltaY)) {
            e->stopPropagation();
            return;
        }
        if (m->target && m->target != this) return;
        auto p = local(m->clientX, m->clientY);
        if (m->isMouseMove) move(p.x, p.y);
        if (m->isMouseDown && m->button == 0 && p.x >= 0 && p.x < cw() && p.y >= 0 && p.y < ch()) {
            if (focusable) insFocus()->focus(this);
            press(p.x, p.y, m);
        }
    } else if (auto k = dynamic_cast<KeyEvent*>(e);
               k && k->isKeyDown && !k->ctrl && !k->alt && key(k->char_code))
        e->stopPropagation();
    else if (dynamic_cast<FocusEvent*>(e))
        invalidDraw();
}
void Control::draw_self(Canvas* c) {
    View::draw_self(c);
    auto r = getContentRect_baseViewRect();
    if (r.w <= 0 || r.h <= 0) return;
    c->save();
    c->translate(r.x, r.y);
    c->intersectScissor(0, 0, r.w, r.h);
    paint(c, r.w, r.h);
    if (insFocus()->isFocus(this) && r.w > 4 && r.h > 4) {
        c->beginPath();
        c->roundRect(1, 1, r.w - 2, r.h - 2, 4);
        c->strokeWidth(1);
        c->strokeColorByInt32(accent);
        c->stroke();
    }
    c->restore();
}
