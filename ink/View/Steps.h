#pragma once
#include "Control.h"

class Steps : public Control {
  public:
    struct Item {
        std::string title, description;
    };
    enum class Status { Waiting, Active, Complete, Error };
    Steps();
    void setItems(std::vector<Item> items);
    void select(int index);
    int selected() const { return current; }
    int count() const { return int(items.size()); }
    void next();
    void previous();
    void setStatus(Status status);
    Status statusAt(int index) const;
    void setVertical(bool value);
    bool vertical() const { return column; }
    Ref<Closure<void(int)>> onChanged{this};
    const char* getClassName() const override { return "Steps"; }

  private:
    std::vector<Item> items;
    Status status = Status::Active;
    int current = -1, hot = -1;
    bool column = false;
    void paint(Canvas*, float, float) override;
    void press(float, float, MouseEvent*) override;
    void move(float, float) override;
    bool key(int) override;
};
