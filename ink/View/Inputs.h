#pragma once
#include "Control.h"
#include "EditText.h"
#include <chrono>

class SearchBox : public EditText {
  public:
    SearchBox();
    Ref<Closure<void(std::string)>> onSearch{this};
    void clear();
    void draw_self(Canvas*) override;
    void onEvent(Event*) override;
    const char* getClassName() const override { return "SearchBox"; }
};

class NumberBox : public Control {
    int low = 0, high = 100, step = 1, current = 0;
    Ref<EditText> field{this};
    void bump(int direction);
    void paint(Canvas*, float, float) override;
    void press(float, float, MouseEvent*) override;
    bool key(int) override;
    void layoutContent(Frame*) override;

  public:
    NumberBox();
    void setRange(int minimum, int maximum, int increment = 1);
    void setValue(int n);
    int value() const { return current; }
    bool commit();
    Ref<Closure<void(int)>> onChanged{this};
    const char* getClassName() const override { return "NumberBox"; }
};

class RangeSlider : public Control {
    float lo = .2f, hi = .75f;
    bool right = false;
    void paint(Canvas*, float, float) override;
    void press(float, float, MouseEvent*) override;
    void dragged(float, float) override;
    bool key(int) override;

  public:
    RangeSlider() : Control(320, 38) { cursor = "pointer"; }
    void setRange(float lower, float upper);
    float lower() const { return lo; }
    float upper() const { return hi; }
    Ref<Closure<void(float, float)>> onChanged{this};
    const char* getClassName() const override { return "RangeSlider"; }
};

class DatePicker : public Control {
    using Date = std::chrono::year_month_day;
    Date selected;
    std::chrono::year_month month;
    void paint(Canvas*, float, float) override;
    void press(float, float, MouseEvent*) override;
    bool key(int) override;
    bool wheel(float) override;
    int offset() const;

  public:
    DatePicker();
    bool setDate(Date);
    Date date() const { return selected; }
    void browse(int months);
    Ref<Closure<void(Date)>> onChanged{this};
    const char* getClassName() const override { return "DatePicker"; }
};

class TimePicker : public Control {
    int total = 0, part = 0;
    void paint(Canvas*, float, float) override;
    void press(float, float, MouseEvent*) override;
    bool key(int) override;
    bool wheel(float) override;

  public:
    TimePicker() : Control(200, 100) {}
    int minutes() const { return total; }
    bool setTime(int hour, int minute);
    Ref<Closure<void(int)>> onChanged{this};
    const char* getClassName() const override { return "TimePicker"; }
};
