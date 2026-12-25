#include "NavigationPane.h"
#include "Naga/Utf8Util.h"
#include <windows.h>
using namespace inkui;
namespace {
constexpr float head = 39, row = 36, groupHeight = 24;
}
NavigationPane::NavigationPane() : Control(580, 260) {
    backgroundColor = white;
    border.setAll(1, edge);
    radius.setAll(8);
}
void NavigationPane::addItem(std::string label, std::string icon, std::string group, View* page) {
    if (page) {
        if (page->parent) return;
        for (Node* p = this; p; p = p->parent.get())
            if (p == page) return;
    }
    if (icon.empty()) icon = Utf8Util::substr(label, 0, 1);
    items.push_back({std::move(label), std::move(icon), std::move(group), page ? getChildrenCount() : -1});
    if (current < 0) current = 0;
    if (page) {
        page->visible = items.size() == 1;
        appendChild(page);
    }
    invalidLayout();
}
void NavigationPane::clear() {
    blurInside(this);
    while (getChildrenCount())
        removeChildAt(getChildrenCount() - 1);
    items.clear();
    current = hot = -1;
    scroll = extent = 0;
    invalidLayout();
}
void NavigationPane::select(int i) {
    if (i < 0 || i >= int(items.size())) return;
    reveal = true;
    invalidLayout();
    if (current == i) return;
    if (current >= 0 && items[current].page >= 0) {
        auto previous = getChildAsView(items[current].page);
        blurInside(previous);
        previous->visible = false;
    }
    current = i;
    if (items[i].page >= 0) getChildAsView(items[i].page)->visible = true;
    if (onChanged) onChanged->invoke(i);
}
void NavigationPane::setCollapsed(bool value) {
    if (compact == value) return;
    compact = value;
    reveal = true;
    hot = -1;
    invalidLayout();
    if (onCollapsed) onCollapsed->invoke(value);
}
float NavigationPane::menuWidth(float w) {
    if (compact) return std::min(w, 52.f);
    return getChildrenCount() ? std::min(w * .55f, std::max(86.f, paneWidth)) : w;
}
void NavigationPane::layoutContent(Frame* f) {
    float y = 0;
    for (int i = 0; i < int(items.size()); ++i) {
        auto& v = items[i];
        if (!compact && !v.group.empty() && (!i || v.group != items[i - 1].group)) y += groupHeight;
        v.top = y;
        y += row;
    }
    float viewport = std::max(0.f, f->height - head);
    extent = std::max(0.f, y - viewport);
    if (reveal && current >= 0) {
        float top = items[current].top;
        scroll = std::min(top, std::max(scroll, top + row - viewport));
        reveal = false;
    }
    scroll = std::clamp(scroll, 0.f, extent);
    float width = menuWidth(f->width);
    if (current >= 0 && items[current].page >= 0)
        place(getChildAsView(items[current].page), width, 0, f->width - width, f->height);
}
void NavigationPane::paint(Canvas* c, float w, float h) {
    float width = menuWidth(w);
    box(c, 0, 0, width, h, surface, 6);
    box(c, width - 1, 0, 1, h, edge);
    for (int i = -1; i <= 1; ++i)
        box(c, 17, 19 + i * 5, 16, 1.6f, text, 1);
    if (!compact) label(c, 47, 19, width - 55, title, text, 15);
    if (h <= head) return;
    c->save();
    c->intersectScissor(0, head, width, h - head);
    for (int i = 0; i < int(items.size()); ++i) {
        auto& item = items[i];
        float y = head + item.top - scroll;
        if (y + row <= head) continue;
        if (y - groupHeight > h) break;
        if (!compact && !item.group.empty() && (!i || item.group != items[i - 1].group))
            label(c, 16, y - groupHeight / 2, width - 24, item.group, muted, 12);
        bool active = i == current;
        if (active || i == hot) box(c, 6, y + 2, width - 12, row - 4, active ? tint : white, 6);
        if (active) box(c, 6, y + 9, 3, row - 18, accent, 2);
        label(c, 11, y + row / 2, 29, item.icon, active ? accent : muted, 16, true, iconFont.c_str());
        if (!compact) label(c, 46, y + row / 2, width - 55, item.label, active ? accent : text, 14);
    }
    if (extent > 0) {
        float track = h - head, len = track * track / (track + extent);
        box(c, width - 4, head + (track - len) * scroll / extent, 3, len, muted, 1.5f);
    }
    c->restore();
}
void NavigationPane::move(float x, float y) {
    int next = -1;
    if (x >= 0 && x < menuWidth(cw()) && y >= head) {
        float p = y - head + scroll;
        for (int i = 0; i < int(items.size()); ++i)
            if (p >= items[i].top && p < items[i].top + row) {
                next = i;
                break;
            }
    }
    if (hot != next) {
        hot = next;
        invalidDraw();
    }
}
void NavigationPane::press(float x, float y, MouseEvent*) {
    if (x >= menuWidth(cw())) return;
    if (y < head) {
        setCollapsed(!compact);
        return;
    }
    move(x, y);
    select(hot);
}
void NavigationPane::onEvent(Event* e) {
    if (auto m = dynamic_cast<MouseEvent*>(e);
        m && m->isWheel && local(m->clientX, m->clientY).x >= menuWidth(cw()))
        return;
    Control::onEvent(e);
}
bool NavigationPane::wheel(float d) {
    if (extent <= 0) return false;
    scroll = std::clamp(scroll - d / 120.f * row * 2, 0.f, extent);
    hot = -1;
    reveal = false;
    invalidDraw();
    return true;
}
bool NavigationPane::key(int k) {
    if (k == VK_LEFT || k == VK_RIGHT)
        setCollapsed(k == VK_LEFT);
    else if (k == VK_UP || k == VK_DOWN)
        select(current + (k == VK_DOWN ? 1 : -1));
    else if (k == VK_HOME || k == VK_END)
        select(k == VK_HOME ? 0 : int(items.size()) - 1);
    else
        return false;
    return true;
}
