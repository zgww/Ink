#pragma once
#include "Control.h"

// Pages stay mounted while hidden. Omit pages for a standalone navigation menu.
class NavigationPane : public Control {
  public:
    NavigationPane();
    std::string title = "导航";
    std::string iconFont = "sans";
    float paneWidth = 164;
    void addItem(std::string label, std::string icon = {}, std::string group = {}, View* page = nullptr);
    void clear();
    void select(int index);
    int selected() const { return current; }
    void setCollapsed(bool value);
    bool collapsed() const { return compact; }
    Ref<Closure<void(int)>> onChanged{this};
    Ref<Closure<void(bool)>> onCollapsed{this};
    const char* getClassName() const override { return "NavigationPane"; }

  private:
    struct Item {
        std::string label, icon, group;
        int page;
        float top = 0;
    };
    std::vector<Item> items;
    int current = -1, hot = -1;
    bool compact = false, reveal = true;
    float scroll = 0, extent = 0;
    float menuWidth(float w);
    void layoutContent(Frame*) override;
    void paint(Canvas*, float, float) override;
    void press(float, float, MouseEvent*) override;
    void move(float, float) override;
    bool wheel(float) override;
    bool key(int) override;
    void onEvent(Event*) override;
};
