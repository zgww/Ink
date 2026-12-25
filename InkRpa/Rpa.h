#pragma once
#include "Workflow.h"
#include "Core/Window.h"
#include "Core/Timer.h"
#include "Layout/LayoutLinear.h"

namespace rpa {
class Editor final : public LayoutLinear {
public:
    Workflow flow;
    Runner runner;
    int selected = -1;
    bool dirty = false;
    std::filesystem::path path;
    Ref<Timer> timer{this};
    Editor();
    void react() override;
    void command(const std::string& id);
    bool confirmClose();
    void tick();
    void cleanup();
private:
    uint64_t pickingUntil = 0;
    bool reveal = false, hotkey = false;
    void select(int index);
    void changed();
    void status(std::string message);
    bool save(bool saveAs);
    void start(bool simulate);
    void button(LayoutLinear& o, const std::string& id, const std::string& label, float width = 0, bool enabled = true);
    void field(LayoutLinear& o, const char* key, const char* label, std::string Step::*member);
    void palette(LayoutLinear& o);
    void sequence(LayoutLinear& o);
    void inspector(LayoutLinear& o);
};
}
Ref<Window> createRpaWindow();
