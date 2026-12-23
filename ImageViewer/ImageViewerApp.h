#pragma once

#include <string>

#include "Core/Predef.h"
#include "Core/Timer.h"
#include "Core/Window.h"
#include "Layout/LayoutAlign.h"

class ImageCanvasView;
class ThumbnailBar;
class View;

class ImageViewerState : public GuiObject {
public:
	Ref<Window> win{this};
	Ref<LayoutAlign> root{this};

	std::string currentPath;
	std::string currentDir;
	int currentIndex = -1;
	float currentZoom = 1.0f;

	Ref<ImageCanvasView> canvasPtr{this};
	Ref<ThumbnailBar> thumbPtr{this};

	std::string tooltipText;
	float tooltipX = 0;
	float tooltipY = 0;
	Ref<View> tooltipOverlay{this};
	Ref<class TextView> status{this};
	void updateStatus();

	ImageViewerState();

	void showTooltip(const std::string& text, float x, float y);
	void hideTooltip();
	void render();
	void openFile(const std::string& path);
	void onThumbnailSelect(int index);
	void onOpenFile();
	void zoomIn();
	void zoomOut();
	void fit();
	void rotate();
	void registerMenu();
};

void runImageViewer(const std::string& initialFile);
