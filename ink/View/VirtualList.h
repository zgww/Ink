#pragma once
#include "Control.h"

// A fixed-height, single-selection viewport. Only visible rows request data.
class VirtualList : public Control {
    int hot = -1;
    void paint(Canvas*, float, float) override;
    void move(float, float) override;
    void dragged(float, float) override;

  protected:
    static constexpr int rowHeight = 32;
    int count = 0, first = 0, current = -1, header = 0;
    void resetRows(int n);
    int capacity();
    void clampScroll();
    void press(float, float, MouseEvent*) override;
    bool wheel(float) override;
    bool key(int) override;
    virtual void drawRow(Canvas*, int index, float y, float width);
    virtual void drawHeader(Canvas*, float width) {}
    virtual void clickHeader(float) {}
    virtual void clickRow(int, float) {}

  public:
    VirtualList() : Control(400, 224) {}
    void setSource(int n, Ref<Closure<std::string(int)>> provider);
    void select(int row);
    int selected() const { return current; }
    int rowCount() const { return count; }
    int firstVisible() const { return first; }
    Ref<Closure<std::string(int)>> rowText{this};
    Ref<Closure<void(int)>> onChanged{this};
    Ref<Closure<void(int)>> onInvoked{this};
    const char* getClassName() const override { return "VirtualList"; }
};
