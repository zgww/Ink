#pragma once
#include "Browser.h"
#include "Task.h"
#include "Core/Timer.h"
#include "Core/Window.h"
#include "Layout/LayoutLinear.h"
#include <set>

namespace collector {
class Workspace final : public LayoutLinear {
public:
    Browser browser;
    Task task;
    Table rows;
    std::string address = exampleUrl, current, message = "正在启动浏览器…", picking;
    bool ready = false, loading = false, running = false, pending = false;
    int pages = 0, offset = 0;
    Workspace();
    void init(Window* window);
    void cleanup();
    void react() override;
    void draw(Canvas* canvas) override;
    void command(const std::string& id);
    bool confirmClose();
private:
    Ref<View> viewport{this};
    Ref<Timer> timer{this};
    std::set<std::string> visited;
    std::string expected, afterLoad;
    uint64_t epoch = 0;
    bool dirty = false, failed = false;
    std::filesystem::path taskFile;
    void status(std::string text, bool error = false);
    void resetData();
    void edit();
    void finish(std::string text, bool error = false);
    void go(const std::string& url, const std::string& then);
    bool starting(const std::string& url);
    void loaded(const std::string& url);
    void schedule(int ms, std::function<void()> action);
    void request(std::string mode);
    void result(const std::string& mode,const std::string& json);
    void consume(Page page);
    bool save(bool as);
    void button(LayoutLinear& o, std::string id, std::string text, int width, bool enabled=true, int style=0);
    void input(LayoutLinear& o, std::string id, const std::string& value, const std::string& hint);
    void rules(LayoutLinear& o);
    void table(LayoutLinear& o);
};
Ref<Window> createWindow();
}
