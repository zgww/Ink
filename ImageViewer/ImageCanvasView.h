#pragma once

#include "Core/Predef.h"
#include "Core/View.h"
#include "Core/Image.h"

class ImageCanvasView : public View {
public:
	std::string src;
	float zoom = 1.0f;
	float rotation = 0.0f;
	float panX = 0.0f;
	float panY = 0.0f;

	Ref<Closure<void(float)>> onZoomChanged{this};
	Ref<Closure<void(float)>> onRotationChanged{this};

	ImageCanvasView();

	virtual const char* getClassName() const override { return "ImageCanvasView"; }

	bool hasImage() const { return bool(_img); }
	void setSrc(const std::string& path);
	void zoomIn();
	void zoomOut();
	void center();
	void rotate90();
	void setZoom(float z);
	void onEvent(Event* ev) override;
	void draw_self(Canvas* canvas) override;

private:
	Ref<Image> _img{this};
	bool loadFailed = false;
	bool needFit = false;
	bool isPanning = false;
	bool panMoved = false;
	float panStartX = 0, panStartY = 0;
	float panOffsetStartX = 0, panOffsetStartY = 0;

	void fitImage();
	void drawCheckerboard(Canvas* canvas);
	void showContextMenu(float clientX, float clientY);
	void fireZoomChanged();
	void fireRotationChanged();
};
