#include "PlayerView.h"
#include "Icons.h"
#include "Core/Window.h"
#include "Core/KeyEvent.h"
#include "Core/MouseEvent.h"
#include "Dialog/FileDialog.h"
#include <format>

using media::Phase;
namespace {
constexpr int accent = 0xff74ebcb, light = 0xfff4f5f6, dim = 0xffa1a4ad;
float ratio(float x, float start, float width) {
    return std::clamp((x - start) / std::max(width, 1.f), 0.f, 1.f);
}
std::string timestamp(double time) {
    int t = int(time);
    if (t >= 3600) return std::format("{}:{:02}:{:02}", t/3600, t/60%60, t%60);
    return std::format("{:02}:{:02}", t/60, t%60);
}
}

void PlayerView::onMounted() {
    refresh = mkTimerInterval(CLOSURE([self = pinRef(this)] { self->tick(); }), 15);
}
void PlayerView::onUnmounting() {
    if (refresh) refresh->cancel();
    player.close();
}
void PlayerView::tick() {
    auto next = player.status();
    bool changed = next.phase != state.phase || next.picture != state.picture ||
                   int(next.position * 10) != int(state.position * 10);
    state = std::move(next);
    if (changed) invalidDraw();
}
void PlayerView::open(const std::string& path) {
    if (path.empty()) return;
    filename = path.substr(path.find_last_of("/\\") + 1);
    getWindow()->setTitle((filename + "   |   MediaPlay").c_str());
    player.open(path);
    uploaded.reset();
    state = player.status();
    invalidDraw();
}
void PlayerView::chooseFile() {
    open(FileDialog_getFirstOpenFileName("", "打开媒体文件"));
}
void PlayerView::toggleFullscreen() {
    HWND hwnd = reinterpret_cast<HWND>(getWindow()->id);
    if (!fullscreen) {
        oldStyle = GetWindowLongPtrW(hwnd, GWL_STYLE);
        MONITORINFO mon{sizeof(mon)};
        if (!GetWindowPlacement(hwnd, &placement) ||
            !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mon)) return;
        SetWindowLongPtrW(hwnd, GWL_STYLE, oldStyle & ~WS_OVERLAPPEDWINDOW);
        auto r = mon.rcMonitor;
        SetWindowPos(hwnd, HWND_TOP, r.left, r.top, r.right-r.left, r.bottom-r.top, SWP_FRAMECHANGED);
    } else {
        SetWindowLongPtrW(hwnd, GWL_STYLE, oldStyle);
        SetWindowPlacement(hwnd, &placement);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    fullscreen = !fullscreen;
    invalidLayout();
}
void PlayerView::adjust(float level) {
    volume = std::clamp(level, 0.f, 1.f);
    muted = false;
    player.volume(volume);
    invalidDraw();
}
void PlayerView::activate(Action action) {
    switch (action) {
    case browse: chooseFile(); break;
    case play:
        if (state.phase == Phase::empty || state.phase == Phase::failed) chooseFile();
        else player.toggle();
        break;
    case back: player.seek(state.position - 10); break;
    case forward: player.seek(state.position + 10); break;
    case sound:
        muted = !muted;
        player.volume(muted ? 0 : volume);
        break;
    case expand: toggleFullscreen(); break;
    default: break;
    }
    invalidDraw();
}
void PlayerView::key(Event* e) {
    auto k = dynamic_cast<KeyEvent*>(e);
    if (!k || !k->isKeyDown) return;
    switch (k->char_code) {
    case 'O': if (k->ctrl) chooseFile(); break;
    case 'M': activate(sound); break;
    case VK_SPACE: activate(play); break;
    case VK_LEFT: activate(back); break;
    case VK_RIGHT: activate(forward); break;
    case VK_UP: adjust(volume + 0.05f); break;
    case VK_DOWN: adjust(volume - 0.05f); break;
    case 'F': case VK_F11: toggleFullscreen(); break;
    case VK_ESCAPE: if (fullscreen) toggleFullscreen(); break;
    }
}
PlayerView::Action PlayerView::hit(float x, float y) {
    auto [w,h] = std::pair{frame.width, frame.height};
    if (y < h-88) return state.phase == Phase::empty || state.phase == Phase::failed ? browse : play;
    if (y < h-60) return state.duration > 0 ? timeline : none;
    if (x < 60) return browse;
    if (x > w-58) return expand;
    if (std::abs(x-w/2) < 25) return play;
    if (w >= 320 && std::abs(x-w/2+56) < 22) return back;
    if (w >= 320 && std::abs(x-w/2-56) < 22) return forward;
    if (w >= 560 && x > w-164 && x <= w-68) return gain;
    if (w >= 560 && std::abs(x-w+186) < 20) return sound;
    return none;
}
void PlayerView::onEvent(Event* e) {
    auto me = dynamic_cast<MouseEvent*>(e);
    if (!me || me->isCapture) return;
    if (me->name == "mouseleave") {
        hoverAction = none;
        invalidDraw();
        return;
    }
    if (auto wheel = dynamic_cast<WheelEvent*>(me)) {
        adjust(volume + (wheel->deltaY > 0 ? 0.05f : -0.05f));
        return;
    }
    if (me->button != 0) return;
    pointerX = me->clientX;
    pointerY = me->clientY;
    hoverAction = hit(pointerX, me->clientY);
    if (me->isMouseDown) pressed = hoverAction;
    if (pressed == gain) adjust(ratio(pointerX, frame.width-158, 84));
    if (me->isMouseUp) {
        auto action = std::exchange(pressed, none);
        if (action == timeline) player.seek(ratio(pointerX, 24, frame.width-48) * state.duration);
        else if (action == hoverAction && me->isClick()) activate(action);
    }
    invalidDraw();
}

void PlayerView::draw_self(Canvas* c) {
    float w = frame.width, h = frame.height;
    if (w < 64 || h < 96) return;
    float mid = w/2, stage = h-88, cy = h-33;
    auto box = [&](float x, float y, float width, float height, float radius, int color) {
        if (width <= 0 || height <= 0) return;
        c->beginPath();
        c->roundRect(x, y, width, height, radius);
        c->fillColorByInt32(color);
        c->fill();
    };
    auto label = [&](float x, float y, std::string text, float size, int color,
                     const char* font = "sans", int align = CANVAS_ALIGN_CENTER) {
        c->fontFace(font);
        c->fontSize(size);
        c->textAlign(align | CANVAS_ALIGN_MIDDLE);
        c->fillColorByInt32(color);
        c->text(x, y, text.c_str());
    };
    using media::Icon;
    box(0, 0, w, h, 0, 0xff101113);
    if (auto p = state.picture) {
        if (uploaded != p && c->updateVideoFrame(frameBitmap, p->width, p->height, p->bgra.data()))
            uploaded = p;
        float dw = std::min(w, float(stage * p->aspect)), dh = float(dw / p->aspect);
        if (uploaded == p)
            c->drawImageAtRect(frameBitmap.get(), 0, 0, float(p->width), float(p->height),
                               (w-dw)/2, (stage-dh)/2, dw, dh, 1);
    } else if (state.phase == Phase::empty || state.phase == Phase::failed) {
        bool failed = state.phase == Phase::failed;
        drawIcon(c, mid, stage/2-50, Icon::clapperboard, 46, accent);
        label(mid, stage/2, failed ? "无法播放此文件" : "MediaPlay", 25, light, "Segoe UI Semibold");
        if (failed) label(mid, stage/2+28, state.error, 13, dim);
        float top = stage/2 + (failed ? 58 : 38);
        box(mid-76, top, 152, 42, 7, hoverAction == browse ? 0xffa2f9df : accent);
        drawIcon(c, mid-42, top+21, Icon::folderOpen, 19, 0xff111516);
        label(mid+14, top+21, "打开文件", 15, 0xff111516);
    } else if (state.phase == Phase::opening) {
        label(mid, stage/2, "正在打开…", 16, dim);
    } else if (!state.video) {
        drawIcon(c, mid, stage/2-32, Icon::music, 50, accent);
        c->save();
        c->scissor(24, 0, w-48, stage);
        label(mid, stage/2+30, filename, 20, light);
        c->restore();
    }
    if (state.audio && !state.output)
        label(mid, 26, "音频设备不可用", 14, 0xffffba78);
    box(0, stage, w, 88, 0, 0xff1c1e22);
    auto track = [&](float start, float y, float width, float amount, bool active) {
        box(start, y-2, width, 4, 2, 0xff45474e);
        box(start, y-2, width*amount, 4, 2, accent);
        float r = active ? 6.f : 4.f;
        box(start+width*amount-r, y-r, r*2, r*2, r, accent);
    };
    double time = pressed == timeline ? state.duration * ratio(pointerX,24,w-48) : state.position;
    track(24, stage+14, w-48, float(std::min(1.0, state.duration > 0 ? time/state.duration : 0)),
          hoverAction == timeline || pressed == timeline);
    auto color = [&](Action a) { return hoverAction == a ? accent : light; };
    drawIcon(c, 34, cy, Icon::folderOpen, 22, color(browse));
    if (w >= 560) {
        label(68, cy, timestamp(time) + "  /  " + timestamp(state.duration), 13, dim, "Segoe UI", CANVAS_ALIGN_LEFT);
        drawIcon(c, w-186, cy, muted || volume == 0 ? Icon::volumeX : Icon::volume2, 22, color(sound));
        track(w-158, cy, 84, muted ? 0 : volume, hoverAction == gain);
    }
    if (w >= 320) {
        drawIcon(c, mid-56, cy, Icon::rotateCcw, 23, color(back));
        drawIcon(c, mid+56, cy, Icon::rotateCw, 23, color(forward));
    }
    box(mid-22, cy-22, 44, 44, 22, hoverAction == play ? 0xffa2f9df : accent);
    drawIcon(c, mid, cy, state.phase == Phase::playing ? Icon::pause :
             state.phase == Phase::ended ? Icon::refreshCw : Icon::play, 23, 0xff111516);
    drawIcon(c, w-32, cy, fullscreen ? Icon::minimize : Icon::maximize, 21, color(expand));
    auto active = pressed == timeline || pressed == gain ? pressed : hoverAction;
    if (w < 180 || h < 150 || (pointerY < stage && pressed == none)) return;
    std::string tip;
    switch (active) {
    case timeline:
        if (state.duration > 0) tip = timestamp(ratio(pointerX, 24, w-48) * state.duration);
        break;
    case gain: tip = std::format("{}%", std::lround((muted ? 0 : volume) * 100)); break;
    case browse: tip = "打开文件"; break;
    case play:
        tip = state.phase == Phase::playing ? "暂停" :
              state.phase == Phase::ended ? "重新播放" : "播放";
        break;
    case back: tip = "后退 10 秒"; break;
    case forward: tip = "前进 10 秒"; break;
    case sound: tip = muted ? "取消静音" : "静音"; break;
    case expand: tip = fullscreen ? "退出全屏" : "全屏"; break;
    default: break;
    }
    if (!tip.empty()) {
        float x = std::clamp(pointerX, 62.f, w-62);
        box(x-54, stage-40, 108, 30, 5, 0xf8313339);
        label(x, stage-25, tip, 13, light);
    }
}
