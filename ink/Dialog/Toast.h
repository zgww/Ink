#pragma once

#include "../Core/Predef.h"
#include "../Core/View.h"
#include "../Core/Timer.h"
#include "../Core/Canvas.h"
#include "../View/TextView.h"
#include <string>

class Toast : public View {
public:
	enum class Level { Info, Success, Warning, Error };
	Level level = Level::Info;
	std::string message;
	int bgColor = 0xcc333333;
	int textColor = 0xffffffff;
	int duration = 2000;
	Ref<Timer> dismissTimer{this};

	Toast();
	void showMessage(const std::string& msg, int durationMs = 2000, Level type = Level::Info);
	void dismiss();
	void drawOverlay(Canvas* canvas, float clientWidth, float clientHeight);
	void draw_self(Canvas* canvas) override;

	virtual const char* getClassName() const override { return "Toast"; }
};

void showToast(const std::string& message, int durationMs = 2000);
void showToast(Window* owner, const std::string& message, int durationMs = 2000,
               Toast::Level type = Toast::Level::Info);
void dismissToast(Window* owner);
