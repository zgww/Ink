#pragma once
#include "Control.h"

class ChoiceBar : public Control {
  protected:
    enum class Kind { Radio, Segments, Tabs, Path, Commands };
    Kind kind;
    ChoiceBar(Kind k);
    std::vector<std::string> items;
    int current = -1, hot = -1;
    virtual void activate(int i);
    bool key(int) override;
    void paint(Canvas*, float, float) override;
    void press(float, float, MouseEvent*) override;
    void move(float, float) override;

  public:
    void setItems(std::vector<std::string> labels);
    void select(int i);
    int selected() const { return current; }
    Ref<Closure<void(int)>> onChanged{this};
    Ref<Closure<void(int)>> onInvoked{this};
};
class RadioGroup : public ChoiceBar {
  public:
    RadioGroup() : ChoiceBar(Kind::Radio) {}
    const char* getClassName() const override { return "RadioGroup"; }
};
class SegmentedControl : public ChoiceBar {
  public:
    SegmentedControl() : ChoiceBar(Kind::Segments) {}
    const char* getClassName() const override { return "SegmentedControl"; }
};
class Breadcrumb : public ChoiceBar {
  public:
    Breadcrumb() : ChoiceBar(Kind::Path) {}
    const char* getClassName() const override { return "Breadcrumb"; }
};
class ToolBar : public ChoiceBar {
  public:
    ToolBar() : ChoiceBar(Kind::Commands) {}
    const char* getClassName() const override { return "ToolBar"; }
};
class TabView : public ChoiceBar {
    void layoutContent(Frame*) override;

  public:
    TabView() : ChoiceBar(Kind::Tabs) {
        height = 180;
        cursor = "unset";
    }
    void addPage(const std::string& title, View* page);
    void removePage(int index);
    const char* getClassName() const override { return "TabView"; }

  private:
    using ChoiceBar::setItems;
};
class Pagination : public Control {
    int count = 1, current = 1;
    void paint(Canvas*, float, float) override;
    void press(float, float, MouseEvent*) override;
    bool key(int) override;
    int slots(float w) const;
    int first(float w) const;

  public:
    Pagination() : Control(320, 38) { cursor = "pointer"; }
    void setPageCount(int n);
    void setPage(int page);
    int page() const { return current; }
    Ref<Closure<void(int)>> onChanged{this};
    const char* getClassName() const override { return "Pagination"; }
};
class SplitView : public Control {
    float split = .4f;
    void layoutContent(Frame*) override;
    void paint(Canvas*, float, float) override;
    void press(float, float, MouseEvent*) override;
    void dragged(float, float) override;
    bool key(int) override;

  public:
    SplitView() : Control(460, 180) { cursor = "ew-resize"; }
    void setRatio(float v);
    float ratio() const { return split; }
    bool vertical = false;
    Ref<Closure<void(float)>> onChanged{this};
    const char* getClassName() const override { return "SplitView"; }
};
class Expander : public Control {
    bool open = true;
    void layoutContent(Frame*) override;
    void paint(Canvas*, float, float) override;
    void press(float, float, MouseEvent*) override;
    bool key(int) override;

  public:
    Expander() : Control(380, 150) {}
    std::string title;
    void setExpanded(bool v);
    bool expanded() const { return open; }
    Ref<Closure<void(bool)>> onChanged{this};
    const char* getClassName() const override { return "Expander"; }
};
