#include "Steps.h"
#include <windows.h>
using namespace inkui;

Steps::Steps() : Control(560, 104) { cursor = "pointer"; }
void Steps::setItems(std::vector<Item> data) {
    items = std::move(data);
    current = count() ? 0 : -1;
    hot = -1;
    status = Status::Active;
    invalidDraw();
}
void Steps::select(int i) {
    if (i < 0 || i >= count() || current == i) return;
    current = i;
    status = Status::Active;
    invalidDraw();
    if (onChanged) onChanged->invoke(i);
}
void Steps::next() { select(current + 1); }
void Steps::previous() { select(current - 1); }
void Steps::setStatus(Status value) {
    status = value;
    invalidDraw();
}
Steps::Status Steps::statusAt(int i) const {
    if (i < 0 || i > current) return Status::Waiting;
    return i < current ? Status::Complete : status;
}
void Steps::setVertical(bool value) {
    column = value;
    hot = -1;
    invalidLayout();
}
void Steps::paint(Canvas* c, float w, float h) {
    if (!count()) return;
    const float stride = (column ? h : w) / count();
    const float radius = std::min(15.f, stride * .32f);
    constexpr int done = 0xff087963, error = 0xffbf3649;
    for (int i = 0; i < count(); ++i) {
        float at = stride * (i + .5f);
        float x = column ? 24 : at, y = column ? at : std::max(18.f, h / 2 - 23);
        Status state = statusAt(i);
        bool complete = state == Status::Complete, failed = state == Status::Error;
        int color = complete ? done : failed ? error : state == Status::Active ? accent : muted;
        if (i + 1 < count()) {
            float gap = radius + 5, length = stride - 2 * gap;
            if (column) box(c, x - 1, y + gap, 2, length, complete ? done : edge);
            else box(c, x + gap, y - 1, length, 2, complete ? done : edge);
        }
        if (i == current || i == hot)
            box(c, x - radius - 4, y - radius - 4, 2 * radius + 8, 2 * radius + 8,
                (color & 0xffffff) | 0x1c000000, radius + 4);
        box(c, x - radius, y - radius, radius * 2, radius * 2, state == Status::Waiting ? surface : color, radius);
        std::string mark = complete ? "\uE73E" : failed ? "!" : std::to_string(i + 1);
        label(c, x - radius, y, 2 * radius, mark, state == Status::Waiting ? muted : white,
              std::min(14.f, radius), true, complete ? "Segoe MDL2 Assets" : "sans");
        float left = column ? 52 : i * stride + 3, width = column ? w - 58 : stride - 6;
        bool detail = !items[i].description.empty() && (column ? stride >= 40 : h >= 85);
        label(c, left, column ? y - (detail ? 10 : 0) : y + 34, width, items[i].title,
              i == current || i == hot ? color : text, 15, !column);
        if (detail) label(c, left, column ? y + 10 : y + 55, width, items[i].description, muted, 12, !column);
    }
}
void Steps::move(float x, float y) {
    int i = x < 0 || y < 0 || x >= cw() || y >= ch() || !count() ? -1 : int((column ? y / ch() : x / cw()) * count());
    if (i == hot) return;
    hot = i;
    invalidDraw();
}
void Steps::press(float x, float y, MouseEvent*) {
    move(x, y);
    select(hot);
}
bool Steps::key(int k) {
    if (k == VK_LEFT || k == VK_UP) previous();
    else if (k == VK_RIGHT || k == VK_DOWN) next();
    else if (k == VK_HOME) select(0);
    else if (k == VK_END) select(count() - 1);
    else return false;
    return true;
}
