#pragma once
#include "SlidingControl.h"

class Drawer : public SlidingControl {
  public:
    Drawer();
    enum class Side { Left, Right };
    std::string title = "侧边栏";
    float panelWidth = 240;
    void setContent(View* view);
    void setPanel(View* view);
    void setSide(Side side);
    Side side() const { return edgeSide; }
    void setOpen(bool value);
    bool isOpen() const { return opened; }
    void toggle() { setOpen(!opened); }
    Ref<Closure<void(bool)>> onChanged{this};
    const char* getClassName() const override { return "Drawer"; }

  private:
    Ref<View> content{this}, panel{this};
    Ref<Window> keyWindow{this};
    Side edgeSide = Side::Left;
    bool opened = false, moved = false;
    float downX = 0, initial = 0;
    void replace(Ref<View>& slot, View* view);
    float panelSize(float w) const;
    float panelX(float w) const;
    void layoutContent(Frame*) override;
    void paint(Canvas*, float, float) override;
    void draw_children(Canvas*) override;
    ViewBase* hitTestChildren(float, float) override;
    void press(float, float, MouseEvent*) override;
    void dragged(float, float) override;
    void dragEnded() override;
    bool key(int) override;
    void onListenerEvent(Event*) override;
    void onMounted() override;
    void onUnmounting() override;
};
