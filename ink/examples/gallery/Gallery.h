#pragma once
#include "View/Controls.h"
#include "Core/Window.h"

namespace gallery {
struct Entry {
    std::string name, group, title, hint, code;
    Ref<View> (*create)();
};
const std::vector<Entry>& catalog();

class Gallery : public View {
    Ref<SearchBox> search{this};
    Ref<VirtualList> menu{this};
    Ref<CodeEditor> source{this};
    Ref<View> sample{this};
    Ref<View> adjust{this};
    Ref<SegmentedControl> groups{this};
    Ref<Button> reset{this}, copy{this}, clear{this};
    std::vector<int> matches;
    std::vector<std::string> events;
    int index = -1, serial = 0;
    float side = 270, left = 0, body = 0, divider = 0, logWidth = 0;
    void filter();
    void wire();
    void record(std::string message);
    void layoutContent(Frame*) override;
    void draw_self(Canvas*) override;
    void onEvent(Event*) override;

  protected:
    virtual bool copyCode(const std::string& code);

  public:
    Gallery();
    void open(int i);
    void focusSearch();
    void step(int delta);
    int selected() const { return index; }
    int resultCount() const { return int(matches.size()); }
    int eventCount() const { return int(events.size()); }
    View* preview() const { return sample.get(); }
    const char* getClassName() const override { return "Gallery"; }
};
Ref<Window> createWindow(Gallery* gallery);
} // namespace gallery
