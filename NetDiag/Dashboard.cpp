#include "Dashboard.h"
#include "Core/Focus.h"
#include "Core/KeyEvent.h"
#include "Core/Window.h"
#include "Dialog/Toast.h"
#include <windows.h>
#include <format>

namespace diag {
namespace {
constexpr int inkText = 0xff182435, muted = 0xff607086, blue = 0xff1765dd, line = 0xffdce4ed;
constexpr int green = 0xff037d61, orange = 0xffb45319, white = 0xffffffff;
constexpr float side = 312, left = side + 32;

void fill(Canvas* c, float x, float y, float w, float h, int color, float radius = 0) {
    c->beginPath();
    if (radius) c->roundRect(x, y, w, h, radius);
    else c->rect(x, y, w, h);
    c->fillColorByInt32(color);
    c->fill();
}

void text(Canvas* c, float x, float y, const std::string& value, float size = 14, int color = inkText,
          int alignment = CANVAS_ALIGN_LEFT, float limit = 0) {
    c->save();
    if (limit > 0) c->intersectScissor(x, y - size, limit, size * 2);
    c->fontFace("sans");
    c->fontSize(size);
    c->textAlign(alignment | CANVAS_ALIGN_MIDDLE);
    c->fillColorByInt32(color);
    c->text(x, y, value.c_str());
    c->restore();
}

// Paths adapted from Lucide 0.468.0. See LICENSE-Lucide.txt.
enum class Icon { activity, copy, refresh, play, stop, down };
void icon(Canvas* c, Icon kind, float x, float y, int color, float size = 16) {
    c->save();
    c->translate(x - size / 2, y - size / 2);
    c->scale(size / 24, size / 24);
    c->lineCap(CANVAS_CAP_ROUND);
    c->lineJoin(CANVAS_JOIN_ROUND);
    c->strokeWidth(2);
    c->strokeColorByInt32(color);
    c->beginPath();
    switch (kind) {
    case Icon::activity:
        c->moveTo(2,12); c->lineTo(6,12); c->lineTo(9,2); c->lineTo(15,22); c->lineTo(18,12); c->lineTo(22,12);
        break;
    case Icon::copy:
        c->roundRect(8,8,14,14,2); c->stroke(); c->beginPath();
        c->moveTo(4,16); c->quadTo(2,16,2,14); c->lineTo(2,4); c->quadTo(2,2,4,2);
        c->lineTo(14,2); c->quadTo(16,2,16,4);
        break;
    case Icon::refresh:
        c->moveTo(3,12); c->bezierTo(3,4,13,0,19,6); c->lineTo(21,8);
        c->moveTo(21,3); c->lineTo(21,8); c->lineTo(16,8);
        c->moveTo(21,12); c->bezierTo(21,20,11,24,5,18); c->lineTo(3,16);
        c->moveTo(8,16); c->lineTo(3,16); c->lineTo(3,21);
        break;
    case Icon::play: c->moveTo(6,3); c->lineTo(20,12); c->lineTo(6,21); c->closePath(); break;
    case Icon::stop: c->roundRect(4,4,16,16,2); break;
    case Icon::down: c->moveTo(6,9); c->lineTo(12,15); c->lineTo(18,9); break;
    }
    c->stroke();
    c->restore();
}

class ActionButton final : public Button {
public:
    Icon glyph = Icon::play;
    std::string caption;
    void draw_self(Canvas* c) override {
        View::draw_self(c);
        auto size = getSizeWithoutMargin();
        if (glyph == Icon::down) {
            text(c, 12, size.y / 2, caption, 14, inkText, CANVAS_ALIGN_LEFT, size.x - 46);
            icon(c, glyph, size.x - 19, size.y / 2, muted);
        } else {
            icon(c, glyph, 19, size.y / 2, labelColor);
            text(c, 34, size.y / 2, caption, 14, labelColor);
        }
    }
};

std::wstring wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring out(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}
}

void Dashboard::setup() {
    auto self = pinRef(this);
    auto makeButton = [&](Icon glyph, std::string label, int bg, int hover, int fg, auto handler) {
        auto button = gc::make<ActionButton>();
        button->setLabel("");
        button->glyph = glyph;
        button->caption = std::move(label);
        button->setNormalBg(bg);
        button->hoverBg = hover;
        button->labelColor = fg;
        button->onClick = CLOSURE([self, handler](MouseEvent*) { (self.get()->*handler)(); });
        appendChild(button.get());
        return button;
    };
    start = makeButton(Icon::play, "开始检测", blue, 0xff1256b9, white, &Dashboard::toggle);
    copy = makeButton(Icon::copy, "复制报告", 0xffedf4ff, 0xffdae9ff, blue, &Dashboard::copyReport);
    refresh = makeButton(Icon::refresh, "刷新", 0x00000000, 0xffe1ebfb, blue, &Dashboard::reload);
    choose = makeButton(Icon::down, "正在读取…", white, 0xffedf4ff, inkText, &Dashboard::selectAdapter);
    choose->border.setAll(1, line);
    for (auto field : {&host, &port}) {
        *field = gc::make<EditText>();
        auto input = field->get();
        input->border.setAll(1, 0xffc9d4e2);
        input->radius.setAll(6);
        input->padding.setAxis(0, 10);
        input->backgroundColor = white;
        input->font_size = 15;
        input->color = inkText;
        appendChild(input);
    }
    host->placeholder = "域名或 IP 地址";
    port->placeholder = "可选";
    host->setValue("localhost");
    timer = mkTimerInterval(CLOSURE([self] { self->tick(); }), 80);
    reload();
    toggle();
}

void Dashboard::layoutContent(Frame* ctx) {
    float right = ctx->width - 32;
    auto place = [](View* view, float x, float y, float w, float h) {
        view->frame.setTight(w, h);
        view->frame.setPosition(x, y);
        view->layout(&view->frame);
    };
    place(copy.get(), right - 106, 16, 106, 34);
    place(refresh.get(), side - 96, 84, 76, 32);
    place(choose.get(), 24, 127, side - 48, 38);
    place(host.get(), left, 122, right - left - 240, 42);
    place(port.get(), right - 228, 122, 104, 42);
    place(start.get(), right - 112, 122, 112, 42);
}

const Adapter* Dashboard::adapter() const {
    return selected < cards.size() ? &cards[selected] : nullptr;
}

void Dashboard::reload() {
    if (pending.valid()) return;
    pending = std::async(std::launch::async, adapters);
    static_cast<ActionButton*>(refresh.get())->caption = "读取";
    invalidDraw();
}

void Dashboard::selectAdapter() {
    if (cards.empty()) return;
    auto menu = CreatePopupMenu();
    if (!menu) return;
    for (size_t i = 0; i < cards.size(); ++i) {
        auto name = wide(cards[i].name + (cards[i].up ? "" : "   (未连接)"));
        AppendMenuW(menu, MF_STRING | (i == selected ? MF_CHECKED : 0), i + 1, name.c_str());
    }
    auto hwnd = reinterpret_cast<HWND>(getWindow()->id);
    auto r = choose->get_abs_rect();
    POINT p{LONG(r.x), LONG(r.y + r.h)};
    ClientToScreen(hwnd, &p);
    int choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, p.x, p.y, 0, hwnd, nullptr);
    DestroyMenu(menu);
    if (!choice) return;
    selected = choice - 1;
    offset = 0;
    static_cast<ActionButton*>(choose.get())->caption = cards[selected].name;
    invalidDraw();
}

void Dashboard::toggle() {
    if (result.active()) {
        job.cancel();
        return;
    }
    Target target;
    auto error = parseTarget(host->value, port->value, target);
    if (!error.empty()) return showToast(error);
    job.start(std::move(target));
    tick();
}

void Dashboard::tick() {
    if (pending.valid() && pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto id = adapter() ? adapter()->id : "";
        cards = pending.get();
        selected = 0;
        for (size_t i = 0; i < cards.size(); ++i) if (cards[i].id == id) selected = i;
        offset = 0;
        static_cast<ActionButton*>(choose.get())->caption = adapter() ? adapter()->name : "未找到网卡";
        static_cast<ActionButton*>(refresh.get())->caption = "刷新";
        invalidDraw();
    }
    auto next = job.snapshot();
    if (next.stage == result.stage && next.samples.size() == result.samples.size() && next.timestamp == result.timestamp) return;
    result = std::move(next);
    auto button = static_cast<ActionButton*>(start.get());
    button->glyph = result.active() ? Icon::stop : Icon::play;
    button->caption = result.active() ? "停止检测" : "开始检测";
    button->normalBg = result.active() ? 0xffba453b : blue;
    button->hoverBg = result.active() ? 0xffa33730 : 0xff1256b9;
    button->react();
    invalidDraw();
}

void Dashboard::shutdown() {
    timer->cancel();
    job.shutdown();
    if (pending.valid()) pending.wait();
}

void Dashboard::copyReport() {
    auto data = wide(report(result, adapter()));
    size_t bytes = (data.size() + 1) * sizeof(wchar_t);
    auto block = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (block) {
        if (auto memory = GlobalLock(block)) {
            memcpy(memory, data.c_str(), bytes);
            GlobalUnlock(block);
            if (OpenClipboard(reinterpret_cast<HWND>(getWindow()->id))) {
                bool copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, block);
                CloseClipboard();
                if (copied) return showToast("已复制诊断报告", 1300);
            }
        }
        GlobalFree(block);
    }
    showToast("无法写入剪贴板");
}

void Dashboard::key(Event* e) {
    auto k = dynamic_cast<KeyEvent*>(e);
    if (!k || !k->isKeyDown) return;
    if (k->char_code == VK_RETURN && !result.active()) toggle();
    if (k->char_code == VK_ESCAPE) job.cancel();
    if (k->char_code == VK_F5) reload();
    if (k->char_code == VK_TAB) insFocus()->focus(insFocus()->isFocus(host.get()) ? port.get() : host.get());
}

void Dashboard::onEvent(Event* e) {
    View::onEvent(e);
    auto wheel = dynamic_cast<WheelEvent*>(e);
    if (!wheel || wheel->isCapture || wheel->clientX > side || !adapter()) return;
    int rows = std::max(1, int(frame.height - 422) / 33);
    offset = std::clamp(offset + (wheel->deltaY > 0 ? -1 : 1), 0, std::max(0, int(adapter()->neighbors.size()) - rows));
    invalidDraw();
}

void Dashboard::drawLocal(Canvas* c) {
    auto a = adapter();
    fill(c, 0, 66, side, frame.height - 66, 0xfff4f7fb);
    fill(c, side, 66, 1, frame.height - 66, line);
    text(c, 24, 100, "本机网络", 17);
    if (!a) return;
    fill(c, 25, 185, 8, 8, a->up ? green : muted, 4);
    text(c, 41, 189, a->up ? "已连接" : "未连接", 13, a->up ? green : muted);
    text(c, side - 24, 189, a->speed, 13, muted, CANVAS_ALIGN_RIGHT);
    auto row = [&](int y, const char* name, const std::string& value) {
        text(c, 24, float(y), name, 13, muted);
        text(c, 98, float(y), value.empty() ? "-" : value, 13, inkText, CANVAS_ALIGN_LEFT, side - 115);
    };
    auto first = [](const auto& list, size_t index = 0) { return index < list.size() ? list[index] : ""; };
    row(227, "IP 地址", first(a->addresses));
    row(260, "网关", first(a->gateways));
    row(293, "首选 DNS", first(a->dns));
    row(326, "备用 DNS", first(a->dns, 1));
    fill(c, 24, 354, side - 48, 1, line);
    text(c, 24, 383, "邻居缓存", 16);
    int count = int(a->neighbors.size());
    int rows = std::max(1, int(frame.height - 422) / 33);
    offset = std::min(offset, std::max(0, count - rows));
    text(c, side - 24, 383, std::format("{} 条", count), 13, muted, CANVAS_ALIGN_RIGHT);
    text(c, 24, 418, "IPv4", 12, muted);
    text(c, side - 24, 418, "MAC 地址", 12, muted, CANVAS_ALIGN_RIGHT);
    if (!count) text(c, 24, 451, "暂无缓存记录", 13, muted);
    for (int i = 0; i < rows && i + offset < count; ++i) {
        auto& n = a->neighbors[i + offset];
        text(c, 24, 451.f + i * 33, n.ip, 13);
        text(c, side - 24, 451.f + i * 33, n.mac, 13, muted, CANVAS_ALIGN_RIGHT);
    }
    if (count > rows) {
        float step = (frame.height - 450) / count;
        fill(c, side - 9, 435 + offset * step, 4, rows * step, 0xffaab8cb, 2);
    }
}

void Dashboard::drawResults(Canvas* c) {
    const float right = frame.width - 32, width = right - left;
    const auto& r = result;
    auto stats = summarize(r.samples);
    text(c, left, 99, "目标地址", 14, muted);
    text(c, right - 228, 99, "TCP 端口", 14, muted);
    text(c, left, 206, "检测结果", 17);
    text(c, left + 90, 207, r.target.host, 14, muted, CANVAS_ALIGN_LEFT, width - 210);
    text(c, right, 207, r.status(), 14, r.stage == Stage::failed ? orange : blue, CANVAS_ALIGN_RIGHT);
    fill(c, left, 230, width, 1, line);
    text(c, left, 255, "地址解析", 14, muted);
    text(c, left + 108, 255, r.address.empty() ? "-" : r.address, 14, inkText, CANVAS_ALIGN_LEFT, width - 225);
    text(c, right, 255, r.dns, 14, green, CANVAS_ALIGN_RIGHT);
    text(c, left, 294, "TCP 连接", 14, muted);
    text(c, left + 108, 294, r.target.port ? std::format("端口 {}", r.target.port) : "未指定端口", 14, r.target.port ? inkText : muted);
    text(c, right, 294, !r.target.port ? "已跳过" : r.tcp.empty() ? "-" : r.tcp, 14,
         r.tcp.empty() ? muted : r.connected ? green : orange, CANVAS_ALIGN_RIGHT);
    fill(c, left, 318, width, 1, line);
    text(c, left, 352, "Ping 延迟", 17);
    text(c, right, 352, std::format("已发送 {}   /   收到 {}", r.samples.size(), stats.replies), 13, muted, CANVAS_ALIGN_RIGHT);
    auto metric = [&](int index, const char* name, const std::string& value, int color = inkText) {
        float x = left + index * (width + 12) / 4;
        text(c, x, 390, name, 13, muted);
        text(c, x, 418, value, 21, color);
    };
    metric(0, "平均延迟", stats.replies ? std::format("{:.1f} ms", stats.average) : "-", blue);
    metric(1, "最小延迟", stats.replies ? std::format("{} ms", stats.minimum) : "-");
    metric(2, "最大延迟", stats.replies ? std::format("{} ms", stats.maximum) : "-");
    metric(3, "丢包率", r.samples.empty() ? "-" : std::format("{:.1f}%", stats.loss), stats.loss ? orange : green);
    float bottom = frame.height - 91, height = std::max(40.f, bottom - 464);
    float step = width / probes;
    for (int i = 0; i <= 3; ++i) fill(c, left, std::round(bottom - i * height / 3), width, 1, 0xffe6ecf3);
    for (int i = 0; i < probes; ++i) {
        float x = left + (i + .5f) * step;
        text(c, x, bottom + 17, std::to_string(i + 1), 12, muted, CANVAS_ALIGN_CENTER);
        if (i >= int(r.samples.size())) continue;
        auto ms = r.samples[i];
        float bar = ms ? 5 + (height - 5) * *ms / std::max(1ul, stats.maximum) : 5;
        fill(c, x - 14, bottom - bar, 28, bar, ms ? blue : orange, 2);
        text(c, x, bottom - bar - 12, ms ? std::to_string(*ms) : "丢失", 12, ms ? muted : orange, CANVAS_ALIGN_CENTER);
    }
    fill(c, left, frame.height - 55, width, 1, line);
    bool warning = !r.error.empty() || stats.loss || (!r.tcp.empty() && !r.connected);
    int color = warning ? orange : r.stage == Stage::done ? green : muted;
    fill(c, left, frame.height - 31, 8, 8, color, 4);
    text(c, left + 17, frame.height - 27, r.summary(), 14, color);
    text(c, right, frame.height - 27, r.timestamp.substr(std::min<size_t>(11, r.timestamp.size())), 13, muted, CANVAS_ALIGN_RIGHT);
}

void Dashboard::draw_self(Canvas* c) {
    fill(c, 0, 0, frame.width, frame.height, white);
    fill(c, 24, 16, 34, 34, blue, 8);
    icon(c, Icon::activity, 41, 33, white, 23);
    text(c, 70, 32, "NetDiag", 22);
    fill(c, 168, 24, 1, 18, line);
    text(c, 186, 33, "网络诊断", 15, muted);
    fill(c, 0, 65, frame.width, 1, line);
    drawLocal(c);
    drawResults(c);
}
}
