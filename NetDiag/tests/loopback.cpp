#include "../Diagnostics.h"
#include <winsock2.h>
#include <chrono>
#include <iostream>

using namespace diag;
using namespace std::chrono_literals;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

static Result waitFor(Job& job, auto done) {
    auto deadline = std::chrono::steady_clock::now() + 8s;
    while (std::chrono::steady_clock::now() < deadline) {
        auto value = job.snapshot();
        if (done(value) || !value.active()) return value;
        std::this_thread::sleep_for(20ms);
    }
    throw std::runtime_error("diagnosis timed out");
}

static void check() {
    Target target;
    CHECK(parseTarget(" [::1] ", "", target).empty() && target.host == "::1" && !target.port);
    CHECK(!parseTarget("https://localhost/", "443", target).empty());
    for (auto port : {"0", "-1", "1,2", "65536", "8080abc"}) CHECK(!parseTarget("localhost", port, target).empty());
    auto stats = summarize({0, 5, std::nullopt, 10});
    CHECK(stats.minimum == 0 && stats.maximum == 10 && stats.average == 5 && stats.loss == 25);
    CHECK(summarize({std::nullopt}).loss == 100);

    auto server = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(server != INVALID_SOCKET);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int size = sizeof(addr);
    CHECK(bind(server, reinterpret_cast<sockaddr*>(&addr), size) == 0);
    CHECK(getsockname(server, reinterpret_cast<sockaddr*>(&addr), &size) == 0);
    CHECK(listen(server, 1) == 0);
    CHECK(parseTarget(" 127.0.0.1 ", std::to_string(ntohs(addr.sin_port)), target).empty());
    Job job;
    job.start(target);
    auto value = waitFor(job, [](auto& r) { return !r.samples.empty(); });
    CHECK(value.connected && value.address == "127.0.0.1" && summarize(value.samples).replies > 0);
    job.shutdown();
    CHECK(job.snapshot().stage == Stage::stopped);
    closesocket(server);
    job.start({"localhost"});
    value = waitFor(job, [](auto& r) { return !r.active(); });
    CHECK(value.stage == Stage::done && value.samples.size() == probes && value.tcp.empty());
    CHECK(summarize(value.samples).replies == probes);
    CHECK(report(value, nullptr).find("localhost") != std::string::npos);
}

int main() {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data)) return 1;
    try { check(); }
    catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        WSACleanup();
        return 1;
    }
    WSACleanup();
}
