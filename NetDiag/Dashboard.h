#pragma once
#include "Diagnostics.h"
#include "Core/View.h"
#include "Core/Timer.h"
#include "View/EditText.h"
#include "View/Button.h"
#include <future>

namespace diag {
class Dashboard final : public View {
    Ref<EditText> host{this}, port{this};
    Ref<Button> start{this}, copy{this}, refresh{this}, choose{this};
    Ref<Timer> timer{this};
    std::future<std::vector<Adapter>> pending;
    std::vector<Adapter> cards;
    size_t selected = 0;
    int offset = 0;
    Job job;
    Result result;
    const Adapter* adapter() const;
    void reload();
    void selectAdapter();
    void toggle();
    void tick();
    void copyReport();
    void drawLocal(Canvas* c);
    void drawResults(Canvas* c);
public:
    void setup();
    void key(Event* e);
    void shutdown();
    void layoutContent(Frame* ctx) override;
    void draw_self(Canvas* c) override;
    void onEvent(Event* e) override;
};
}
