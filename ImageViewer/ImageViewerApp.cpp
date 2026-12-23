#include "ImageViewerApp.h"

#include <Windows.h>
#include <string>
#include <vector>
#include <algorithm>
#include <filesystem>
#include <cmath>
#include <stdio.h>

#include "Core/App.h"
#include "Core/Window.h"
#include "Core/Canvas.h"
#include "Core/Node.h"
#include "Core/View.h"
#include "Core/Theme.h"
#include "Core/Vec2.h"
#include "Core/Mat2d.h"
#include "Core/MouseEvent.h"
#include "Core/Event.h"
#include "Core/Timer.h"
#include "Layout/LayoutLinear.h"
#include "Layout/LayoutAlign.h"
#include "View/Button.h"
#include "View/TextView.h"
#include "View/ImageView.h"
#include "View/ScrollArea.h"
#include "View/MenuNative.h"
#include "Dialog/FileDialog.h"

#include "ImageCanvasView.h"
#include "ThumbnailBar.h"
#include "MenuBar.h"
#include "ShellExt.h"

#include "Naga/Utf8Util.h"

namespace fs = std::filesystem;

static fs::path executable() {
	wchar_t path[32768];
	auto n = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
	return fs::path(std::wstring(path, n));
}

static std::string getIconPath(const std::string& name) {
	return Utf8Util::toutf8((executable().parent_path() / "icons" / name).wstring());
}

static void openConsole() {
	HWND con = GetConsoleWindow();
	if (con) {
		if (IsIconic(con)) ShowWindow(con, SW_RESTORE);
		SetForegroundWindow(con);
		return;
	}
	AllocConsole();
	FILE* f;
	freopen_s(&f, "CONOUT$", "w", stdout);
	freopen_s(&f, "CONOUT$", "w", stderr);
	freopen_s(&f, "CONIN$", "r", stdin);
	SetConsoleOutputCP(65001);
}

class TooltipCallback : public ViewCallback {
public:
	Ref<ImageViewerState> state{this};
	bool cbDrawSelf(View* div, Canvas* canvas) override;
};

ImageViewerState::ImageViewerState() : win(this, gc::make<Window>()), root(this, gc::make<LayoutAlign>()) {
	win->setRootView(root.get());
	win->setTitle("ImageViewer");
	win->setSize(1200, 800);
	win->moveToCenter();
}

void ImageViewerState::updateStatus() {
	if (!status) return;
	if (currentPath.empty()) {
		status->setText("");
	} else {
		auto name = Utf8Util::toutf8(fs::path(Utf8Util::toutf16(currentPath)).filename().wstring());
		auto percent = std::to_string(std::lround(currentZoom * 100)) + "%";
		status->setText(percent);
		win->setTitle((name + "   |   ImageViewer").c_str());
	}
	status->invalidLayout();
}

void ImageViewerState::showTooltip(const std::string& text, float x, float y) {
	tooltipText = text;
	tooltipX = x;
	tooltipY = y + 22;
	if (tooltipOverlay) {
		tooltipOverlay->setVisible(true);
	}
}

void ImageViewerState::hideTooltip() {
	tooltipText.clear();
	if (tooltipOverlay) {
		tooltipOverlay->setVisible(false);
	}
}

void ImageViewerState::render() {
	auto self = pinRef(this);
	hideTooltip();
	auto& t = *themeIns();
	t.scrollbar_barBg = 0x99ffffff;

	RINS(root.get()) {

		RN(ImageCanvasView) {
			canvasPtr = pinRef(&o);
			if (o.created) {
				o.onZoomChanged = CLOSURE([=](float z) {
					self->currentZoom = z;
					self->updateStatus();
				});
			}
			if (!currentPath.empty()) {
				o.setSrc(currentPath);
			}

			RN(LayoutAlignCell) {
				o.setCenter();
				o.sizeRatio.setScalar(1.0f);
			} REND;
		} REND;

		RN(LayoutLinear) {
			o.direction = "row";
			o.aic().jcc();
			o.height = 32;
			o.backgroundColor = 0xcc222222;

			RN(LayoutAlignCell) {
				o.setTopCenter();
				o.sizeRatio.x = 1.0f;
			} REND;

			RN(MenuBar) {
				RN(LayoutLinearCell) { o.grow = 1; } REND;

				if (o.created) {
					std::vector<MenuBar::MenuItem> items = {
						{ "文件", {
							{ "打开", [this]() { onOpenFile(); } },
							{ "退出", [this]() {
								if (win) win->close();
							} }
						}},
						{ "关于", {
							{ "软件版本", [this]() {
								MessageBoxW(nullptr, L"ImageViewer v1.0\n\n基于 ink GUI 框架", L"软件版本", MB_OK | MB_ICONINFORMATION);
							} },
							{ "关于我们", [this]() {
								MessageBoxW(nullptr, L"ImageViewer\n\n一个简洁高效的图片查看器\n使用 ink GUI 框架开发", L"关于我们", MB_OK | MB_ICONINFORMATION);
							} },
							{ "打开控制台", [this]() {
								openConsole();
							} }
						}}
					};
					o.actionOwner = pinRef(this);
					o.setMenus(items);
				}
			} REND;
			struct Tool { const char* icon; const char* title; void (ImageViewerState::*action)(); };
			static constexpr Tool tools[] = {
				{"open.png", "打开", &ImageViewerState::onOpenFile},
				{"zoom-in.png", "放大", &ImageViewerState::zoomIn},
				{"zoom-out.png", "缩小", &ImageViewerState::zoomOut},
				{"fit.png", "适应窗口", &ImageViewerState::fit},
				{"rotate.png", "旋转 90°", &ImageViewerState::rotate},
				{"register.png", "注册右键菜单", &ImageViewerState::registerMenu}
			};
			for (auto tool : tools) {
				RN(Button, tool.icon) {
					o.setSrc(getIconPath(tool.icon));
					o.setLabel("");
					o.setNormalBg(0x00000000);
					o.hoverBg = 0xff404040;
					o.padding.setAll(0);
					o.width = o.height = 32;
					o.onClick = CLOSURE([self, action = tool.action](MouseEvent*) {
						(self.get()->*action)();
					});
					o.cbOnEvent = CLOSURE([self, title = tool.title](Event* ev) {
						if (auto* me = dynamic_cast<MouseEnterEvent*>(ev))
							self->showTooltip(title, me->clientX, me->clientY);
						else if (dynamic_cast<MouseLeaveEvent*>(ev)) self->hideTooltip();
					});
				} REND;
			}
			RN(TextView) {
				status = pinRef(&o);
				o.width = 68;
				o.setColor(0xffcccccc);
				o.setFontSize(13);
				o.margin.setHor(8);
				updateStatus();
			} REND;
		} REND;

		RN(ThumbnailBar) {
			thumbPtr = pinRef(&o);
			if (o.created) {
				o.onSelect = CLOSURE([self](int index) { self->onThumbnailSelect(index); });
			}
			if (!currentDir.empty() && thumbPtr) {
				thumbPtr->setDirectory(currentDir);
				thumbPtr->setSelectedIndex(currentIndex);
			}

			RN(LayoutAlignCell) {
				o.setBottomCenter();
				o.sizeRatio.setX(1.0f);
			} REND;
		} REND;

		RN(View) {
			o.width = 0;
			o.height = 0;
			o.needClip = false;
			o.visible = false;
			tooltipOverlay = pinRef(&o);
			if (o.created) {
				auto tc = gc::make<TooltipCallback>();
				tc->state = pinRef(this);
				o.cb = tc;
			}
		} REND;
	} REND;
}

void ImageViewerState::zoomIn() { canvasPtr->zoomIn(); }
void ImageViewerState::zoomOut() { canvasPtr->zoomOut(); }
void ImageViewerState::fit() { canvasPtr->center(); }
void ImageViewerState::rotate() { canvasPtr->rotate90(); }

void ImageViewerState::registerMenu() {
	if (MessageBoxW((HWND)win->id, L"将“用 ImageViewer 打开”添加到当前用户的图片右键菜单？",
		L"ImageViewer", MB_YESNO | MB_ICONQUESTION) == IDYES) {
		shellExt::registerShellMenu(Utf8Util::toutf8(executable().wstring()));
	}
}

void ImageViewerState::openFile(const std::string& path) {
	if (path.empty()) return;
	std::error_code ec;
	auto file = fs::absolute(Utf8Util::toutf16(path), ec).lexically_normal();
	if (ec) return;
	currentPath = Utf8Util::toutf8(file.wstring());
	currentDir = Utf8Util::toutf8(file.parent_path().wstring());
	thumbPtr->setDirectory(currentDir);
	const auto& files = thumbPtr->imageFiles;
	currentIndex = -1;
	for (int i = 0; i < (int)files.size(); ++i) {
		if (!_wcsicmp(Utf8Util::toutf16(files[i]).c_str(), file.c_str())) {
			currentIndex = i;
			break;
		}
	}
	thumbPtr->setSelectedIndex(currentIndex);
	canvasPtr->setSrc(currentPath);
	updateStatus();
}

void ImageViewerState::onThumbnailSelect(int index) {
	if (index < 0 || index >= (int)thumbPtr->imageFiles.size()) return;
	currentPath = thumbPtr->imageFiles[index];
	currentIndex = index;
	thumbPtr->setSelectedIndex(index);
	canvasPtr->setSrc(currentPath);
	updateStatus();
}

void ImageViewerState::onOpenFile() {
	openFile(FileDialog_getFirstOpenFileName(currentDir.c_str(), "打开图片"));
}

void runImageViewer(const std::string& initialFile) {
	auto state = gc::make<ImageViewerState>();
	state->render();
	state->openFile(initialFile);
	state->win->show();
	App_use()->runEventLoop();
}

bool TooltipCallback::cbDrawSelf(View* div, Canvas* canvas) {
	if (!state || state->tooltipText.empty()) return true;

	canvas->save();
	canvas->translate(-div->frame.x, -div->frame.y);

	const char* text = state->tooltipText.c_str();
	float x = state->tooltipX;
	float y = state->tooltipY;

	canvas->fontSize(13);
	canvas->fontFace("sans");
	float bounds[4];
	canvas->textBounds(0, 0, text, nullptr, bounds);
	float textW = bounds[2] - bounds[0];

	float pad = 6.0f;
	float bgH = 22.0f;

	canvas->beginPath();
	canvas->roundRect(x, y, textW + pad * 2, bgH, 4.0f);
	canvas->fillColorByInt32(0xe6000000);
	canvas->fill();

	canvas->fillColorByInt32(0xffffffff);
	canvas->text(x + pad, y + 16, text);

	canvas->restore();
	return true;
}
