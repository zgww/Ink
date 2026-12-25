#include "Button.h"
#include "TextView.h"
#include "ImageView.h"
#include <format>
#include "Core/MouseEvent.h"

Button::Button() {

	cursor = "pointer";
	direction = "row";
	justifyContent = "center";
	alignItems = "center";
	padding.setAxis(6, 12);
	radius.setAll(6);
	backgroundColor = normalBg;

	this->initInnerReact();
}

void Button::setLabel(const std::string& l) {
	if (label != l) {
		label = l;
	}
}

void Button::setSrc(const std::string& s) {
	if (src != s) {
		src = s;
	}

}

void Button::setIcon(Image* image) {
	icon = pinRef(image);
}

void Button::setFontSize(float s) {
	if (fontSize != s) {
		fontSize = s;
	}
}

void Button::setLabelColor(int c) {
	if (labelColor != c) {
		labelColor = c;
	}
}

void Button::setNormalBg(int c) {
	normalBg = c;
	if (!hover) {
		backgroundColor = normalBg;
		invalidDraw();
	}
}

void Button::onEvent(Event* ev) {
	LayoutLinear::onEvent(ev);
	if (ev->isStopPropagation) return;

	if (auto me = dynamic_cast<MouseEnterEvent*>(ev)){
		this->backgroundColor = this->hoverBg;
		//this->labelColor = 0xff0000ff;
		this->react();
		this->invalidDraw();
	}
	if (auto me = dynamic_cast<MouseLeaveEvent*>(ev)) {
		this->backgroundColor = this->normalBg;
		//this->labelColor = 0xffffffff;
		this->react();
		this->invalidDraw();
	}
	if (auto me = dynamic_cast<MouseEvent*>(ev)){
		if (me->isClickInBubble()) {
			//if (self.clickListener){
				//self.clickListener.onEvent(me);
			//}
			if (this->onClick) {
				this->onClick->invoke(me);
			}
		}
	}
	if (auto me = dynamic_cast<ViewEvent*>(ev)) {
			// printf("Button.onEvent: %s isCapture:%d\n", Object_getClassName(ev), ve.isCapture)
	}
}

void Button::react()
{
	startInnerReact();

	auto& o = *this;

	this->backgroundColor = isActive
		? this->activeBg
		: this->hover ? this->hoverBg: this->normalBg;

	if (icon || !src.empty()) {
		RN(ImageView, icon ? "icon" : "src") {
			if (icon) {
				o._img = icon;
				o.width = o.height = float(iconSize);
			} else {
				o.setSrc(src);
			}
			o.margin.right = label.empty() ? 0.f : 6.f;
		}REND;
	}

	if (label != "") {
		RN(TextView, LINE_KEY) {
			o.setText(label);
			//o.backgroundColor = 0xff0000ff;
			o.color = labelColor;
			o.setFontSize(fontSize);
		}REND;
	}

	endInnerReact();
}
