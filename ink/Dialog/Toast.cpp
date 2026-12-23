#include "Toast.h"
#include "../Core/Window.h"
#include "../Core/App.h"

Toast::Toast() {
	backgroundColor = bgColor;
	radius.setAll(8);
	padding.setAxis(10, 16);
	visible = false;
}

void Toast::showMessage(const std::string& msg, int durationMs) {
	message = msg;
	if (dismissTimer) dismissTimer->cancel();
	duration = durationMs;
	visible = true;
	invalidLayout();

	dismissTimer = mkTimerTimeout(CLOSURE([self = pinRef(this)] {
		self->visible = false;
		self->invalidLayout();
	}), duration);
}

void Toast::draw_self(Canvas* canvas) {
	View::draw_self(canvas);
	if (!canvas || !canvas->data || message.empty()) return;

	Vec2 size = getSizeWithoutMargin();
	float w = size.x;
	float h = size.y;

	canvas->fontSize(14);
	canvas->fontFace("sans");
	canvas->fillColorByInt32(textColor);
	canvas->textAlign(CANVAS_ALIGN_LEFT | CANVAS_ALIGN_MIDDLE);
	canvas->text(padding.left + border.l.w, h / 2.0f + padding.top + border.t.w - padding.top, message.c_str());
}

void showToast(const std::string& message, int durationMs) {
	auto windows = App_use()->windows.load();
	auto win = windows->at(windows->size() - 1);
	if (!win) return;
	if (!win->toast) win->toast = gc::make<Toast>();
	win->toast->showMessage(message, durationMs);
}
