#pragma once
#include <windows.h>
#include <condition_variable>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace cmd {
// The two synchronous ConPTY pipes must be serviced independently.
class Session final {
public:
    Session() = default;
    Session(const Session&) = delete;
    ~Session() { close(); }
    std::string start(int cols, int rows);
    bool send(std::string_view bytes);
    void resize(int cols, int rows);
    std::string take();
    bool exited(DWORD& code) const;
    std::string close();
private:
    HPCON console{};
    HANDLE input{}, output{}, process{};
    std::thread reader, writer;
    std::mutex mutex;
    std::condition_variable wake;
    std::string incoming, outgoing;
    COORD requested{};
    bool stopping = true;
    void readLoop();
    void writeLoop();
};
}
