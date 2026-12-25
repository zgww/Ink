#include "RichText.h"
#include "Control.h"
#include "Naga/Utf8Util.h"
using namespace inkui;
namespace {
constexpr float barHeight = 40;
constexpr const char* commands[] = {"加粗", "斜体", "下划线", "删除线", "颜色", "A+", "A−", "清除"};
constexpr unsigned blue = 0xff285ed6, green = 0xff087963, red = 0xffc34342;
float buttonWidth(float w) {
    return std::min(67.f, std::max(0.f, w - 12) / std::size(commands));
}
} // namespace
RichText::RichText() {
    width = 550;
    height = 220;
    font_size = 16;
    font_face = "sans";
    color = text;
    caret_color = accent;
    placeholder = "输入文字";
    backgroundColor = white;
    padding.setAll(13);
    padding.top += barHeight;
    border.setAll(1, edge);
    radius.setAll(7);
    // Selection::insert writes the text before collapsing the original selection.
    // Splice here so even a replacement by identical characters retains the right styles.
    selection.set_value = [this](std::string next) {
        auto r = selection.get_asc_range();
        styles.resize(Utf8Util_length(value.c_str()));
        r.start = std::clamp(r.start, 0, int(styles.size()));
        r.end = std::clamp(r.end, r.start, int(styles.size()));
        int inserted = Utf8Util_length(next.c_str()) - int(styles.size()) + (r.end - r.start);
        auto style = typingStyle();
        styles.erase(styles.begin() + r.start, styles.begin() + r.end);
        if (inserted >= 0)
            styles.insert(styles.begin() + r.start, inserted, style);
        else
            styles.assign(Utf8Util_length(next.c_str()), Style{});
        pendingAt = -1;
        value = std::move(next);
        invalidateTextLayout();
    };
}
void RichText::setValue(std::string s) {
    styles.assign(Utf8Util_length(s.c_str()), Style{});
    pendingAt = -1;
    EditText::setValue(std::move(s));
    selection.set_collapse_pos(0);
    invalidateTextLayout();
}
void RichText::set_value(std::string s, bool user) {
    // Deletions arrive after Selection has moved the caret to the first removed character.
    if (s != value) {
        int length = Utf8Util_length(s.c_str()), removed = int(styles.size()) - length;
        int start = selection.end;
        if (user && removed > 0 && start >= 0 && start <= length)
            styles.erase(styles.begin() + start, styles.begin() + start + removed);
        else
            styles.assign(length, Style{});
        pendingAt = -1;
        invalidateTextLayout();
    }
    EditText::set_value(std::move(s), user);
}
bool RichText::setStyle(int start, int count, Style style) {
    if (start < 0 || count <= 0 || start > int(styles.size()) - count || !std::isfinite(style.size) ||
        style.size < 0)
        return false;
    std::fill_n(styles.begin() + start, count, style);
    pendingAt = -1;
    invalidateTextLayout();
    return true;
}
RichText::Style RichText::styleAt(int pos) const {
    return pos >= 0 && pos < int(styles.size()) ? styles[pos] : Style{};
}
RichText::Style RichText::typingStyle() {
    auto r = selection.get_asc_range();
    if (r.start != r.end) return styleAt(r.start);
    if (pendingAt == r.start) return pending;
    return styleAt(std::max(0, r.start - 1));
}
void RichText::apply(Format action) {
    if (text_editing) return;
    auto first = typingStyle();
    auto update = [&](Style& s) {
        switch (action) {
        case Format::Bold:
            s.bold = !first.bold;
            break;
        case Format::Italic:
            s.italic = !first.italic;
            break;
        case Format::Underline:
            s.underline = !first.underline;
            break;
        case Format::Strike:
            s.strike = !first.strike;
            break;
        case Format::Color:
            s.color = first.color == blue    ? green
                      : first.color == green ? red
                      : first.color == red   ? 0
                                             : blue;
            break;
        case Format::Larger:
        case Format::Smaller:
            s.size = std::clamp((s.size ? s.size : float(font_size)) + (action == Format::Larger ? 2 : -2),
                                8.f, 96.f);
            break;
        case Format::Clear:
            s = {};
            break;
        }
    };
    auto r = selection.get_asc_range();
    if (r.start == r.end) {
        pending = first;
        update(pending);
        pendingAt = r.start;
    } else {
        pendingAt = -1;
        for (int i = std::max(0, r.start); i < std::min(r.end, int(styles.size())); ++i)
            update(styles[i]);
    }
    invalidateTextLayout();
    if (onFormat) onFormat->invoke(action);
}
void RichText::setToolbarVisible(bool show) {
    if (toolbar == show) return;
    toolbar = show;
    padding.top += show ? barHeight : -barHeight;
    invalidLayout();
}
void RichText::styleText(Canvas* c, IDWriteTextLayout* layout, const std::string& displayed) {
    auto range = selection.get_asc_range();
    int composing = text_editing ? text_editing->total_rune_length() : 0;
    auto input = typingStyle();
    auto lookup = [&](int i) {
        if (text_editing && i >= range.start) {
            if (i < range.start + composing) return input;
            i += range.end - range.start - composing;
        }
        return styleAt(i);
    };
    int n = Utf8Util_length(displayed.c_str());
    for (int i = 0; i < n;) {
        int start = i;
        auto s = lookup(i++);
        while (i < n && lookup(i) == s)
            ++i;
        DWRITE_TEXT_RANGE r{offset(start), offset(i) - offset(start)};
        if (s.bold) layout->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, r);
        if (s.italic) layout->SetFontStyle(DWRITE_FONT_STYLE_ITALIC, r);
        if (s.underline) layout->SetUnderline(TRUE, r);
        if (s.strike) layout->SetStrikethrough(TRUE, r);
        if (s.size) layout->SetFontSize(s.size, r);
        if (s.color) c->colorRange(layout, r.startPosition, r.length, s.color);
    }
}
void RichText::drawMargin(Canvas* c, IDWriteTextLayout*, float, float) {
    if (!toolbar) return;
    float w = getViewSize().x, step = buttonWidth(w);
    box(c, 1, 1, w - 2, barHeight, surface, 5);
    auto s = typingStyle();
    bool active[] = {s.bold, s.italic, s.underline, s.strike, s.color != 0, false, false, false};
    for (int i = 0; i < int(std::size(commands)); ++i) {
        float x = 6 + i * step;
        if (active[i]) box(c, x + 1, 6, step - 2, 29, tint, 5);
        label(c, x, 20, step, commands[i], active[i] ? accent : text, 13, true);
        if (i == 4) box(c, x + step / 2 - 11, 30, 22, 2, s.color ? s.color : blue, 1);
    }
}
void RichText::onEvent(Event* e) {
    if (auto m = dynamic_cast<MouseEvent*>(e);
        toolbar && m && !m->isCapture && m->isMouseDown && !m->button) {
        auto p = worldToLocal(m->clientX, m->clientY);
        if (p.y - margin.top < barHeight) {
            float step = buttonWidth(getViewSize().x), x = p.x - margin.left - 6;
            if (x >= 0 && step > 0 && x < step * std::size(commands)) {
                insFocus()->focus(this);
                apply(Format(int(x / step)));
            }
            m->stopPropagation();
            return;
        }
    }
    if (auto k = dynamic_cast<KeyEvent*>(e); k && k->isKeyDown && k->ctrl && !k->alt) {
        int n = k->char_code;
        if (n == 'B' || n == 'I' || n == 'U') {
            apply(n == 'B' ? Format::Bold : n == 'I' ? Format::Italic : Format::Underline);
            k->stopPropagation();
            return;
        }
    }
    TextArea::onEvent(e);
    if (selection.is_range() || selection.end != pendingAt) pendingAt = -1;
}
