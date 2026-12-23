#include "MenuBar.h"

#include <string>
#include <vector>
#include <functional>

#include "Core/View.h"
#include "Core/Node.h"
#include "Core/Rect.h"
#include "Core/MouseEvent.h"
#include "Core/Event.h"
#include "Core/App.h"
#include "Core/Window.h"
#include "Core/Timer.h"
#include "View/TextView.h"
#include "View/MenuNative.h"
#include "View/HoverViewEffect.h"

MenuBar::MenuBar() {
	height = 28;
	direction = "row";
	alignItems = "center";
	padding.setHor(4);

	initInnerReact();
}

void MenuBar::setMenus(const std::vector<MenuItem>& m) {
	menus = m;
}

void MenuBar::react() {
	auto self = pinRef(this);
	auto& o = startInnerReact();

	for (int i = 0; i < (int)menus.size(); i++) {
		RN(TextView, i) {
			o.setText(menus[i].label);
			o.setColor(0xffe0e0e0);
			o.setFontSize(13);
			o.padding.setAxis(4, 10);
			o.cursor = "pointer";

			RN(HoverViewEffect) {
				o.backgroundColor = 0x00ffffff;
				o.hoverBackgroundColor = 0xff3a3a3a;
				o.activeBackgroundColor = 0xff3a6dcf;
				o.onClick = CLOSURE([=](MouseEvent*) {
					if (self->popup != nullptr && self->curIndex == i) {
						self->closePopup();
					} else {
						self->showPopup(i);
					}
				});
				o.cbOnHoverChanged = CLOSURE([=](ViewBase* v) {
					if (v->hover && self->popup != nullptr && self->curIndex != i) {
						self->closePopup();
						mkTimerTimeout(CLOSURE([=] {
							if (self->mounted) self->showPopup(i);
						}), 100);
					}
				});
			} REND;
		} REND;
	}

	this->placeOutKids();

	endInnerReact();
}

void MenuBar::showPopup(int index) {
	if (index < 0 || index >= (int)menus.size()) return;

	curIndex = index;
	invalidReact();

	auto item = mkMenuNativeItem(nullptr, "", nullptr);
	auto self = pinRef(this);
	for (auto& action : menus[index].actions) {
		std::string label = action.first;
		mkMenuNativeItem(item.get(), label,
			CLOSURE([self, fn = action.second](MenuNativeItem*) {
				self->closePopup();
				fn();
			}));
	}

	auto tmpPopup = MenuNative::mk(item.get());

	tmpPopup->cbOnDismiss = CLOSURE([self] { self->closePopup(); });

	popup = tmpPopup;
	if (auto* win = getWindow()) tmpPopup->windowId = win->id;

	auto btn = dynamic_cast<ViewBase*>(getChildAsView(index));
	if (btn) {
		Rect r = btn->get_abs_rect();
		tmpPopup->showAt((int)r.x, (int)r.bottom());
	}
}

void MenuBar::closePopup() {
	curIndex = -1;
	if (popup) {
		popup->destroy();
		popup = nullptr;
	}
	invalidReact();
}
