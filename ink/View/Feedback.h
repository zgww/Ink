#pragma once
#include "Control.h"

class ProgressRing : public Control {
    float progress = 0;
    void paint(Canvas*, float, float) override;

  public:
    ProgressRing() : Control(112, 112) { focusable = false; }
    void setValue(float v);
    float value() const { return progress; }
    const char* getClassName() const override { return "ProgressRing"; }
};
class Badge : public Control {
    void paint(Canvas*, float, float) override;

  public:
    Badge() : Control(90, 28) { focusable = false; }
    std::string caption;
    void setCaption(std::string s) {
        caption = std::move(s);
        invalidDraw();
    }
    const char* getClassName() const override { return "Badge"; }
};
class InfoBar : public Control {
    void paint(Canvas*, float, float) override;
    void press(float, float, MouseEvent*) override;
    bool key(int) override;

  public:
    InfoBar() : Control(440, 50) {}
    enum class Level { Info, Success, Warning, Error };
    Level level = Level::Info;
    std::string message;
    void show(std::string s, Level severity = Level::Info);
    void dismiss();
    Ref<Closure<void()>> onDismissed{this};
    const char* getClassName() const override { return "InfoBar"; }
};
class StatusBar : public Control {
    void paint(Canvas*, float, float) override;

  public:
    StatusBar() : Control(550, 34) {
        focusable = false;
        backgroundColor = inkui::text;
    }
    std::string message, detail;
    void setStatus(std::string left, std::string right = {});
    const char* getClassName() const override { return "StatusBar"; }
};
class ChartView : public Control {
    std::vector<double> values;
    int current = -1;
    void paint(Canvas*, float, float) override;
    void press(float, float, MouseEvent*) override;
    bool key(int) override;

  public:
    ChartView() : Control(460, 195) { cursor = "pointer"; }
    bool lineChart = false;
    bool setValues(std::vector<double> data);
    void select(int i);
    int selected() const { return current; }
    Ref<Closure<void(int, double)>> onChanged{this};
    const char* getClassName() const override { return "ChartView"; }
};
