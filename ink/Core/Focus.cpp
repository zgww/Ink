#include "Focus.h"
#include "Node.h"

void Focus::focus(Node* node) {
	if (node == focusNode) return;
	if (focusNode != nullptr) {
		Ref<FocusEvent> ev{gc::make<FocusEvent>()};
		ev->init(focusNode.get(), false);
		focusNode->emit(ev.get());
	}
	focusNode = pinRef(node);
	if (focusNode != nullptr) {
		Ref<FocusEvent> ev{gc::make<FocusEvent>()};
		ev->init(focusNode.get(), true);
		focusNode->emit(ev.get());
	}
}

void Focus::blurNode(Node* n) {
	if (focusNode == n) {
		blur();
	}
}

void Focus::blur() {
	if (focusNode != nullptr) {
		Ref<FocusEvent> ev{gc::make<FocusEvent>()};
		ev->init(focusNode.get(), false);
		focusNode->emit(ev.get());
		focusNode = nullptr;
	}
}

Focus* insFocus() {
	static Ref<Focus> g_focus;
	if (!g_focus) {
		g_focus = gc::make<Focus>();
	}
	return g_focus.get();
}
