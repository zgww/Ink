#pragma once
#include "Control.h"
#include "MenuNative.h"

// Wrap one child to handle right-clicks, or call showAt on an arbitrary view.
class ContextMenu : public Control {
  public:
    struct Item {
        int id = 0;
        std::string label;
        std::vector<Item> children;
        bool enabled = true, checked = false;
    };
    ContextMenu() : Control(340, 104) {}
    std::string caption = "右键打开菜单";
    void setItems(std::vector<Item> entries) { items = std::move(entries); }
    void showAt(View* owner, float localX, float localY);
    Ref<Closure<void(int)>> onCommand{this};
    Ref<Closure<void()>> onDismissed{this};
    const char* getClassName() const override { return "ContextMenu"; }

  protected:
    virtual void track(MenuNative* menu, int x, int y);

  private:
    std::vector<Item> items;
    Ref<Window> keyWindow{this};
    bool tracking = false;
    void onMounted() override;
    void onUnmounting() override;
    void onListenerEvent(Event*) override;
    void populate(MenuNativeItem*, const std::vector<Item>&);
    void layoutContent(Frame*) override;
    void paint(Canvas*, float, float) override;
    void onEvent(Event*) override;
};
