#include "Navigation.h"
#include <windows.h>
using namespace inkui;
ChoiceBar::ChoiceBar(Kind k) : Control(360, 40), kind(k) {
    cursor = "pointer";
}
void ChoiceBar::setItems(std::vector<std::string> labels) {
    items = std::move(labels);
    hot = -1;
    current = items.empty() ? -1 : kind == Kind::Path ? int(items.size()) - 1 : 0;
    invalidLayout();
}
void ChoiceBar::select(int i) {
    if (i < 0 || i >= int(items.size()) || i == current) return;
    if (kind == Kind::Tabs && current >= 0 && current < getChildrenCount()) blurInside(getChild(current));
    current = i;
    invalidLayout();
    if (onChanged) onChanged->invoke(i);
}
void ChoiceBar::activate(int i) {
    if (i < 0 || i >= int(items.size())) return;
    select(i);
    if (onInvoked) onInvoked->invoke(i);
}
bool ChoiceBar::key(int k) {
    if (items.empty()) return false;
    if (k == VK_SPACE || k == VK_RETURN) {
        activate(current);
        return true;
    }
    int last = int(items.size()) - 1;
    if (k == VK_LEFT || k == VK_RIGHT)
        select(std::clamp(current + (k == VK_LEFT ? -1 : 1), 0, last));
    else if (k == VK_HOME || k == VK_END)
        select(k == VK_HOME ? 0 : last);
    else
        return false;
    return true;
}
void ChoiceBar::move(float x, float y) {
    int i = x < 0 || x >= cw() || y < 0 || (kind == Kind::Tabs && y >= 40) || items.empty()
                ? -1
                : int(x / cw() * items.size());
    if (i != hot) {
        hot = i;
        invalidDraw();
    }
}
void ChoiceBar::press(float x, float y, MouseEvent*) {
    move(x, y);
    activate(hot);
}
void ChoiceBar::paint(Canvas* c, float w, float h) {
    if (items.empty()) return;
    if (kind == Kind::Tabs) {
        h = std::min(h, 40.f);
        box(c, 0, h - 1, w, 1, edge);
    }
    if (kind == Kind::Segments || kind == Kind::Commands) box(c, 0, 0, w, h, surface, 8);
    float step = w / items.size();
    for (int i = 0; i < int(items.size()); ++i) {
        float x = i * step;
        bool on = i == current;
        if (kind == Kind::Radio) {
            box(c, x + 6, h / 2 - 9, 18, 18, on ? accent : muted, 9);
            box(c, x + 8, h / 2 - 7, 14, 14, white, 7);
            if (on) box(c, x + 11, h / 2 - 4, 8, 8, accent, 4);
            label(c, x + 32, h / 2, step - 34, items[i], on || i == hot ? accent : text);
            continue;
        }
        if (kind == Kind::Path && i) label(c, x - 8, h / 2, 16, "›", muted, 20, true);
        if (kind == Kind::Tabs && on) box(c, x + 4, h - 3, step - 8, 3, accent, 1);
        bool filled = kind == Kind::Segments && on;
        if (filled || i == hot || (kind == Kind::Commands && on && insFocus()->isFocus(this)))
            box(c, x + 3, 3, step - 6, h - 6, filled ? accent : tint, 6);
        label(c, x + 8, h / 2, step - 16, items[i],
              filled                                       ? white
              : i == hot || (on && kind != Kind::Commands) ? accent
                                                           : text,
              14, true);
    }
}
void TabView::addPage(const std::string& title, View* page) {
    if (!page || page == this || page->parent == this) return;
    items.push_back(title);
    appendChild(page);
    page->visible = items.size() == 1;
    if (current < 0) current = 0;
    invalidLayout();
}
void TabView::removePage(int i) {
    if (i < 0 || i >= int(items.size())) return;
    bool notify = i <= current;
    blurInside(getChild(i));
    items.erase(items.begin() + i);
    removeChildAt(i);
    hot = -1;
    if (i < current || current == int(items.size())) --current;
    invalidLayout();
    if (notify && onChanged) onChanged->invoke(current);
}
void TabView::layoutContent(Frame* f) {
    for (int i = 0; i < getChildrenCount(); ++i)
        if (auto v = getChildAsView(i)) {
            v->visible = i == current;
            if (v->visible) place(v, 0, 40, f->width, f->height - 40);
        }
}
int Pagination::slots(float w) const {
    return std::min(count, std::clamp(int(w / 42) - 2, 1, 9));
}
int Pagination::first(float w) const {
    return std::clamp(current - slots(w) / 2, 1, count - slots(w) + 1);
}
void Pagination::setPageCount(int n) {
    count = std::max(1, n);
    setPage(current);
    invalidDraw();
}
void Pagination::setPage(int n) {
    n = std::clamp(n, 1, count);
    if (current == n) return;
    current = n;
    invalidDraw();
    if (onChanged) onChanged->invoke(n);
}
bool Pagination::key(int k) {
    if (k != VK_LEFT && k != VK_RIGHT) return false;
    if (k == VK_LEFT)
        setPage(current - 1);
    else if (current < count)
        setPage(current + 1);
    return true;
}
void Pagination::press(float x, float, MouseEvent*) {
    int i = int(x / cw() * (slots(cw()) + 2));
    if (!i || i > slots(cw()))
        key(i ? VK_RIGHT : VK_LEFT);
    else
        setPage(first(cw()) + (i - 1));
}
void Pagination::paint(Canvas* c, float w, float h) {
    int n = slots(w);
    float step = w / (n + 2);
    label(c, 0, h / 2, step, "‹", muted, 22, true);
    label(c, w - step, h / 2, step, "›", muted, 22, true);
    for (int i = 0; i < n; ++i) {
        int p = first(w) + i;
        float x = (i + 1) * step;
        if (p == current) box(c, x + 2, 2, step - 4, h - 4, accent, 6);
        label(c, x, h / 2, step, std::to_string(p), p == current ? white : text, 14, true);
    }
}
void SplitView::setRatio(float v) {
    if (!std::isfinite(v)) return;
    v = std::clamp(v, .1f, .9f);
    if (v == split) return;
    split = v;
    invalidLayout();
    if (onChanged) onChanged->invoke(split);
}
void SplitView::layoutContent(Frame* f) {
    cursor = vertical ? "sizens" : "sizewe";
    float w = f->width, h = f->height, pos = (vertical ? h : w) * split;
    if (getChildrenCount() > 0)
        if (auto a = getChildAsView(0)) place(a, 0, 0, vertical ? w : pos - 5, vertical ? pos - 5 : h);
    if (getChildrenCount() > 1)
        if (auto b = getChildAsView(1))
            place(b, vertical ? 0 : pos + 5, vertical ? pos + 5 : 0, vertical ? w : w - pos - 5,
                  vertical ? h - pos - 5 : h);
}
void SplitView::press(float x, float y, MouseEvent* m) {
    if (std::abs((vertical ? y : x) - (vertical ? ch() : cw()) * split) <= 6) startDrag(m);
}
void SplitView::dragged(float x, float y) {
    setRatio(vertical ? y / ch() : x / cw());
}
bool SplitView::key(int k) {
    if (k != (vertical ? VK_UP : VK_LEFT) && k != (vertical ? VK_DOWN : VK_RIGHT)) return false;
    setRatio(split + (k == VK_UP || k == VK_LEFT ? -.03f : .03f));
    return true;
}
void SplitView::paint(Canvas* c, float w, float h) {
    if (vertical)
        box(c, w / 2 - 18, h * split - 2, 36, 4, muted, 2);
    else
        box(c, w * split - 2, h / 2 - 18, 4, 36, muted, 2);
}
void Expander::setExpanded(bool v) {
    if (open == v) return;
    open = v;
    if (!open && getChildrenCount()) blurInside(getChild(0));
    invalidLayout();
    if (onChanged) onChanged->invoke(open);
}
void Expander::layoutContent(Frame* f) {
    if (!open) f->setHeight(40);
    if (getChildrenCount())
        if (auto v = getChildAsView(0)) {
            v->visible = open;
            if (open) place(v, 0, 40, f->width, f->height - 40);
        }
}
void Expander::press(float, float y, MouseEvent*) {
    if (y < 40) setExpanded(!open);
}
bool Expander::key(int k) {
    if (k != VK_RETURN && k != VK_SPACE) return false;
    setExpanded(!open);
    return true;
}
void Expander::paint(Canvas* c, float w, float) {
    box(c, 0, 0, w, 40, surface, 6);
    label(c, 0, 20, 40, open ? "⌄" : "›", accent, 20, true);
    label(c, 40, 20, w - 50, title);
}
