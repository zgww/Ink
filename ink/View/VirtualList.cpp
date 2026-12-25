#include "VirtualList.h"
#include "TreeView.h"
#include <windows.h>
using namespace inkui;
void VirtualList::setSource(int n, Ref<Closure<std::string(int)>> provider) {
    rowText = provider;
    resetRows(n);
}
void VirtualList::resetRows(int n) {
    count = std::max(n, 0);
    first = 0;
    current = hot = -1;
    invalidDraw();
}
int VirtualList::capacity() {
    return std::max(1, int(ch() - header) / rowHeight);
}
void VirtualList::clampScroll() {
    first = std::clamp(first, 0, std::max(0, count - capacity()));
}
void VirtualList::select(int i) {
    if (i < 0 || i >= count) return;
    first = std::clamp(first, i - capacity() + 1, i);
    clampScroll();
    invalidDraw();
    if (i != current) {
        current = i;
        if (onChanged) onChanged->invoke(i);
    }
}
bool VirtualList::wheel(float d) {
    if (count <= capacity()) return false;
    first += d > 0 ? -std::min(3, first) : std::min(3, count - first);
    clampScroll();
    hot = -1;
    invalidDraw();
    return true;
}
bool VirtualList::key(int k) {
    if (!count) return false;
    if (k == VK_RETURN && current >= 0 && onInvoked) {
        onInvoked->invoke(current);
        return true;
    }
    int n = capacity();
    if (k == VK_HOME || k == VK_END)
        select(k == VK_HOME ? 0 : count - 1);
    else if (k == VK_UP || k == VK_DOWN || k == VK_PRIOR || k == VK_NEXT) {
        int d = k == VK_PRIOR ? -n : k == VK_NEXT ? n : k == VK_UP ? -1 : 1;
        select(int(std::clamp<int64_t>(int64_t(current) + d, 0, count - 1)));
    } else
        return false;
    return true;
}
void VirtualList::press(float x, float y, MouseEvent* e) {
    if (y < header) {
        clickHeader(x);
        return;
    }
    if (x >= cw() - 10 && count > capacity()) {
        startDrag(e);
        dragged(x, y);
        return;
    }
    int i = first + int((y - header) / rowHeight);
    if (i >= count) return;
    clickRow(i, x);
    select(i);
}
void VirtualList::move(float, float y) {
    int i = y < header ? -1 : first + int((y - header) / rowHeight);
    if (hot != i) {
        hot = i;
        invalidDraw();
    }
}
void VirtualList::dragged(float, float y) {
    int n = count - capacity();
    if (n <= 0) return;
    float h = std::max(1.f, ch() - header), len = std::max(16.f, h * capacity() / count);
    first = int(std::clamp((y - header - len / 2) / std::max(1.f, h - len), 0.f, 1.f) * double(n) + .5);
    invalidDraw();
}
void VirtualList::drawRow(Canvas* c, int i, float y, float w) {
    label(c, 12, y + 16, w - 20, rowText ? rowText->invoke(i) : std::to_string(i + 1),
          i == current ? accent : text);
}
void VirtualList::paint(Canvas* c, float w, float h) {
    clampScroll();
    drawHeader(c, w);
    if (!count) label(c, 0, (h + header) / 2, w, "暂无数据", muted, 14, true);
    for (int i = first; i < count; ++i) {
        float y = header + (i - first) * rowHeight;
        if (y >= h) break;
        if (i == current || i == hot) box(c, 0, y, w - 8, rowHeight, i == current ? tint : surface, 4);
        drawRow(c, i, y, w - 8);
    }
    if (count > capacity()) {
        float len = std::max(16.f, (h - header) * capacity() / count);
        box(c, w - 6, header + (h - header - len) * first / (count - capacity()), 4, len, muted, 2);
    }
}
bool TreeView::setItems(std::vector<Item> nodes) {
    int last = -1;
    for (auto& item : nodes) {
        if (item.depth < 0 || item.depth > last + 1) return false;
        last = item.depth;
    }
    items = std::move(nodes);
    rebuild();
    return true;
}
bool TreeView::branch(int id) const {
    return id >= 0 && id + 1 < int(items.size()) && items[id + 1].depth > items[id].depth;
}
void TreeView::rebuild() {
    shown.clear();
    int skip = INT_MAX;
    for (int i = 0; i < int(items.size()); ++i) {
        if (items[i].depth > skip) continue;
        shown.push_back(i);
        skip = items[i].expanded ? INT_MAX : items[i].depth;
    }
    resetRows(int(shown.size()));
}
void TreeView::toggle(int id) {
    if (!branch(id)) return;
    int old = selectedItem(), scroll = first;
    bool open = items[id].expanded = !items[id].expanded;
    rebuild();
    first = scroll;
    clampScroll();
    if (old >= 0) {
        auto it = std::upper_bound(shown.begin(), shown.end(), old);
        current = int(it - shown.begin()) - 1;
        if (selectedItem() != old && onChanged) onChanged->invoke(current);
    }
    if (onExpanded) onExpanded->invoke(id, open);
}
void TreeView::drawRow(Canvas* c, int row, float y, float w) {
    int id = shown[row];
    auto& v = items[id];
    float x = 6 + v.depth * 19.f;
    if (branch(id))
        label(c, x, y + 16, 22, v.expanded ? "−" : "+", accent, 17, true);
    else
        box(c, x + 9, y + 14, 4, 4, muted, 2);
    label(c, x + 25, y + 16, w - x - 26, v.title, row == current ? accent : text);
}
void TreeView::clickRow(int i, float x) {
    int id = shown[i];
    float a = items[id].depth * 19.f;
    if (x >= a && x < a + 30) toggle(id);
}
bool TreeView::key(int k) {
    if (current < 0 || (k != VK_LEFT && k != VK_RIGHT && k != VK_SPACE)) return VirtualList::key(k);
    int id = shown[current];
    auto& v = items[id];
    if (branch(id) && (k == VK_SPACE || v.expanded == (k == VK_LEFT)))
        toggle(id);
    else if (k == VK_LEFT) {
        for (int i = current - 1; i >= 0; --i)
            if (items[shown[i]].depth < v.depth) {
                select(i);
                break;
            }
    } else if (k == VK_RIGHT && branch(id))
        select(current + 1);
    return true;
}
