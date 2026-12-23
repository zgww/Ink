#include "SnipView.h"
#include "Core/Canvas.h"
#include "Core/KeyEvent.h"
#include "Core/Window.h"
#include <commdlg.h>
#include <shellscalingapi.h>
#include <format>

namespace snip {
SnipView::SnipView(Pixels image, Mode mode) : pixels(std::move(image)), mode(mode),
    bounds{0, 0, pixels.width, pixels.height}, monitor(bounds) {}

RECT SnipView::toolbar() const {
    int count = mode == Mode::region ? 5 : mode == Mode::ocr ? 14 : 13;
    LONG w = LONG((count * 40 + 12) * scale), h = LONG(48 * scale), gap = LONG(14 * scale);
    LONG x = ready ? box.right - w : (monitor.left + monitor.right - w) / 2;
    LONG y = ready ? box.bottom + gap : monitor.top + gap * 2;
    if (y + h > monitor.bottom - gap) y = box.top - gap - h;
    if (y < monitor.top + gap) y = monitor.bottom - h - gap;
    x = std::clamp(x, monitor.left + gap, std::max(monitor.left + gap, monitor.right - w - gap));
    return {x, y, x + w, y + h};
}

SnipView::Action SnipView::button(POINT p) const {
    auto bar = toolbar();
    if (mode == Mode::color || drag || !PtInRect(&bar, p)) return none;
    if (mode == Mode::region) {
        int index = (p.x-bar.left)*3/(bar.right-bar.left);
        return index == 0 ? full : index == 1 ? cancel : copy;
    }
    int count = mode == Mode::ocr ? 14 : 13;
    int index = std::clamp(int(((p.x - bar.left) / scale - 6) / 40), 0, count - 1);
    if (!ready && index >= 5) return none;
    if (mode == Mode::ocr) {
        if (index == 5) return copyImage;
        if (index >= 6 && index <= 9) return Action(pen + index - 6);
        if (index >= 10) return Action(colorBlack + index - 10);
    } else {
        if (index >= 5 && index <= 8) return Action(pen + index - 5);
        if (index >= 9) return Action(colorBlack + index - 9);
    }
    return Action(full + index);
}

int SnipView::hit(POINT p) const {
    if (!ready) return create;
    int pad = int(6 * scale);
    RECT expanded = box;
    InflateRect(&expanded, pad, pad);
    if (!PtInRect(&expanded, p)) return create;
    int edges = 0;
    if (std::abs(p.x - box.left) <= pad) edges |= left;
    else if (std::abs(p.x - box.right) <= pad) edges |= right;
    if (std::abs(p.y - box.top) <= pad) edges |= top;
    else if (std::abs(p.y - box.bottom) <= pad) edges |= bottom;
    return edges ? edges : move;
}

void SnipView::shift(RECT from, int x, int y) {
    box = from;
    OffsetRect(&box, std::clamp<LONG>(x, -from.left, bounds.right - from.right),
                     std::clamp<LONG>(y, -from.top, bounds.bottom - from.bottom));
}

void SnipView::update(POINT p) {
    if (drag == move) {
        shift(original, p.x - start.x, p.y - start.y);
    } else if (drag == create) {
        box = {std::min(p.x, start.x), std::min(p.y, start.y),
               std::max(p.x, start.x) + 1, std::max(p.y, start.y) + 1};
    } else {
        auto dx = p.x - start.x, dy = p.y - start.y;
        if (drag & left) box.left = std::clamp(original.left + dx, 0L, box.right - 1);
        if (drag & right) box.right = std::clamp(original.right + dx, box.left + 1, bounds.right);
        if (drag & top) box.top = std::clamp(original.top + dy, 0L, box.bottom - 1);
        if (drag & bottom) box.bottom = std::clamp(original.bottom + dy, box.top + 1, bounds.bottom);
    }
}

void SnipView::endDrag() {
    drag = idle;
    pressed = none;
    invalidDraw();
}

void SnipView::pointerEvent(UINT message, POINT p) {
    p.x = std::clamp(p.x, 0L, bounds.right - 1);
    p.y = std::clamp(p.y, 0L, bounds.bottom - 1);
    pointer = p;
    if (auto window = getWindow(); window && (!ready || drag)) {
        auto hwnd = reinterpret_cast<HWND>(window->id);
        auto screen = p;
        ClientToScreen(hwnd, &screen);
        MONITORINFO info{sizeof(info)};
        auto display = MonitorFromPoint(screen, MONITOR_DEFAULTTONEAREST);
        if (GetMonitorInfoW(display, &info)) {
            monitor = info.rcMonitor;
            OffsetRect(&monitor, p.x - screen.x, p.y - screen.y);
            UINT dx, dy;
            scale = SUCCEEDED(GetDpiForMonitor(display, MDT_EFFECTIVE_DPI, &dx, &dy)) ? dx / 96.f : 1.f;
        }
    }
    invalidDraw();
    if (message == WM_RBUTTONUP) return perform(ready ? reset : cancel);
    if (mode == Mode::color) {
        SetCursor(LoadCursorW(nullptr, IDC_CROSS));
        if (message == WM_LBUTTONUP) perform(copy);
        return;
    }
    auto action = button(p);
    if (message == WM_LBUTTONDOWN) {
        pressed = action;
        if (action != none) return;
        if (toolActive) {
            if (ready && PtInRect(&box, p)) {
                painting = true;
                current = {};
                current.kind = tool;
                current.start = current.end = p;
                current.color = annotationColor;
                if (tool == Annotation::freehand) current.points.push_back(p);
                invalidDraw();
            }
            return;
        }
        start = p;
        original = box;
        drag = hit(p);
        ready = true;
    }
    if (painting) {
        if (message == WM_MOUSEMOVE) {
            current.end = p;
            if (tool == Annotation::freehand &&
                (current.points.empty() || current.points.back().x != p.x || current.points.back().y != p.y))
                current.points.push_back(p);
            invalidDraw();
        } else if (message == WM_LBUTTONUP) {
            painting = false;
            if (tool == Annotation::freehand || current.start.x != current.end.x || current.start.y != current.end.y)
                annotations.push_back(current);
            invalidDraw();
        }
        return;
    }
    if (drag) update(p);
    if (message == WM_LBUTTONUP) {
        if (auto down = std::exchange(pressed, none); down != none) {
            if (down == action) perform(down);
            return;
        }
        auto previous = std::exchange(drag, idle);
        if (previous == move && start.x == p.x && start.y == p.y) {
            auto now = GetTickCount();
            if (lastClick && now - lastClick <= GetDoubleClickTime() &&
                std::abs(p.x - clickAt.x) < GetSystemMetrics(SM_CXDOUBLECLK) &&
                std::abs(p.y - clickAt.y) < GetSystemMetrics(SM_CYDOUBLECLK)) return perform(copy);
            lastClick = now;
            clickAt = p;
        } else lastClick = 0;
    }
    auto area = drag ? drag : hit(p);
    auto cursor = IDC_CROSS;
    if (action != none) cursor = IDC_HAND;
    else if (area == move) cursor = IDC_SIZEALL;
    else if (area == left || area == right) cursor = IDC_SIZEWE;
    else if (area == top || area == bottom) cursor = IDC_SIZENS;
    else if (area == (top | left) || area == (bottom | right)) cursor = IDC_SIZENWSE;
    else if (area == (top | right) || area == (bottom | left)) cursor = IDC_SIZENESW;
    SetCursor(LoadCursorW(nullptr, cursor));
}

void SnipView::key(Event* event) {
    auto k = dynamic_cast<KeyEvent*>(event);
    if (!k || !k->isKeyDown) return;
    if (k->char_code == VK_ESCAPE) return perform(cancel);
    if (mode == Mode::color) {
        if (k->char_code == VK_RETURN) perform(copy);
        else if (k->char_code >= VK_LEFT && k->char_code <= VK_DOWN) {
            POINT p = pointer;
            p.x += (k->char_code == VK_RIGHT) - (k->char_code == VK_LEFT);
            p.y += (k->char_code == VK_DOWN) - (k->char_code == VK_UP);
            ClientToScreen(reinterpret_cast<HWND>(getWindow()->id), &p);
            SetCursorPos(p.x, p.y);
        }
        return;
    }
    if (drag) return;
    if (k->ctrl && k->char_code == 'A') return perform(full);
    if (k->ctrl && k->char_code == 'S' && mode != Mode::region) return perform(save);
    if ((k->ctrl && k->char_code == 'C') || k->char_code == VK_RETURN) return perform(copy);
    if (!ready) return;
    int step = k->shift ? 10 : 1;
    switch (k->char_code) {
    case VK_LEFT: shift(box, -step, 0); break;
    case VK_RIGHT: shift(box, step, 0); break;
    case VK_UP: shift(box, 0, -step); break;
    case VK_DOWN: shift(box, 0, step); break;
    case VK_BACK: return perform(reset);
    default: return;
    }
    invalidDraw();
}

void SnipView::perform(Action action) {
    endDrag();
    lastClick = 0;
    if (auto window = getWindow(); window && GetCapture() == reinterpret_cast<HWND>(window->id)) ReleaseCapture();
    if (action == reset || action == full) {
        ready = action == full;
        box = ready ? bounds : RECT{};
        toolActive = false;
        painting = false;
        annotations.clear();
        return;
    }
    if (action >= pen && action <= arrow) {
        if (ready) {
            tool = Annotation::Kind(action - pen);
            toolActive = true;
        }
        invalidDraw();
        return;
    }
    if (action >= colorBlack && action <= colorYellow) {
        static constexpr uint32_t colors[] = {0xff202020, 0xffe53935, 0xff1976d2, 0xffffc107};
        annotationColor = colors[action - colorBlack];
        invalidDraw();
        return;
    }
    auto window = pinRef(getWindow());
    if (!window) return;
    auto hwnd = reinterpret_cast<HWND>(window->id);
    if (action == copy && mode == Mode::color) {
        result = pixels.crop({pointer.x, pointer.y, pointer.x + 1, pointer.y + 1});
    } else if (action == copy && mode == Mode::region) {
        result = pixels.crop(ready ? box : bounds);
    } else if (action == copy && mode == Mode::ocr) {
        result = selectedResult();
    } else if (action == copyImage || action == copy) {
        auto image = mode == Mode::ocr ? selectedResult() : pixels.crop(ready ? box : bounds);
        if (!image.copy(hwnd)) {
            MessageBoxW(hwnd, L"无法写入剪贴板，请重试。", L"截屏", MB_ICONERROR);
            return;
        }
    } else if (action == save) {
        SYSTEMTIME t{};
        GetLocalTime(&t);
        wchar_t path[MAX_PATH]{};
        swprintf_s(path, L"截屏 %04d-%02d-%02d %02d%02d%02d.png", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        OPENFILENAMEW dialog{sizeof(dialog)};
        dialog.hwndOwner = hwnd;
        dialog.lpstrFilter = L"PNG 图片 (*.png)\0*.png\0";
        dialog.lpstrDefExt = L"png";
        dialog.lpstrFile = path;
        dialog.nMaxFile = MAX_PATH;
        dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (!GetSaveFileNameW(&dialog)) return;
        auto image = mode == Mode::ocr ? selectedResult() : pixels.crop(ready ? box : bounds);
        if (!image.save(path)) {
            MessageBoxW(hwnd, L"无法保存 PNG，请选择其他位置。", L"截屏", MB_ICONERROR);
            return;
        }
    }
    window->close();
}

Pixels SnipView::selectedResult() const {
    RECT area = ready ? box : bounds;
    auto output = pixels.crop(area);
    if (output.data.empty()) return output;
    auto drawPoint = [&](int x, int y, uint32_t color) {
        x -= area.left;
        y -= area.top;
        for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
            int px = x + dx, py = y + dy;
            if (px >= 0 && px < output.width && py >= 0 && py < output.height)
                output.data[size_t(py) * output.width + px] = color;
        }
    };
    auto drawLine = [&](POINT a, POINT b, uint32_t color) {
        int length = std::max(std::abs(b.x - a.x), std::abs(b.y - a.y));
        for (int step = 0; step <= length; ++step) {
            int x = a.x + (b.x - a.x) * step / std::max(1, length);
            int y = a.y + (b.y - a.y) * step / std::max(1, length);
            drawPoint(x, y, color);
        }
    };
    for (const auto& annotation : annotations) {
        if (annotation.kind == Annotation::freehand) {
            for (size_t i = 1; i < annotation.points.size(); ++i)
                drawLine(annotation.points[i - 1], annotation.points[i], annotation.color);
            if (annotation.points.size() == 1) drawPoint(annotation.points.front().x, annotation.points.front().y, annotation.color);
        } else if (annotation.kind == Annotation::line) {
            drawLine(annotation.start, annotation.end, annotation.color);
        } else if (annotation.kind == Annotation::rectangle) {
            POINT a{std::min(annotation.start.x, annotation.end.x), std::min(annotation.start.y, annotation.end.y)};
            POINT b{std::max(annotation.start.x, annotation.end.x), std::max(annotation.start.y, annotation.end.y)};
            drawLine({a.x,a.y},{b.x,a.y},annotation.color);
            drawLine({b.x,a.y},{b.x,b.y},annotation.color);
            drawLine({b.x,b.y},{a.x,b.y},annotation.color);
            drawLine({a.x,b.y},{a.x,a.y},annotation.color);
        } else if (annotation.kind == Annotation::arrow) {
            drawLine(annotation.start, annotation.end, annotation.color);
            float dx = float(annotation.end.x - annotation.start.x), dy = float(annotation.end.y - annotation.start.y);
            float length = std::sqrt(dx * dx + dy * dy);
            if (length > 0) {
                float ux = dx / length, uy = dy / length;
                POINT left{LONG(annotation.end.x - ux * 12 - uy * 6), LONG(annotation.end.y - uy * 12 + ux * 6)};
                POINT right{LONG(annotation.end.x - ux * 12 + uy * 6), LONG(annotation.end.y - uy * 12 - ux * 6)};
                drawLine(annotation.end, left, annotation.color);
                drawLine(annotation.end, right, annotation.color);
            }
        }
    }
    return output;
}

namespace {
constexpr int panel = 0xff20242b, mint = 0xff57e3b4, white = 0xfff8fafb;

void fill(Canvas* c, float x, float y, float w, float h, int color, float radius = 0) {
    if (w <= 0 || h <= 0) return;
    c->beginPath();
    if (radius) c->roundRect(x, y, w, h, radius);
    else c->rect(x, y, w, h);
    c->fillColorByInt32(color);
    c->fill();
}

void label(Canvas* c, float x, float y, const std::string& text, float size) {
    c->fontFace("sans");
    c->fontSize(size);
    c->textAlign(CANVAS_ALIGN_CENTER | CANVAS_ALIGN_MIDDLE);
    c->fillColorByInt32(white);
    c->text(x, y, text.c_str());
}
}

void SnipView::drawToolbar(Canvas* c) {
    auto bar = toolbar();
    auto hover = button(pointer);
    int count = mode == Mode::ocr ? 14 : 13;
    float width = float(count * 40 + 12);
    int actions[14] = {full, reset, cancel, save, copy, copyImage, pen, line, rectangle, arrow,
                       colorBlack, colorRed, colorBlue, colorYellow};
    if (mode != Mode::ocr) {
        for (int i = 5; i < 13; ++i) actions[i] = actions[i + 1];
    }
    c->save();
    c->translate(float(bar.left), float(bar.top));
    c->scale(scale, scale);
    fill(c, 0, 3, width, 48, 0x42000000, 8);
    fill(c, 0, 0, width, 48, panel, 8);
    fill(c, 126, 12, 1, 24, 0xff454b53);
    fill(c, mode == Mode::ocr ? 246 : 206, 12, 1, 24, 0xff454b53);
    // Lucide 0.468.0: scan, undo-2, x, download, copy. See LICENSE-Lucide.txt.
    for (int slot = 0; slot < count; ++slot) {
        int i = actions[slot];
        c->save();
        c->translate(26.f + slot * 40, 24);
        if (i == copy || i == copyImage || i == colorBlack || i == colorRed || i == colorBlue || i == colorYellow || hover == i)
            fill(c, -17, -17, 34, 34, i == copy || i == copyImage ? (hover == i ? 0xff85f5cf : mint) : (hover == i || (i >= colorBlack && i <= colorYellow && annotationColor == (i == colorBlack ? 0xff202020 : i == colorRed ? 0xffe53935 : i == colorBlue ? 0xff1976d2 : 0xffffc107)) ? 0xff404851 : 0), 6);
        c->scale(.84f, .84f);
        c->translate(-12, -12);
        c->lineCap(CANVAS_CAP_ROUND);
        c->lineJoin(CANVAS_JOIN_ROUND);
        c->strokeWidth(2);
        c->strokeColorByInt32(i == copy || i == copyImage ? panel : (i == cancel && hover == i ? 0xffff8e8e : white));
        c->beginPath();
        switch (i) {
        case full:
            c->moveTo(3,7); c->lineTo(3,5); c->quadTo(3,3,5,3); c->lineTo(7,3);
            c->moveTo(17,3); c->lineTo(19,3); c->quadTo(21,3,21,5); c->lineTo(21,7);
            c->moveTo(21,17); c->lineTo(21,19); c->quadTo(21,21,19,21); c->lineTo(17,21);
            c->moveTo(7,21); c->lineTo(5,21); c->quadTo(3,21,3,19); c->lineTo(3,17);
            break;
        case reset:
            c->moveTo(9,14); c->lineTo(4,9); c->lineTo(9,4);
            c->moveTo(4,9); c->lineTo(14.5f,9); c->bezierTo(22,9,22,20,14.5f,20); c->lineTo(11,20);
            break;
        case cancel:
            c->moveTo(6,6); c->lineTo(18,18); c->moveTo(6,18); c->lineTo(18,6);
            break;
        case save:
            c->moveTo(21,15); c->lineTo(21,19); c->quadTo(21,21,19,21);
            c->lineTo(5,21); c->quadTo(3,21,3,19); c->lineTo(3,15);
            c->moveTo(7,10); c->lineTo(12,15); c->lineTo(17,10); c->moveTo(12,15); c->lineTo(12,3);
            break;
        case copy: case copyImage:
            if (mode == Mode::ocr) {
                c->moveTo(4,5); c->lineTo(20,5); c->moveTo(12,5); c->lineTo(12,20);
                c->moveTo(8,20); c->lineTo(16,20);
                break;
            }
            c->roundRect(8,8,14,14,2);
            c->stroke();
            c->beginPath();
            c->moveTo(4,16); c->quadTo(2,16,2,14); c->lineTo(2,4);
            c->quadTo(2,2,4,2); c->lineTo(14,2); c->quadTo(16,2,16,4);
            break;
        case pen:
            c->moveTo(4,17); c->lineTo(17,4);
            c->moveTo(4,20); c->lineTo(7,20); c->lineTo(20,7); c->lineTo(17,4);
            c->moveTo(4,17); c->lineTo(7,20);
            break;
        case line:
            c->moveTo(4,20); c->lineTo(20,4);
            break;
        case rectangle:
            c->rect(4,4,16,16);
            break;
        case arrow:
            c->moveTo(4,20); c->lineTo(20,4);
            c->moveTo(12,4); c->lineTo(20,4); c->lineTo(20,12);
            break;
        case colorBlack: case colorRed: case colorBlue: case colorYellow: {
            uint32_t color = i == colorBlack ? 0xff202020 : i == colorRed ? 0xffe53935 : i == colorBlue ? 0xff1976d2 : 0xffffc107;
            c->fillColorByInt32(color);
            c->circle(12,12,8);
            c->fill();
            break;
        }
        }
        c->stroke();
        c->restore();
    }
    if (hover != none) {
        static constexpr const char* names[] = {"", "全屏", "重新框选", "取消", "复制识别文字", "复制图片", "画笔", "直线", "矩形", "箭头", "黑色", "红色", "蓝色", "黄色"};
        int hoverSlot = 0;
        while (hoverSlot < count && actions[hoverSlot] != hover) ++hoverSlot;
        float x = std::clamp(26.f + hoverSlot * 40.f, 42.f, width - 42.f);
        float y = bar.bottom + 40 * scale < monitor.bottom && (!ready || bar.top >= box.bottom) ? 69.f : -21.f;
        fill(c, x - 42, y - 14, 84, 28, panel, 5);
        label(c, x, y, names[hoverSlot], 13);
    }
    c->restore();
}

void SnipView::drawLoupe(Canvas* c) {
    float x = pointer.x + 21 * scale, y = pointer.y + 21 * scale;
    if (x + 128 * scale > monitor.right) x = pointer.x - 149 * scale;
    if (y + 122 * scale > monitor.bottom) y = pointer.y - 143 * scale;
    auto bar = toolbar();
    if (mode != Mode::color && !drag && x < bar.right && x + 128 * scale > bar.left && y < bar.bottom && y + 122 * scale > bar.top)
        y = bar.bottom + 12 * scale;
    c->save();
    c->translate(x, y);
    c->scale(scale, scale);
    fill(c, 0, 0, 128, 122, panel, 7);
    for (int row = -4; row <= 4; ++row) {
        for (int col = -6; col <= 6; ++col) {
            auto sx = pointer.x + col, sy = pointer.y + row;
            if (sx >= 0 && sx < pixels.width && sy >= 0 && sy < pixels.height)
                fill(c, 59.5f + col * 9, 42.5f + row * 9, 9, 9, pixels.data[size_t(sy) * pixels.width + sx]);
        }
    }
    fill(c, 6, 42, 117, 10, 0x4857e3b4);
    fill(c, 59, 7, 10, 80, 0x4857e3b4);
    auto color = pixels.data[size_t(pointer.y) * pixels.width + pointer.x];
    fill(c, 58, 41, 12, 12, panel);
    fill(c, 59, 42, 10, 10, white);
    fill(c, 60, 43, 8, 8, color);
    fill(c, 15, 97, 15, 15, color, 3);
    label(c, 77, 104, std::format("#{:06X}", color & 0xffffff), 14);
    c->restore();
}

void SnipView::draw_self(Canvas* c) {
    if (!background && !c->updateVideoFrame(background, pixels.width, pixels.height,
            reinterpret_cast<const unsigned char*>(pixels.data.data()))) {
        if (auto window = getWindow()) PostMessageW(reinterpret_cast<HWND>(window->id), WM_CLOSE, 0, 0);
        return;
    }
    c->drawImage(background.get(), 0, 0, 1);
    if (mode == Mode::color) return drawLoupe(c);
    constexpr int dim = 0x73070c14;
    if (ready) {
        float x = float(box.left), y = float(box.top), w = float(box.right - box.left), h = float(box.bottom - box.top);
        fill(c, 0, 0, frame.width, y, dim);
        fill(c, 0, y, x, h, dim);
        fill(c, x + w, y, frame.width - x - w, h, dim);
        fill(c, 0, y + h, frame.width, frame.height - y - h, dim);
        c->beginPath();
        c->rect(x - .5f, y - .5f, w + 1, h + 1);
        c->strokeWidth(2 * scale);
        c->strokeColorByInt32(mint);
        c->stroke();
        auto drawAnnotation = [&](const Annotation& annotation) {
            c->lineCap(CANVAS_CAP_ROUND);
            c->lineJoin(CANVAS_JOIN_ROUND);
            c->strokeWidth(3 * scale);
            c->strokeColorByInt32(annotation.color);
            if (annotation.kind == Annotation::freehand) {
                if (annotation.points.empty()) return;
                c->beginPath();
                c->moveTo(float(annotation.points.front().x), float(annotation.points.front().y));
                for (size_t i = 1; i < annotation.points.size(); ++i)
                    c->lineTo(float(annotation.points[i].x), float(annotation.points[i].y));
                c->stroke();
            } else if (annotation.kind == Annotation::line) {
                c->beginPath();
                c->moveTo(float(annotation.start.x), float(annotation.start.y));
                c->lineTo(float(annotation.end.x), float(annotation.end.y));
                c->stroke();
            } else if (annotation.kind == Annotation::rectangle) {
                c->beginPath();
                c->rect(float(std::min(annotation.start.x, annotation.end.x)), float(std::min(annotation.start.y, annotation.end.y)),
                        float(std::abs(annotation.end.x - annotation.start.x)), float(std::abs(annotation.end.y - annotation.start.y)));
                c->stroke();
            } else if (annotation.kind == Annotation::arrow) {
                c->beginPath();
                c->moveTo(float(annotation.start.x), float(annotation.start.y));
                c->lineTo(float(annotation.end.x), float(annotation.end.y));
                float dx = float(annotation.end.x - annotation.start.x), dy = float(annotation.end.y - annotation.start.y);
                float length = std::sqrt(dx * dx + dy * dy);
                if (length > 0) {
                    float ux = dx / length, uy = dy / length;
                    c->moveTo(float(annotation.end.x), float(annotation.end.y));
                    c->lineTo(float(annotation.end.x - ux * 12 - uy * 6), float(annotation.end.y - uy * 12 + ux * 6));
                    c->moveTo(float(annotation.end.x), float(annotation.end.y));
                    c->lineTo(float(annotation.end.x - ux * 12 + uy * 6), float(annotation.end.y - uy * 12 - ux * 6));
                }
                c->stroke();
            }
        };
        for (const auto& annotation : annotations) drawAnnotation(annotation);
        if (painting) drawAnnotation(current);
        if (!drag) {
            for (int i = 0; i <= 2; ++i) for (int j = 0; j <= 2; ++j) {
                if (i == 1 && j == 1) continue;
                float cx = x + i * w / 2, cy = y + j * h / 2;
                fill(c, cx - 4 * scale, cy - 4 * scale, 8 * scale, 8 * scale, panel, 2);
                fill(c, cx - 3 * scale, cy - 3 * scale, 6 * scale, 6 * scale, mint, 1);
            }
        }
        float bx = std::min(x, frame.width - 140 * scale), by = y > 40 * scale ? y - 36 * scale : y + 10 * scale;
        fill(c, bx, by, 136 * scale, 26 * scale, panel, 5);
        label(c, bx + 68 * scale, by + 13 * scale, std::format("{} × {}", box.right - box.left, box.bottom - box.top), 13 * scale);
    } else fill(c, 0, 0, frame.width, frame.height, dim);
    if ((!ready || (drag && drag != move)) && button(pointer) == none) drawLoupe(c);
    if (mode == Mode::region) {
        if (!drag) {
            auto bar = toolbar();
            float step = (bar.right-bar.left)/3.f, y=(bar.top+bar.bottom)/2.f;
            fill(c,float(bar.left),float(bar.top),step*3,float(bar.bottom-bar.top),panel,6);
            fill(c,bar.left+step*2,y-18*scale,step-6*scale,36*scale,0xff087966,4);
            label(c,bar.left+step*.5f,y,"全屏",14*scale);
            label(c,bar.left+step*1.5f,y,"取消",14*scale);
            label(c,bar.left+step*2.5f-3*scale,y,"确认",14*scale);
        }
    } else if (!drag) drawToolbar(c);
}
}
