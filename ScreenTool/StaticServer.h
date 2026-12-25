#pragma once
#include <filesystem>
#include <memory>
#include <string>

namespace tools {
int parsePort(const std::string& text);
std::string serverAddress();
class StaticServer {
    struct Listener;
    std::unique_ptr<Listener> listener;
public:
    StaticServer();
    ~StaticServer();
    std::string start(const std::filesystem::path& directory, int port);
    bool running() const;
};
}
