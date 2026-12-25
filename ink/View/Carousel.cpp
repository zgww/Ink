#include "Carousel.h"
#include <windows.h>
using namespace inkui;

Carousel::Carousel() : SlidingControl(580, 228) { cursor = "pointer"; }
void Carousel::clearCache() {
    for (auto& img : images) img.reset();
    loaded[0] = loaded[1] = -1;
}
void Carousel::setSlides(std::vector<Slide> data) {
    slides = std::move(data);
    current = slides.empty() ? -1 : 0;
    outgoing = -1;
    swiping = false;
    clearCache();
    snapTo(0);
    schedule();
}
void Carousel::setAutoPlay(int ms) {
    interval = ms > 0 ? std::max(500, ms) : 0;
    schedule();
}
void Carousel::schedule() {
    if (playback) playback->cancel();
    playback.reset();
    if (!mounted || !interval || count() < 2) return;
    playback = mkTimerInterval(CLOSURE([self = pinRef(this)] {
        if (self->hover || self->swiping) return;
        for (ViewBase* v = self.get(); v; v = dynamic_cast<ViewBase*>(v->parent.get()))
            if (!v->visible) return;
        self->next();
    }), interval);
}
void Carousel::onMounted() { schedule(); }
void Carousel::onUnmounting() {
    if (playback) playback->cancel();
    playback.reset();
    swiping = false;
    clearCache();
    SlidingControl::onUnmounting();
}
void Carousel::change(int i, int direction) {
    if (i < 0 || i >= count() || i == current) return;
    outgoing = current;
    current = i;
    snapTo(direction + (swiping ? offset : 0));
    swiping = false;
    slideTo(0);
    if (playback) playback->restart();
    if (onChanged) onChanged->invoke(i);
}
void Carousel::select(int i) { change(i, i > current ? 1 : -1); }
void Carousel::next() {
    if (count()) change((current + 1) % count(), 1);
}
void Carousel::previous() {
    if (count()) change((current + count() - 1) % count(), -1);
}
Image* Carousel::image(Canvas* c, int i) {
    if (slides[i].path.empty()) return nullptr;
    for (int k = 0; k < 2; ++k)
        if (loaded[k] == i) return images[k].get();
    // Keep the other half of the transition cached when loading a new image.
    int keep = i == current ? outgoing : current;
    int slot = keep >= 0 && loaded[0] == keep ? 1 : 0;
    images[slot] = c->createImage(slides[i].path.c_str(), 2048);
    loaded[slot] = i;
    return images[slot].get();
}
void Carousel::paintSlide(Canvas* c, int i, float x, float w, float h) {
    c->save();
    c->translate(x, 0);
    c->intersectScissor(0, 0, w, h);
    box(c, 0, 0, w, h, 0xff28476a);
    if (drawSlide) {
        c->save();
        drawSlide->invoke(c, i, w, h);
        c->restore();
    } else if (auto img = image(c, i)) {
        float iw = img->width(), ih = img->height();
        float scale = std::max(w / iw, h / ih);
        c->save();
        c->translate((w - iw * scale) / 2, (h - ih * scale) / 2);
        c->drawImageAtRect(img, 0, 0, iw, ih, 0, 0, iw * scale, ih * scale, 1);
        c->restore();
    } else {
        label(c, 44, h * .4f, w - 88, "图片不可用", white, 14, true);
    }
    c->beginPath();
    c->rect(0, 0, w, h);
    c->linearGradient(true, 0, h * .3f, 0, h, 0x00102035, 0xc0102035);
    c->fill();
    auto& slide = slides[i];
    label(c, 24, h - (slide.description.empty() ? 46 : 65), w - 48, slide.title, white, 21);
    label(c, 24, h - 40, w - 48, slide.description, 0xffe2edf9, 13);
    c->restore();
}
void Carousel::paint(Canvas* c, float w, float h) {
    if (!count()) {
        box(c, 0, 0, w, h, surface, 7);
        label(c, 0, h / 2, w, "暂无图片", muted, 14, true);
        return;
    }
    paintSlide(c, current, offset * w, w, h);
    if (offset && outgoing >= 0) paintSlide(c, outgoing, (offset > 0 ? offset - 1 : offset + 1) * w, w, h);
    if (count() < 2) return;
    for (int i = 0; i < 2; ++i) {
        float x = i ? w - 42 : 10;
        box(c, x, h / 2 - 16, 32, 32, 0x75102035, 16);
        label(c, x, h / 2, 32, i ? "\uE76C" : "\uE76B", white, 14, true, "Segoe MDL2 Assets");
    }
    float step = std::min(22.f, w / count());
    for (int i = 0; i < count(); ++i) {
        float x = w / 2 + (i - (count() - 1) * .5f) * step;
        float width = std::min(step * .85f, i == current ? 18.f : 6.f);
        box(c, x - width / 2, h - 19, width, 6, i == current ? white : 0x88ffffff, 3);
    }
    box(c, w - 68, 12, 56, 24, 0x75102035, 12);
    label(c, w - 68, 24, 56, std::format("{} / {}", current + 1, count()), white, 12, true);
}
void Carousel::press(float x, float y, MouseEvent* e) {
    if (count() < 2) return;
    if (std::abs(y - ch() / 2) <= 22) {
        if (x < 46) return previous();
        if (x >= cw() - 46) return next();
    }
    float step = std::min(22.f, cw() / count());
    float dot = (x - cw() / 2) / step + count() * .5f;
    if (y >= ch() - 30 && dot >= 0 && dot < count()) return select(int(dot));
    downX = x;
    swiping = true;
    snapTo(0);
    startDrag(e);
}
void Carousel::dragged(float x, float) {
    if (!swiping || count() < 2) return;
    outgoing = (current + (x < downX ? 1 : count() - 1)) % count();
    snapTo(std::clamp((x - downX) / std::max(1.f, cw()), -1.f, 1.f));
}
void Carousel::dragEnded() {
    if (!swiping) return;
    if (offset <= -.16f) return next();
    if (offset >= .16f) return previous();
    swiping = false;
    slideTo(0);
}
bool Carousel::key(int k) {
    if (k == VK_LEFT) previous();
    else if (k == VK_RIGHT) next();
    else if (k == VK_HOME) select(0);
    else if (k == VK_END) select(count() - 1);
    else return false;
    return true;
}
