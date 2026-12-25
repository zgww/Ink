#include "Feedback.h"
#include <windows.h>
using namespace inkui;
void ProgressRing::setValue(float v) {
    if (std::isfinite(v)) {
        progress = std::clamp(v, 0.f, 1.f);
        invalidDraw();
    }
}
void ProgressRing::paint(Canvas* c, float w, float h) {
    float r = .42f * std::min(w, h);
    constexpr float halfPi = 1.57079633f;
    c->strokeWidth(r * .17f);
    c->strokeColorByInt32(edge);
    c->beginPath();
    c->circle(w / 2, h / 2, r);
    c->stroke();
    if (progress > 0) {
        c->strokeColorByInt32(accent);
        c->beginPath();
        for (int i = 0; i < progress * 4; ++i)
            c->arc(w / 2, h / 2, r, halfPi * (i - 1), halfPi * std::min(float(i), progress * 4 - 1),
                   CANVAS_CW);
        c->stroke();
    }
    label(c, 0, h / 2, w, std::format("{}%", int(progress * 100 + .5f)), text, r * .42f, true);
}
void Badge::paint(Canvas* c, float w, float h) {
    box(c, 0, 0, w, h, accent, h / 2);
    label(c, 5, h / 2, w - 10, caption, white, 13, true);
}
void InfoBar::show(std::string s, Level severity) {
    message = std::move(s);
    level = severity;
    setVisible(true);
    invalidDraw();
}
void InfoBar::dismiss() {
    if (!visible) return;
    insFocus()->blurNode(this);
    setVisible(false);
    if (onDismissed) onDismissed->invoke();
}
void InfoBar::press(float x, float, MouseEvent*) {
    if (x > cw() - 40) dismiss();
}
bool InfoBar::key(int k) {
    if (k != VK_ESCAPE) return false;
    dismiss();
    return true;
}
void InfoBar::paint(Canvas* c, float w, float h) {
    int color = level == Level::Success   ? int(0xff078168)
                : level == Level::Warning ? int(0xff995600)
                : level == Level::Error   ? int(0xffb33344)
                                          : accent;
    box(c, 0, 0, w, h, (color & 0xffffff) | 0x14000000, 7);
    box(c, 12, h / 2 - 5, 10, 10, color, 5);
    label(c, 34, h / 2, w - 74, message, color);
    label(c, w - 40, h / 2, 40, "×", color, 20, true);
}
void StatusBar::setStatus(std::string left, std::string right) {
    message = std::move(left);
    detail = std::move(right);
    invalidDraw();
}
void StatusBar::paint(Canvas* c, float w, float h) {
    float split = detail.empty() ? w : .65f * w;
    label(c, 12, h / 2, split - 20, message, white, 13);
    label(c, split, h / 2, w - split - 10, detail, 0xffccdafa, 13, true);
}
bool ChartView::setValues(std::vector<double> data) {
    for (double n : data)
        if (!std::isfinite(n) || std::abs(n) > 1.e100) return false;
    values = std::move(data);
    current = -1;
    invalidDraw();
    return true;
}
void ChartView::select(int i) {
    if (i < 0 || i >= int(values.size()) || current == i) return;
    current = i;
    invalidDraw();
    if (onChanged) onChanged->invoke(i, values[i]);
}
void ChartView::press(float x, float, MouseEvent*) {
    select(int(x / cw() * values.size()));
}
bool ChartView::key(int k) {
    if (k != VK_LEFT && k != VK_RIGHT) return false;
    select(std::max(0, current + (k == VK_LEFT ? -1 : 1)));
    return true;
}
void ChartView::paint(Canvas* c, float w, float h) {
    if (values.empty() || h < 48) return;
    auto [lo, hi] = std::minmax_element(values.begin(), values.end());
    double top = std::max(*hi, 0.), bottom = std::min(*lo, 0.);
    if (top == bottom) top = 1;
    auto y = [&](double d) { return float(24 + (top - d) / (top - bottom) * (h - 48)); };
    float step = w / values.size(), base = y(0);
    box(c, 0, base, w, 1, edge);
    if (lineChart) {
        c->beginPath();
        c->moveTo(step / 2, y(values.front()));
        for (int i = 1; i < int(values.size()); ++i)
            c->lineTo((i + .5f) * step, y(values[i]));
        c->strokeColorByInt32(accent);
        c->strokeWidth(2);
        c->stroke();
    }
    for (int i = 0; i < int(values.size()); ++i) {
        float x = (i + .5f) * step, v = y(values[i]);
        int tone = i == current ? int(0xff078168) : accent;
        if (lineChart)
            box(c, x - 4, v - 4, 8, 8, tone, 4);
        else
            box(c, x - step * .31f, std::min(v, base), step * .62f, std::max(1.f, std::abs(v - base)), tone,
                3);
        if (step > 32 || i == current)
            label(c, x - std::max(24.f, step / 2), v + (values[i] >= 0 ? -13 : 13), std::max(48.f, step),
                  std::format("{:.4g}", values[i]), tone, 12, true);
    }
}
