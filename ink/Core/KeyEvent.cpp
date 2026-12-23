#include "KeyEvent.h"
#include "Node.h"
#include "Window.h"
#include "Focus.h"
#include "App.h"
#include "../Naga/Utf8Util.h"

void TextEventBase::dispatch() {
	if (!window) return;
	Focus* focus = insFocus();
	Node* target = focus->getFocusNode();
	if (target) {
		target->emit(this);
	}
}

int TextEditingEvent::total_rune_length() const {
	return Utf8Util_length(text.c_str());
}

//结束输入法合成
void dispatchImeEndComposition(long long windowId) {
	dispatchImeComposition("", 0, 0, windowId);
}

//输入法合成事件
void dispatchImeComposition(
	const char* text,
	int start,
	int length,
	long long windowId
) {
	auto app = pinRef(App_use());
	auto win = pinRef(app->findWindowById(windowId));

	Ref<TextEditingEvent> e = gc::make<TextEditingEvent>();
	e->text = (text);
	e->start = start;
	e->length = length;
	e->window = win;

	dispatchEventToFocusNode(e.get(), win.get());
}

void dispatchTextInputEvent(const char* text, long long windowId) {
	auto app = pinRef(App_use());
	auto win = pinRef(app->findWindowById(windowId));

	Ref<TextInputEvent > e = gc::make<TextInputEvent>();
	e->text = (text);
	e->window = win;

	dispatchEventToFocusNode(e.get(), win.get());
}

void KeyEvent::dispatch() {
	if (!window) return;
	Focus* focus = insFocus();
	Node* target = focus->getFocusNode();
	if (target) {
		target->emit(this);
	}
	window->emit(this);
}

void dispatchWindowFocusEvent(WindowFocusEvent* event) {
	if (!event || !event->window) return;
	event->window->emit(event);
}

void dispatchEventToFocusNode(Event* evt, Window* window) {
	Focus* f = insFocus();
	//分发到焦点节点
	if (f->focusNode != nullptr) {
		f->focusNode->emit(evt);
	}
	//分发到window
	if (!evt->isStopPropagation && window != nullptr) {
		window->emit(evt);
	}
}
