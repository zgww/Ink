#include "Toast.h"
#include "../Core/Window.h"
#include "../Core/App.h"
#include "../View/Control.h"

Toast::Toast() {
	backgroundColor = bgColor;
	radius.setAll(8);
	padding.setAxis(10, 16);
	visible = false;
}

void Toast::showMessage(const std::string& msg, int durationMs, Level type) {
	if (msg.empty()) return dismiss();
	message = msg;
	level = type;
	switch (level) {
	case Level::Info: backgroundColor = bgColor; break;
	case Level::Success: backgroundColor = 0xff087963; break;
	case Level::Warning: backgroundColor = 0xff995600; break;
	case Level::Error: backgroundColor = 0xffb33344; break;
	}
	if (dismissTimer) dismissTimer->cancel();
	duration = std::max(1, durationMs);
	visible = true;
	invalidLayout();
	dismissTimer = mkTimerTimeout(CLOSURE([self = pinRef(this)] { self->dismiss(); }), duration);
}

void Toast::dismiss() {
	if (dismissTimer) dismissTimer->cancel();
	dismissTimer.reset();
	setVisible(false);
}

void Toast::drawOverlay(Canvas* canvas, float clientWidth, float clientHeight) {
	if (!visible || clientWidth <= 24 || clientHeight <= 0) return;
	canvas->save();
	canvas->fontFace("sans");
	canvas->fontSize(14);
	const float natural = canvas->textBounds(0, 0, message.c_str(), nullptr, nullptr) + padding.hor() + 26;
	const float w = std::min(natural, clientWidth - 24);
	const float h = std::min(42.f, clientHeight);
	inkui::place(this, (clientWidth - w) / 2, std::max(0.f, clientHeight - h - 24), w, h);
	draw(canvas);
	canvas->restore();
}

void Toast::draw_self(Canvas* canvas) {
	View::draw_self(canvas);
	if (!canvas || !canvas->data || message.empty()) return;

	auto r = getContentRect_baseViewRect();
	const char* icon = level == Level::Success ? "\uE73E" : level == Level::Warning ? "\uE7BA"
	                 : level == Level::Error ? "\uEA39" : "\uE946";
	inkui::label(canvas, r.x, r.centerY(), std::min(r.w, 18.f), icon, textColor, 16, true, "Segoe MDL2 Assets");
	inkui::label(canvas, r.x + 26, r.centerY(), r.w - 26, message, textColor);
}

void showToast(const std::string& message, int durationMs) {
	auto windows = App_use()->windows.load();
	if (windows->size()) showToast(windows->get(windows->size() - 1), message, durationMs);
}

void showToast(Window* win, const std::string& message, int durationMs, Toast::Level type) {
	if (!win || !win->data) return;
	if (message.empty()) return dismissToast(win);
	if (!win->toast) win->toast = gc::make<Toast>();
	win->toast->showMessage(message, durationMs, type);
}

void dismissToast(Window* win) {
	if (win && win->toast) win->toast->dismiss();
}
