#include "ImageManager.h"

Ref<Image> ImageManager::get(Canvas* canvas, const std::string& path) {
	if (auto cached = cache.get(path)) return cached;
	Ref<Image> img = canvas->createImage(path.c_str());
	if (img) {
		cache.set(path, img);
	}
	return img;
}

void ImageManager::clear() {
	cache.clear();
}

ImageManager* insImageManager() {
	static Ref<ImageManager> ins{gc::make<ImageManager>()};
	return ins.get();
}
