#pragma once
#include <windows.h>
#include <atomic>
#include <filesystem>
#include <future>

namespace tools {
class Recording {
    std::atomic_bool stopping{false};
    std::future<std::string> job;
public:
    std::filesystem::path path;
    void start(RECT region, const std::filesystem::path& output);
    void stop() { stopping = true; }
    bool active() const { return job.valid(); }
    bool ready() const { return active() && job.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }
    std::string finish() { stop(); return active() ? job.get() : std::string{}; }
    ~Recording() { stop(); if (active()) job.wait(); }
};
}
