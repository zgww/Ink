#include "Inputs.h"
#include <charconv>
#include <ctime>
#include <windows.h>
using namespace inkui;
using namespace std::chrono;
namespace {
void style(EditText* e) {
    e->font_size = 15;
    e->font_face = "sans";
    e->color = text;
    e->backgroundColor = white;
    e->caret_color = accent;
    e->padding.setAll(8);
    e->radius.setAll(6);
}
} // namespace
SearchBox::SearchBox() {
    style(this);
    width = 260;
    height = 38;
    placeholder = "搜索";
    padding.left = padding.right = 34;
    border.setAll(1, edge);
}
void SearchBox::clear() {
    selection.set_collapse_pos(0);
    draw_offset = 0;
    set_value("", true);
    invalidDraw();
}
void SearchBox::draw_self(Canvas* c) {
    EditText::draw_self(c);
    auto s = getViewSize();
    float y = s.y / 2;
    c->beginPath();
    c->circle(16, y - 2, 5.5f);
    c->moveTo(20, y + 2);
    c->lineTo(25, y + 7);
    c->strokeWidth(1.6f);
    c->strokeColorByInt32(muted);
    c->stroke();
    if (!value.empty()) label(c, s.x - 32, y, 30, "×", muted, 19, true);
}
void SearchBox::onEvent(Event* e) {
    if (auto m = dynamic_cast<MouseEvent*>(e);
        m && m->isMouseDown && !m->isCapture && !m->button && !value.empty() &&
        worldToLocal(m->clientX, m->clientY).x >= frame.width - margin.right - 32) {
        insFocus()->focus(this);
        clear();
        return;
    }
    if (auto k = dynamic_cast<KeyEvent*>(e); k && k->isKeyDown && !text_editing) {
        if (k->char_code == VK_ESCAPE) return clear();
        if (k->char_code == VK_RETURN && onSearch) {
            onSearch->invoke(value);
            return;
        }
    }
    EditText::onEvent(e);
}
NumberBox::NumberBox() : Control(200, 40) {
    field = gc::make<EditText>();
    style(field.get());
    field->border.setAll(0, 0);
    field->placeholder = "";
    field->cbOnEvent = CLOSURE([self = pinRef(this)](Event* e) {
        if (auto f = dynamic_cast<FocusEvent*>(e); f && f->isBlur) self->commit();
        if (auto k = dynamic_cast<KeyEvent*>(e); k && k->isKeyDown && !self->field->text_editing) {
            if (k->char_code == VK_ESCAPE)
                self->setValue(self->current);
            else if (k->char_code == VK_RETURN) {
                self->field->blur();
            } else if (!self->key(k->char_code))
                return;
            k->stopImmediatePropagation();
        }
    });
    appendChild(field.get());
    setValue(0);
}
void NumberBox::layoutContent(Frame* f) {
    place(field.get(), 38, 2, f->width - 76, f->height - 4);
}
void NumberBox::setRange(int a, int b, int n) {
    low = std::min(a, b);
    high = std::max(a, b);
    step = std::max(n, 1);
    setValue(current);
}
void NumberBox::setValue(int n) {
    int before = current;
    current = std::clamp(n, low, high);
    field->setValue(std::to_string(current));
    field->selection.set_collapse_pos(INT_MAX);
    field->draw_offset = 0;
    invalidDraw();
    if (before != current && onChanged) onChanged->invoke(current);
}
bool NumberBox::commit() {
    auto& s = field->value;
    int n{};
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
    bool valid = ec == std::errc{} && p == s.data() + s.size();
    setValue(valid ? n : current);
    return valid;
}
void NumberBox::bump(int d) {
    setValue(int(std::clamp<int64_t>(int64_t(current) + d * step, low, high)));
}
bool NumberBox::key(int code) {
    if (code != VK_UP && code != VK_DOWN) return false;
    bump(code == VK_UP ? 1 : -1);
    return true;
}
void NumberBox::press(float x, float, MouseEvent*) {
    bump(x < cw() / 2 ? -1 : 1);
}
void NumberBox::paint(Canvas* c, float w, float h) {
    box(c, 0, 0, w, h, surface, 6);
    label(c, 0, h / 2, 38, "−", current == low ? muted : accent, 21, true);
    label(c, w - 38, h / 2, 38, "+", current == high ? muted : accent, 21, true);
}
void RangeSlider::setRange(float a, float b) {
    if (!std::isfinite(a) || !std::isfinite(b)) return;
    if (a > b) std::swap(a, b);
    a = std::clamp(a, 0.f, 1.f);
    b = std::clamp(b, 0.f, 1.f);
    if (a == lo && b == hi) return;
    lo = a;
    hi = b;
    invalidDraw();
    if (onChanged) onChanged->invoke(lo, hi);
}
void RangeSlider::press(float x, float y, MouseEvent* m) {
    right = x > 12 + (cw() - 24) * (lo + hi) / 2;
    startDrag(m);
    dragged(x, y);
    invalidDraw();
}
void RangeSlider::dragged(float x, float) {
    float a = (x - 12) / std::max(1.f, cw() - 24);
    if (right)
        setRange(lo, std::max(lo, a));
    else
        setRange(std::min(a, hi), hi);
}
bool RangeSlider::key(int k) {
    if (k == VK_SPACE) {
        right = !right;
        invalidDraw();
        return true;
    }
    if (k != VK_LEFT && k != VK_RIGHT) return false;
    float d = k == VK_LEFT ? -.01f : .01f;
    if (right)
        setRange(lo, std::max(lo, hi + d));
    else
        setRange(std::min(lo + d, hi), hi);
    return true;
}
void RangeSlider::paint(Canvas* c, float w, float h) {
    float a = 12 + (w - 24) * lo, b = 12 + (w - 24) * hi;
    box(c, 12, h / 2 - 3, w - 24, 6, edge, 3);
    box(c, a, h / 2 - 3, b - a, 6, accent, 3);
    for (float x : {a, b}) {
        box(c, x - 9, h / 2 - 9, 18, 18, accent, 9);
        box(c, x - 5, h / 2 - 5, 10, 10, white, 5);
    }
    if (insFocus()->isFocus(this)) box(c, (right ? b : a) - 3, h / 2 - 3, 6, 6, accent, 3);
}
DatePicker::DatePicker() : Control(320, 246) {
    std::time_t now = std::time(nullptr);
    std::tm t{};
    localtime_s(&t, &now);
    setDate(year(t.tm_year + 1900) / (t.tm_mon + 1) / t.tm_mday);
}
bool DatePicker::setDate(Date d) {
    if (!d.ok() || int(d.year()) < 1 || int(d.year()) > 9999) return false;
    month = d.year() / d.month();
    bool changed = d != selected;
    selected = d;
    invalidDraw();
    if (changed && onChanged) onChanged->invoke(d);
    return true;
}
int DatePicker::offset() const {
    return int(weekday(sys_days(month / 1)).iso_encoding()) - 1;
}
void DatePicker::browse(int n) {
    auto next = month + months(std::clamp(n, -120000, 120000));
    if (int(next.year()) >= 1 && int(next.year()) <= 9999) {
        month = next;
        invalidDraw();
    }
}
bool DatePicker::wheel(float d) {
    browse(d > 0 ? -1 : 1);
    return true;
}
bool DatePicker::key(int k) {
    if (k == VK_PRIOR || k == VK_NEXT) {
        browse(k == VK_PRIOR ? -1 : 1);
        return true;
    }
    int n = k == VK_LEFT ? -1 : k == VK_RIGHT ? 1 : k == VK_DOWN ? 7 : k == VK_UP ? -7 : 0;
    if (!n) return false;
    if (month != selected.year() / selected.month()) return setDate(month / 1);
    return setDate(sys_days(selected) + days(n));
}
void DatePicker::press(float x, float y, MouseEvent*) {
    if (y < 36) {
        if (x < 40 || x > cw() - 40)
            browse(x < cw() / 2 ? -1 : 1);
        else
            setDate(selected);
    } else if (y >= 62 && ch() > 62) {
        int d = int((y - 62) * 6 / (ch() - 62)) * 7 + int(x * 7 / cw()) - offset() + 1;
        if (d > 0) setDate(month / d);
    }
}
void DatePicker::paint(Canvas* c, float w, float h) {
    box(c, 0, 0, w, 36, surface, 6);
    label(c, 0, 18, 40, "‹", accent, 22, true);
    label(c, w - 40, 18, 40, "›", accent, 22, true);
    label(c, 40, 18, w - 80, std::format("{} 年  {} 月", int(month.year()), unsigned(month.month())), text,
          15, true);
    const char* days[] = {"一", "二", "三", "四", "五", "六", "日"};
    for (int i = 0; i < 7; ++i)
        label(c, w * i / 7, 49, w / 7, days[i], muted, 12, true);
    float rh = (h - 62) / 6;
    for (int d = 1; d <= int(unsigned((month / last).day())); ++d) {
        int i = offset() + d - 1;
        float x = w * (i % 7) / 7, y = 62 + rh * (i / 7);
        bool on = month / d == selected;
        if (on) box(c, x + 3, y + 1, w / 7 - 6, rh - 2, accent, 6);
        label(c, x, y + rh / 2, w / 7, std::to_string(d), on ? white : i % 7 >= 5 ? accent : text, 14, true);
    }
}
bool TimePicker::setTime(int hour, int minute) {
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) return false;
    int before = total;
    total = hour * 60 + minute;
    invalidDraw();
    if (before != total && onChanged) onChanged->invoke(total);
    return true;
}
bool TimePicker::wheel(float d) {
    int n = (total + (d > 0 ? 1 : -1) * (part ? 1 : 60) + 1440) % 1440;
    return setTime(n / 60, n % 60);
}
bool TimePicker::key(int k) {
    if (k == VK_LEFT || k == VK_RIGHT) {
        part = k == VK_RIGHT;
        invalidDraw();
        return true;
    }
    return (k == VK_UP || k == VK_DOWN) && wheel(k == VK_UP ? 1.f : -1.f);
}
void TimePicker::press(float x, float y, MouseEvent*) {
    part = x > cw() / 2;
    invalidDraw();
    if (y < ch() / 3 || y > ch() * 2 / 3) wheel(y < ch() / 2 ? 1.f : -1.f);
}
void TimePicker::paint(Canvas* c, float w, float h) {
    for (int i = 0; i < 2; ++i) {
        float x = i * w / 2;
        box(c, x + 6, 0, w / 2 - 12, h, i == part ? tint : surface, 8);
        label(c, x, h / 6, w / 2, "+", accent, 18, true);
        label(c, x, h / 2, w / 2, std::format("{:02}", i ? total % 60 : total / 60), text, 22, true);
        label(c, x, 5 * h / 6, w / 2, "−", accent, 18, true);
    }
    label(c, 0, h / 2, w, ":", text, 20, true);
}
