#pragma once
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace diag {
struct Adapter {
    std::string name, id, speed;
    std::vector<std::string> addresses, gateways, dns;
    struct Neighbor { std::string ip, mac; };
    std::vector<Neighbor> neighbors;
    bool up = false;
};
std::vector<Adapter> adapters();

struct Target {
    std::string host;
    unsigned short port = 0;
};
std::string parseTarget(std::string host, std::string port, Target& target);

constexpr int probes = 10;
using Sample = std::optional<unsigned long>;
struct Statistics {
    int replies = 0;
    double average = 0, loss = 0;
    unsigned long minimum = 0, maximum = 0;
};
Statistics summarize(const std::vector<Sample>& samples);

enum class Stage { idle, resolving, connecting, pinging, done, stopped, failed };
struct Result {
    Target target;
    Stage stage = Stage::idle;
    std::string timestamp, address, dns, tcp, error;
    bool connected = false;
    std::vector<Sample> samples;
    bool active() const;
    std::string status() const;
    std::string summary() const;
};
std::string report(const Result& result, const Adapter* adapter);

class Job {
    mutable std::mutex mutex;
    Result current;
    std::jthread worker;
    void publish(const Result& value);
    void run(std::stop_token stop, Result value);
public:
    void start(Target target);
    void cancel() { worker.request_stop(); }
    void shutdown() { cancel(); if (worker.joinable()) worker.join(); }
    Result snapshot() const;
};
}
