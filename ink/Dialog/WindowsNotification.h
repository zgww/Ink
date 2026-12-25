#pragma once
#include "../Core/Timer.h"

struct _NOTIFYICONDATAW;

// A window owns its current notification until dismissal, replacement or teardown.
class WindowsNotification : public GuiObject {
  public:
    enum class Level { Info, Warning, Error };
    enum class Event { Shown, Clicked, Dismissed, TimedOut };
    Ref<Closure<void(Event)>> onEvent{this};

    // True means the shell accepted the request. Windows controls banner visibility.
    bool show(Window* owner, const std::string& title, const std::string& message,
              Level level = Level::Info, bool silent = false);
    void dismiss();
    bool active() const { return owner != nullptr; }
    void handleMessage(unsigned id, unsigned event);

  protected:
    virtual bool notifyShell(unsigned command, _NOTIFYICONDATAW& data);

  private:
    Ref<Window> owner{this};
    Ref<Timer> cleanup{this};
    unsigned iconId = 0;
};

bool showNotification(Window* owner, const std::string& title, const std::string& message,
                      WindowsNotification::Level level = WindowsNotification::Level::Info, bool silent = false);
