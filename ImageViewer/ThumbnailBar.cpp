#include "Naga/Utf8Util.h"
#include "ThumbnailBar.h"

#include <string>
#include <vector>
#include <algorithm>
#include <filesystem>

#include "View/ImageView.h"
#include "View/HoverViewEffect.h"
#include "Core/Node.h"
#include "Core/Vec2.h"
#include "Core/MouseEvent.h"
#include "Core/Event.h"

ThumbnailBar::ThumbnailBar() {
	scrollDirection = "horizontal";
	backgroundColor = 0xcc222222;
	height = 68;

	initInnerReact();
}

void ThumbnailBar::setDirectory(const std::string& dir) {
	if (directory == dir) return;
	directory = dir;
	scanImages();
	react();
}

void ThumbnailBar::setSelectedIndex(int index) {
	if (selectedIndex == index) return;
	int old = selectedIndex;
	selectedIndex = index;
	updateHighlight(old);
	updateHighlight(index);
	invalidDraw();
}

void ThumbnailBar::scanImages() {
	imageFiles.clear();
	namespace fs = std::filesystem;
	std::error_code ec;

	static const std::vector<std::string> validExts = {
		".jpg", ".jpeg", ".png", ".bmp", ".gif",
		".webp", ".tga", ".tiff", ".tif", ".ico", ".psd"
	};

	std::vector<std::string> files;
	for (fs::directory_iterator it(Utf8Util::toutf16(directory), ec), end; !ec && it != end; it.increment(ec)) {
		const auto& entry = *it;
		if (!entry.is_regular_file(ec)) continue;
		auto ext = Utf8Util::toutf8(entry.path().extension().wstring());
		std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
		for (const auto& ve : validExts) {
			if (ext == ve) {
				files.push_back(Utf8Util::toutf8(entry.path().wstring()));
				break;
			}
		}
	}
	std::sort(files.begin(), files.end());
	imageFiles = std::move(files);
}

void ThumbnailBar::react() {
	startInnerReact();
	auto& o = *this;

	o.direction = "row";
	o.alignItems = "center";
	o.scrollDirection = "horizontal";

	o.placeKids(this->gocOutKids());
	firstThumbnail = o.gocIdx;

	for (int i = 0; i < (int)imageFiles.size(); i++) {
		RN(ImageView, i) {
			if (o.src != imageFiles[i]) {
				o.src = imageFiles[i];
				auto* canvas = Canvas::getInstance();
				o._img = canvas ? canvas->createImage(o.src.c_str(), 160) : nullptr;
			}
			o.setImageMode(ImageMode_HeightFix);
			o.height = 60;
			o.padding.setAll(4);
			o.margin.setAll(4);
			o.border.setAll(2, 0xffff0000);
			o.cursor = "pointer";
			RN(HoverViewEffect) {
				o.activeBackgroundColor = 0xffcc6600;
				o.backgroundColor = 0xff333333;
				o.hoverBackgroundColor = 0xffff5555;
				o.border.setAll(2, 0x00ff0000);
				o.hoverBorder.setAll(2, 0x66ffffff);
				o.activeBorder.setAll(2, 0xffffffff);
				o.isActive = i == selectedIndex;
				o.onClick = CLOSURE([self = pinRef(this), i](MouseEvent*) {
					int old = self->selectedIndex;
					self->selectedIndex = i;
					self->updateHighlight(old);
					self->updateHighlight(i);
					if (self->onSelect) self->onSelect->invoke(i);
					self->invalidDraw();
				});
			}REND;
		} REND;
	}
	_reactScrollBar();

	endInnerReact();
}

ImageView* ThumbnailBar::thumbnailAt(int index) {
	if (index < 0 || index >= (int)imageFiles.size()) return nullptr;
	return dynamic_cast<ImageView*>(getChildAsView(firstThumbnail + index));
}

void ThumbnailBar::updateHighlight(int index) {
	if (index < 0 || index >= (int)imageFiles.size()) return;
	auto child = thumbnailAt(index);
	if (child) {
		if (auto* effect = child->findChildByClass<HoverViewEffect>()) {
			effect->isActive = index == selectedIndex;
			effect->react();
		}
	}
}
