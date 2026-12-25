#pragma once
#include <functional>
#include <memory>
#include <string>

namespace collector {
class Browser {
    struct State;
    std::shared_ptr<State> state;
public:
    struct Events {
        std::function<void()> ready;
        std::function<bool(const std::string&)> starting;
        std::function<void(const std::string&)> loaded, picked, error;
    };
    void init(void* hwnd, Events events);
    void bounds(int x, int y, int w, int h);
    void navigate(const std::string& address);
    void run(const std::string& config, std::function<void(std::string)> done);
    void eval(const std::wstring& code, std::function<void(std::string)> done);
    void stop();
    void close();
};
}
