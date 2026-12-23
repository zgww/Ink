#pragma once

#include "Predef.h"
#include "Event.h"
#include "Node.h"

class FocusEvent : public Event {
public:
	bool isFocus = false;
	bool isBlur = false;
	Ref<Node> source{this};

	void init(Node* src, bool b) {
		source = pinRef(src);
		isFocus = b;
		isBlur = !b;
	}
};

class Focus : public GuiObject {
public:
	Ref<Node> focusNode{this};

	void focus(Node* node);
	void blurNode(Node* n);
	void blur();
	Node* getFocusNode() { return focusNode.get(); }
	bool isFocus(Node* node) { return focusNode == node; }
	bool hasFocus() { return focusNode != nullptr; }
};

Focus* insFocus();
