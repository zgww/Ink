#include "Drawer.h"
#include "../Core/Window.h"
#include <windows.h>
using namespace inkui;
namespace {
constexpr float header = 40;
}
Drawer::Drawer() : SlidingControl(580, 225) {
    backgroundColor = white;
    border.setAll(1, edge);
    radius.setAll(7);
}
void Drawer::replace(Ref<View>& slot, View* view) {
    if (slot == view || (view && view->parent)) return;
    for (Node* p = this; p; p = p->parent.get())
        if (p == view) return;
    if (slot) {
        blurInside(slot.get());
        removeChild(slot.get());
    }
    slot = pinRef(view);
    if (view) appendChild(view);
    invalidLayout();
}
void Drawer::setContent(View* view) { replace(content, view); }
void Drawer::setPanel(View* view) {
    replace(panel, view);
    if (panel) panel->visible = opened;
}
void Drawer::setSide(Side side) {
    edgeSide = side;
    invalidLayout();
}
void Drawer::setOpen(bool value) {
    bool changed = value != opened;
    opened = value;
    auto hidden = value ? content.get() : panel.get();
    if (hidden) blurInside(hidden);
    slideTo(value ? 1.f : 0.f);
    if (changed && onChanged) onChanged->invoke(value);
}
float Drawer::panelSize(float w) const {
    return std::min(w, std::max(80.f, panelWidth));
}
float Drawer::panelX(float w) const {
    return edgeSide == Side::Left ? (offset - 1) * panelSize(w) : w - offset * panelSize(w);
}
void Drawer::layoutContent(Frame* f) {
    if (content) place(content.get(), 0, header, f->width, f->height - header);
    if (panel) {
        panel->visible = offset > 0;
        if (panel->visible)
            place(panel.get(), panelX(f->width), header, panelSize(f->width), f->height - header);
    }
}
void Drawer::paint(Canvas* c, float w, float) {
    box(c, 0, 0, w, header, surface);
    float x = edgeSide == Side::Left ? 0 : w - header;
    label(c, x, 20, header, "\uE700", accent, 17, true, "Segoe MDL2 Assets");
    if (offset == 0) label(c, edgeSide == Side::Left ? header : 16, 20, w - 56, title, text, 15);
}
void Drawer::draw_children(Canvas* c) {
    float w = cw(), h = ch();
    if (w <= 0 || h <= 0) return;
    c->save();
    c->intersectScissor(0, 0, w, h);
    if (content && content->visible) content->draw(c);
    if (offset > 0) {
        float x = panelX(w), width = panelSize(w);
        box(c, 0, 0, w, h, (unsigned(88 * offset) << 24) | 0x14243d);
        box(c, x, 0, width, h, white);
        label(c, x + 16, 20, width - 56, title, text, 15);
        label(c, x + width - header, 20, header, "×", muted, 21, true);
        box(c, x, header - 1, width, 1, edge);
        if (panel && panel->visible && h > header) {
            c->intersectScissor(x, header, width, h - header);
            panel->draw(c);
        }
    }
    c->restore();
}
ViewBase* Drawer::hitTestChildren(float x, float y) {
    auto p = local(x, y);
    if (p.x < 0 || p.x >= cw() || p.y < header || p.y >= ch()) return nullptr;
    if (offset > 0 || opened) {
        if (offset != 1 || !opened || p.x < panelX(cw()) || p.x >= panelX(cw()) + panelSize(cw()))
            return nullptr;
        return panel && panel->visible ? panel->hitTest(x, y) : nullptr;
    }
    return content && content->visible ? content->hitTest(x, y) : nullptr;
}
void Drawer::press(float x, float y, MouseEvent* m) {
    float relative = x - panelX(cw());
    if (opened && (relative < 0 || relative >= panelSize(cw()) || (y < header && relative >= panelSize(cw()) - header)))
        return setOpen(false);
    if (y >= header) return;
    initial = offset;
    downX = x;
    moved = false;
    startDrag(m);
}
void Drawer::dragged(float x, float) {
    if (!moved && std::abs(x - downX) < 4) return;
    moved = true;
    float dx = edgeSide == Side::Left ? x - downX : downX - x;
    snapTo(std::clamp(initial + dx / std::max(1.f, panelSize(cw())), 0.f, 1.f));
}
void Drawer::dragEnded() { setOpen(moved ? offset >= .5f : !opened); }
bool Drawer::key(int k) {
    if (k == VK_ESCAPE && opened) setOpen(false);
    else if (k == VK_RETURN || k == VK_SPACE) toggle();
    else if (k == VK_LEFT || k == VK_RIGHT) setOpen((k == VK_RIGHT) == (edgeSide == Side::Left));
    else return false;
    return true;
}
void Drawer::onListenerEvent(Event* e) {
    auto k = dynamic_cast<KeyEvent*>(e);
    if (!opened || !k || !k->isKeyDown || k->isStopPropagation || k->char_code != VK_ESCAPE) return;
    for (auto p = insFocus()->getFocusNode(); p; p = p->parent.get()) {
        if (p == this) {
            k->stopPropagation();
            setOpen(false);
            return;
        }
    }
}
void Drawer::onMounted() {
    keyWindow = ownerWindow;
    if (keyWindow) keyWindow->addListenerOnce(this);
    snapTo(opened ? 1.f : 0.f);
}
void Drawer::onUnmounting() {
    if (keyWindow) keyWindow->removeListener(this);
    keyWindow.reset();
    SlidingControl::onUnmounting();
}
