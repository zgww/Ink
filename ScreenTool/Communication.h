#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include <windows.h>

namespace tools {

enum class CommMode { modbusSimulator, modbusHelper, serial, network };

struct CommResult {
    bool ok = false;
    std::vector<uint8_t> data;
    std::string error;
};

struct CommRecord {
    std::string direction;
    std::string text;
    std::string detail;
};

std::vector<uint8_t> parseHex(std::string_view text, std::string& error);
std::string hexBytes(const std::vector<uint8_t>& data);
uint16_t modbusCrc(const std::vector<uint8_t>& data);
std::vector<uint8_t> modbusRequest(bool tcp, uint16_t transaction, uint8_t unit, uint8_t function,
                                   uint16_t address, uint16_t count);
std::string describeModbus(const std::vector<uint8_t>& data, bool tcp);

class CommTransport {
    HANDLE serial = INVALID_HANDLE_VALUE;
    uintptr_t socket = ~uintptr_t(0);
    bool udp = false;
public:
    CommTransport() = default;
    ~CommTransport();
    CommTransport(const CommTransport&) = delete;
    std::string openSerial(const std::string& port, int baud);
    std::string openNetwork(const std::string& host, int port, bool udpMode);
    void close();
    bool connected() const;
    CommResult exchange(const std::vector<uint8_t>& data, int timeoutMs = 500);
};

class ModbusSimulator {
    uintptr_t listener = ~uintptr_t(0);
    std::thread worker;
    std::atomic_bool stopping = false;
    uint8_t unit = 1;
    void run();
public:
    ModbusSimulator() = default;
    ~ModbusSimulator();
    ModbusSimulator(const ModbusSimulator&) = delete;
    std::string start(int port, uint8_t unitId);
    void stop();
    bool running() const { return listener != ~uintptr_t(0) && !stopping; }
};

}
