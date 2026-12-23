#include "ListItemHoverEffect.h"

void ListItemHoverEffect::onMounted() {
	// 先由父类绑定 cbOnHoverChanged 与基础点击派发（onClick/onHostEvent）
	HoverViewEffect::onMounted();

	Node* p = parent.get();
	View* v = dynamic_cast<View*>(p);
	if (!v) return;

	// 在父类点击派发之外再包一层：左键点击即把本项置为 active(选中)，并触发兄弟互斥
	auto self = pinRef(this);
	auto prevEvent = v->cbOnEvent.load();
	v->cbOnEvent = CLOSURE([=](Event* e) {
		if (self->selectOnClick) {
			MouseEvent* me = dynamic_cast<MouseEvent*>(e);
			if (me && me->isClickInBubble() && me->button == 0) {
				self->clearSiblingsActive();
				self->isActive = true;
				self->applyEffect();
			}
		}
		if (prevEvent) prevEvent->invoke(e);
	});
}

void ListItemHoverEffect::clearSiblingsActive() {
	Node* selfNode = parent.get();
	View* selfView = dynamic_cast<View*>(selfNode);
	if (!selfView) return;
	Node* container = selfView->parent.get();
	if (!container) return;

	for (int i = 0; i < container->getChildrenCount(); i++) {
		Node* sibling = container->getChild(i);
		if (!sibling || sibling == selfView) continue;
		for (int j = 0; j < sibling->getChildrenCount(); j++) {
			Node* kid = sibling->getChild(j);
			auto* other = dynamic_cast<ListItemHoverEffect*>(kid);
			if (other && other != this && other->isActive) {
				other->isActive = false;
				// 直接走基类复位，避免虚调用再次进入互斥逻辑
				other->HoverViewEffect::applyEffect();
			}
		}
	}
}

void ListItemHoverEffect::applyEffect() {
	Node* selfNode = parent.get();
	View* selfView = dynamic_cast<View*>(selfNode);
	if (exclusive && selfView && (isActive || selfView->hover)) {
	}
	HoverViewEffect::applyEffect();
}
