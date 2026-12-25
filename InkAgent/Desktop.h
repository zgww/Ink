#pragma once
#include "Agent.h"
#include "Core/Window.h"
#include "View/Controls.h"
#include <thread>
#include <optional>
#include <mutex>

namespace agent {
class Desktop : public View {
  public:
    Desktop(Config config, std::filesystem::path file, Transport transport = post);
    void send();
    void cancel();
    void newChat();
    void settings();
    void open(int index);
    bool busy() const { return bool(job); }
    const vector<Chat>& history() const { return chats; }
    Ref<TextArea> input{this}, transcript{this};
    void onUnmounting() override;
    void onEvent(Event*) override;
    void layoutContent(Frame*) override;
    void draw_self(Canvas*) override;
    const char* getClassName() const override { return "InkAgent"; }
  private:
    struct Job;
    std::shared_ptr<Job> job;
    std::jthread worker;
    Ref<Timer> timer{this};
    Config config;
    std::filesystem::path file;
    Transport transport;
    vector<Chat> chats;
    vector<int> rows;
    int current = -1;
    string status, pending, error, preview;
    bool readOnly = false, unsaved = false;
    Ref<VirtualList> menu{this};
    Ref<Button> create{this}, setup{this}, remove{this}, copy{this}, submit{this};
    Ref<Button> examples[3]{Ref<Button>{this}, Ref<Button>{this}, Ref<Button>{this}};
    Ref<Button> button(string title, Ref<Closure<void(MouseEvent*)>> action, bool primary = false);
    void poll();
    void refresh();
    void updateList();
    void persist();
    void erase();
};
Ref<Window> createWindow(Desktop*);
} // namespace agent
