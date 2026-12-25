#include "TextArea.h"
#include "Core/Canvas.h"
#include "Core/Window.h"
#include "Core/Clipboard.h"
#include "Naga/Utf8Util.h"
#include <algorithm>

TextArea::TextArea() {
    width = height = NAN_F;
    cursor = "text";
}

void TextArea::prepare(Canvas* canvas, float width) {
    std::string preview;
    if (text_editing) {
        auto range = selection.get_asc_range();
        preview = Utf8Util::substr(value, 0, range.start) + text_editing->text + Utf8Util::substr(value, range.end);
    }
    const auto& text = text_editing ? preview : value;
    if (layoutText && displayed == text && wrapWidth == width && size == font_size && face == font_face) return;
    displayed = text;
    wrapWidth = width;
    size = font_size;
    face = font_face;
    canvas->fontFace(face.c_str());
    canvas->fontSize(float(size));
    layoutText.Attach(canvas->wrappedLayout(displayed, width));
    if (!layoutText) return;
    // Ink selections use code points, DirectWrite positions use UTF-16 units.
    offsets.assign(1, 0);
    for (unsigned char c : displayed) {
        if ((c & 0xc0) != 0x80) offsets.push_back(offsets.back() + (c >= 0xf0 ? 2 : 1));
    }
    styleText(canvas, layoutText.Get(), displayed);
    DWRITE_TEXT_METRICS metrics{};
    layoutText->GetMetrics(&metrics);
    extent = metrics.height;
    reveal = true;
}

UINT32 TextArea::offset(int rune) const {
    return offsets[std::clamp(rune, 0, int(offsets.size()) - 1)];
}

int TextArea::hit(float x, float y) const {
    BOOL trailing{}, inside{};
    DWRITE_HIT_TEST_METRICS m{};
    layoutText->HitTestPoint(x, y, &trailing, &inside, &m);
    UINT32 pos = m.textPosition + (trailing && m.width > 0 ? m.length : 0);
    return int(std::lower_bound(offsets.begin(), offsets.end(), pos) - offsets.begin());
}

void TextArea::draw_self(Canvas* canvas) {
    View::draw_self(canvas);
    auto r = getContentRect_baseViewRect();
    if (r.w < 2 || r.h <= 0) return;
    canvas->save();
    canvas->translate(r.x, r.y);
    canvas->intersectScissor(0, 0, r.w, r.h);
    prepare(canvas, r.w - 2);
    if (!layoutText) { canvas->restore(); return; }

    auto range = selection.get_asc_range();
    int pos = text_editing ? range.start + text_editing->start : selection.end;
    DWRITE_HIT_TEST_METRICS caretBox{};
    float x{}, y{};
    layoutText->HitTestTextPosition(offset(pos), FALSE, &x, &y, &caretBox);
    if (reveal) {
        scroll = std::min(y, std::max(scroll, y + caretBox.height - r.h));
        reveal = false;
    }
    scroll = std::clamp(scroll, 0.f, std::max(0.f, extent - r.h));
    if (text_editing) range.end = range.start + text_editing->total_rune_length();
    if (range.end > range.start) {
        UINT32 first = offset(range.start), length = offset(range.end) - first, count = 0;
        layoutText->HitTestTextRange(first, length, 0, -scroll, nullptr, 0, &count);
        std::vector<DWRITE_HIT_TEST_METRICS> boxes(count);
        layoutText->HitTestTextRange(first, length, 0, -scroll, boxes.data(), count, &count);
        canvas->fillColorByInt32(0x957ed3ff);
        for (auto& box : boxes) {
            canvas->beginPath();
            canvas->rect(box.left, box.top, std::max(box.width, 2.f), box.height);
            canvas->fill();
        }
    }
    if (displayed.empty() && !placeholder.empty()) {
        canvas->fontFace(font_face.c_str());
        canvas->fontSize(float(font_size));
        canvas->textAlign(CANVAS_ALIGN_LEFT | CANVAS_ALIGN_TOP);
        canvas->fillColorByInt32(placeholder_color);
        canvas->text(0, 0, placeholder.c_str());
    } else {
        canvas->fillColorByInt32(color);
        canvas->drawLayout(0, -scroll, layoutText.Get());
    }
    if (caret->isBlinking() && caret->show) {
        canvas->fillColorByInt32(caret_color);
        canvas->beginPath();
        canvas->rect(x, y - scroll, 1.5f, caretBox.height);
        canvas->fill();
    }
    if (extent > r.h) {
        float h = std::max(12.f, r.h * r.h / extent);
        canvas->fillColorByInt32(0x55000000);
        canvas->beginPath();
        canvas->roundRect(r.w - 3, scroll * (r.h - h) / (extent - r.h), 3, h, 1.5f);
        canvas->fill();
    }
    canvas->restore();
    drawMargin(canvas, layoutText.Get(), r.y - scroll, r.h);
}

void TextArea::place(int pos, bool extend) {
    if (extend) selection.set_end(pos);
    else selection.set_collapse_pos(pos);
    caret->restart();
    reveal = true;
    invalidDraw();
}

void TextArea::mouse(MouseEvent* e) {
    auto r = getContentLocalRect();
    if (auto wheel = dynamic_cast<WheelEvent*>(e)) {
        scroll -= wheel->deltaY / WHEEL_DELTA * font_size * 3.f;
        reveal = false;
        invalidDraw();
    } else if (e->button == 0 && layoutText && !text_editing) {
        auto rect = get_abs_rect();
        if (e->isMouseDown) {
            insFocus()->focus(this);
            e->window->rootView->addListenerOnce(this);
        }
        place(hit(e->clientX - rect.x - r.x, e->clientY - rect.y - r.y + scroll), !e->isMouseDown || e->shift);
    }
    e->stopPropagation();
}

void TextArea::onListenerEvent(Event* event) {
    auto e = dynamic_cast<MouseEvent*>(event);
    if (!e || !e->isCapture || !(e->isMouseMove || e->isMouseUp)) return;
    if (e->isMouseUp || GetCapture() != HWND(e->window->id)) {
        e->window->rootView->removeListener(this);
        if (!e->isMouseUp) return;
    }
    mouse(e);
}

void TextArea::key(KeyEvent* e) {
    if (!e->isKeyDown || text_editing) return;
    int key = e->char_code;
    if (key == VK_RETURN) {
        set_value(selection.insert("\r\n"), true);
        caret->restart();
    } else if (key == VK_UP || key == VK_DOWN || key == VK_HOME || key == VK_END || key == VK_PRIOR || key == VK_NEXT) {
        auto r = getContentLocalRect();
        prepare(getWindow()->canvas.get(), r.w - 2);
        if (!layoutText) return;
        DWRITE_HIT_TEST_METRICS m{};
        float x{}, y{};
        layoutText->HitTestTextPosition(offset(selection.end), FALSE, &x, &y, &m);
        y += m.height / 2;
        if (key == VK_UP || key == VK_DOWN) y += key == VK_UP ? -m.height : m.height;
        if (key == VK_PRIOR || key == VK_NEXT) y += key == VK_PRIOR ? -r.h : r.h;
        if (key == VK_HOME || key == VK_END) x = key == VK_HOME ? 0 : r.w;
        if (e->ctrl && (key == VK_HOME || key == VK_END)) place(key == VK_HOME ? 0 : int(offsets.size()) - 1, e->shift);
        else place(hit(x, y), e->shift);
    } else {
        bool back = key == VK_LEFT || key == VK_BACK;
        if ((back || key == VK_RIGHT || key == VK_DELETE) && (selection.is_collapse() || e->shift)) {
            int start = selection.end - (back ? 2 : 0);
            if (start >= 0 && Utf8Util::substr(value, start, 2) == "\r\n") {
                int next = selection.end + (back ? -2 : 2);
                if (key == VK_LEFT || key == VK_RIGHT) return place(next, e->shift);
                if (selection.is_collapse()) selection.set_end(next);
            }
        }
        if (e->ctrl && key == 'X' && selection.is_range()) Clipboard_setText(selection.get_range_value().c_str());
        EditText::on_key_event(e);
    }
    reveal = true;
    invalidDraw();
}

void TextArea::onEvent(Event* event) {
    if (auto e = dynamic_cast<MouseEvent*>(event)) {
        if (e->isBubble() && (e->isMouseDown || e->isWheel)) mouse(e);
    } else if (auto e = dynamic_cast<KeyEvent*>(event)) {
        key(e);
    } else {
        if (auto focus = dynamic_cast<FocusEvent*>(event); focus && focus->isBlur && getWindow())
            getWindow()->rootView->removeListener(this);
        EditText::onEvent(event);
        reveal = true;
    }
}
