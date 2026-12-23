#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace media {
struct Picture {
    int width, height;
    double aspect, pts;
    std::vector<unsigned char> bgra;
};

enum class Phase { empty, opening, playing, paused, ended, failed };
struct Status {
    Phase phase = Phase::empty;
    double position = 0, duration = 0;
    bool video = false, audio = false, output = false;
    std::string error;
    std::shared_ptr<const Picture> picture;
};

class Player {
public:
    ~Player();
    void open(std::string path);
    void close();
    void toggle();
    void seek(double seconds);
    void volume(float gain);
    Status status() const;
private:
    void run(const std::string& path);
    mutable std::mutex mutex_;
    Status status_;
    std::atomic<bool> stop_{false}, paused_{false};
    std::atomic<double> seek_{-1};
    std::atomic<float> volume_{0.7f};
    std::thread worker_;
};
}
