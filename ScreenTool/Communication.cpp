#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include "Communication.h"
#include "Desktop.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <format>
#include <sstream>

namespace tools {
namespace {
constexpr uintptr_t invalidSocket = ~uintptr_t(0);
void ensureWinsock() {
    static std::once_flag once;
    std::call_once(once, [] {
        WSADATA data{};
        WSAStartup(MAKEWORD(2,2), &data);
    });
}

std::string socketError() {
    return std::format("Winsock 错误 {}", WSAGetLastError());
}

bool hexDigit(char c, uint8_t& value) {
    if (c >= '0' && c <= '9') value = uint8_t(c - '0');
    else if (c >= 'a' && c <= 'f') value = uint8_t(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') value = uint8_t(c - 'A' + 10);
    else return false;
    return true;
}

void put16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(uint8_t(value >> 8));
    out.push_back(uint8_t(value));
}

uint16_t get16(const std::vector<uint8_t>& data, size_t offset) {
    return uint16_t(data[offset] << 8 | data[offset + 1]);
}

std::vector<uint8_t> tcpResponse(const std::vector<uint8_t>& request) {
    if (request.size() < 8) return {};
    auto transaction = get16(request, 0);
    auto unit = request[6];
    auto function = request[7];
    std::vector<uint8_t> pdu{unit, function};
    auto exception = [&](uint8_t code) {
        pdu[1] = uint8_t(function | 0x80);
        pdu.push_back(code);
    };
    if (function >= 1 && function <= 4) {
        if (request.size() < 12) return {};
        auto count = get16(request, 10);
        auto max = function <= 2 ? 2000 : 125;
        if (!count || count > max) exception(3);
        else {
            auto bytes = size_t((count + (function <= 2 ? 7 : 1)) / (function <= 2 ? 8 : 2));
            if (function <= 2) {
                pdu.push_back(uint8_t(bytes));
                pdu.resize(pdu.size() + bytes, 0);
            } else {
                pdu.push_back(uint8_t(count * 2));
                pdu.resize(pdu.size() + count * 2, 0);
            }
        }
    } else if (function == 5 || function == 6) {
        if (request.size() < 12) return {};
        pdu.insert(pdu.end(), request.begin() + 8, request.begin() + 12);
    } else if (function == 15 || function == 16) {
        if (request.size() < 12) return {};
        pdu.insert(pdu.end(), request.begin() + 8, request.begin() + 12);
    } else exception(1);
    std::vector<uint8_t> result;
    put16(result, transaction); put16(result, 0); put16(result, uint16_t(pdu.size()));
    result.insert(result.end(), pdu.begin(), pdu.end());
    return result;
}

bool waitSocket(SOCKET socket, bool write, int timeoutMs) {
    fd_set set{};
    FD_SET(socket, &set);
    timeval timeout{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
    return select(0, write ? nullptr : &set, write ? &set : nullptr, nullptr, &timeout) > 0;
}
}

std::vector<uint8_t> parseHex(std::string_view text, std::string& error) {
    std::vector<uint8_t> result;
    int pending = -1;
    for (char c : text) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == '-') continue;
        uint8_t digit{};
        if (!hexDigit(c, digit)) { error = std::format("无效十六进制字符：{}", c); return {}; }
        if (pending < 0) pending = digit;
        else { result.push_back(uint8_t(pending * 16 + digit)); pending = -1; }
    }
    if (pending >= 0) { error = "十六进制数据必须由完整字节组成"; return {}; }
    if (result.empty()) error = "请输入十六进制数据";
    return result;
}

std::string hexBytes(const std::vector<uint8_t>& data) {
    std::string result;
    for (size_t i = 0; i < data.size(); ++i) {
        if (i) result += ' ';
        result += std::format("{:02X}", data[i]);
    }
    return result;
}

uint16_t modbusCrc(const std::vector<uint8_t>& data) {
    uint16_t crc = 0xFFFF;
    for (auto byte : data) {
        crc ^= byte;
        for (int i = 0; i < 8; ++i) crc = (crc & 1) ? uint16_t((crc >> 1) ^ 0xA001) : uint16_t(crc >> 1);
    }
    return crc;
}

std::vector<uint8_t> modbusRequest(bool tcp, uint16_t transaction, uint8_t unit, uint8_t function,
                                   uint16_t address, uint16_t count) {
    std::vector<uint8_t> pdu{unit, function};
    put16(pdu, address); put16(pdu, count);
    if (tcp) {
        std::vector<uint8_t> result;
        put16(result, transaction); put16(result, 0); put16(result, 6);
        result.insert(result.end(), pdu.begin(), pdu.end());
        return result;
    }
    auto crc = modbusCrc(pdu);
    pdu.push_back(uint8_t(crc)); pdu.push_back(uint8_t(crc >> 8));
    return pdu;
}

std::string describeModbus(const std::vector<uint8_t>& data, bool tcp) {
    auto offset = tcp ? 6u : 0u;
    if (data.size() < offset + 2) return "数据不足，无法解析 Modbus 帧";
    auto unit = data[offset], function = data[offset + 1];
    if (function & 0x80) return std::format("站号 {} · 异常功能码 0x{:02X} · 异常码 0x{:02X}", unit, function,
                                             data.size() > offset + 2 ? data[offset + 2] : 0);
    if (function >= 1 && function <= 4 && data.size() >= offset + 3)
        return std::format("站号 {} · 功能码 {} · 返回 {} 字节", unit, function, data[offset + 2]);
    if (function == 5 || function == 6 || function == 15 || function == 16)
        return std::format("站号 {} · 写入功能码 {} · {} 字节", unit, function, data.size() - offset - 2);
    return std::format("站号 {} · 功能码 {} · {} 字节", unit, function, data.size() - offset - 2);
}

CommTransport::~CommTransport() { close(); }

void CommTransport::close() {
    if (serial != INVALID_HANDLE_VALUE) { CloseHandle(serial); serial = INVALID_HANDLE_VALUE; }
    if (socket != invalidSocket) { closesocket(SOCKET(socket)); socket = invalidSocket; }
    udp = false;
}

std::string CommTransport::openSerial(const std::string& port, int baud) {
    close();
    if (baud < 1200 || baud > 4000000) return "波特率范围为 1200 到 4000000";
    auto name = wide(port);
    if (!name.starts_with(L"\\\\.\\")) name = L"\\\\.\\" + name;
    serial = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (serial == INVALID_HANDLE_VALUE) return std::format("无法打开串口 {}（错误 {}）", port, GetLastError());
    DCB state{sizeof(state)};
    state.BaudRate = DWORD(baud); state.ByteSize = 8; state.Parity = NOPARITY; state.StopBits = ONESTOPBIT;
    if (!SetCommState(serial, &state)) { auto error = std::format("串口配置失败（错误 {}）", GetLastError()); close(); return error; }
    COMMTIMEOUTS timeout{};
    timeout.ReadIntervalTimeout = 30; timeout.ReadTotalTimeoutConstant = 120; timeout.ReadTotalTimeoutMultiplier = 10;
    timeout.WriteTotalTimeoutConstant = 500; timeout.WriteTotalTimeoutMultiplier = 10;
    SetCommTimeouts(serial, &timeout); SetupComm(serial, 65536, 65536); PurgeComm(serial, PURGE_RXCLEAR | PURGE_TXCLEAR);
    return {};
}

std::string CommTransport::openNetwork(const std::string& host, int port, bool udpMode) {
    ensureWinsock();
    close();
    if (port < 1 || port > 65535) return "端口范围为 1 到 65535";
    addrinfo hints{}; hints.ai_family = AF_UNSPEC; hints.ai_socktype = udpMode ? SOCK_DGRAM : SOCK_STREAM;
    addrinfo* addresses{};
    auto service = std::to_string(port);
    if (getaddrinfo(host.c_str(), service.c_str(), &hints, &addresses) != 0) return "无法解析目标地址";
    std::string error = "无法连接目标地址";
    for (auto address = addresses; address; address = address->ai_next) {
        auto candidate = ::socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (candidate == INVALID_SOCKET) continue;
        if (!udpMode) {
            u_long nonblock = 1; ioctlsocket(candidate, FIONBIO, &nonblock);
            auto result = ::connect(candidate, address->ai_addr, int(address->ai_addrlen));
            if (result == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK && waitSocket(candidate, true, 800)) {
                int status{}; int size = sizeof(status); getsockopt(candidate, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&status), &size);
                result = status ? SOCKET_ERROR : 0;
            }
            nonblock = 0; ioctlsocket(candidate, FIONBIO, &nonblock);
            if (result == 0) { socket = uintptr_t(candidate); break; }
        } else if (::connect(candidate, address->ai_addr, int(address->ai_addrlen)) == 0) { socket = uintptr_t(candidate); break; }
        closesocket(candidate);
    }
    freeaddrinfo(addresses);
    if (socket == invalidSocket) return error + "（" + socketError() + "）";
    udp = udpMode;
    return {};
}

bool CommTransport::connected() const { return serial != INVALID_HANDLE_VALUE || socket != invalidSocket; }

CommResult CommTransport::exchange(const std::vector<uint8_t>& data, int timeoutMs) {
    if (!connected()) return {false, {}, "尚未打开串口或网络连接"};
    if (serial != INVALID_HANDLE_VALUE) {
        DWORD written{};
        if (!WriteFile(serial, data.data(), DWORD(data.size()), &written, nullptr) || written != data.size())
            return {false, {}, std::format("串口发送失败（错误 {}）", GetLastError())};
        std::vector<uint8_t> result;
        auto deadline = GetTickCount64() + timeoutMs;
        for (;;) {
            uint8_t buffer[1024]; DWORD read{};
            if (!ReadFile(serial, buffer, sizeof(buffer), &read, nullptr)) return {false, {}, "串口接收失败"};
            result.insert(result.end(), buffer, buffer + read);
            if (read && result.size() >= 5) break;
            if (GetTickCount64() >= deadline) break;
        }
        return {true, std::move(result), {}};
    }
    auto native=SOCKET(socket);
    if (!waitSocket(native, true, timeoutMs)) return {false, {}, "网络发送超时"};
    auto sent = ::send(native, reinterpret_cast<const char*>(data.data()), int(data.size()), 0);
    if (sent != int(data.size())) return {false, {}, "网络发送失败"};
    if (udp) {
        if (!waitSocket(native, false, timeoutMs)) return {true, {}, {}};
        uint8_t buffer[65536]; auto size = ::recv(native, reinterpret_cast<char*>(buffer), sizeof(buffer), 0);
        if (size < 0) return {false, {}, socketError()};
        return {true, std::vector<uint8_t>(buffer, buffer + size), {}};
    }
    if (!waitSocket(native, false, timeoutMs)) return {true, {}, {}};
    uint8_t buffer[65536]; auto size = ::recv(native, reinterpret_cast<char*>(buffer), sizeof(buffer), 0);
    if (size == 0) return {false, {}, "对端已关闭连接"};
    if (size < 0) return {false, {}, socketError()};
    return {true, std::vector<uint8_t>(buffer, buffer + size), {}};
}

ModbusSimulator::~ModbusSimulator() { stop(); }

std::string ModbusSimulator::start(int port, uint8_t unitId) {
    ensureWinsock();
    stop();
    if (port < 1 || port > 65535) return "端口范围为 1 到 65535";
    auto native=::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (native == INVALID_SOCKET) return socketError();
    listener=uintptr_t(native);
    BOOL reuse = TRUE; setsockopt(native, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    sockaddr_in address{}; address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_ANY); address.sin_port = htons(u_short(port));
    if (bind(native, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR || listen(native, 8) == SOCKET_ERROR) {
        auto error = socketError(); closesocket(native); listener = invalidSocket; return error;
    }
    unit = unitId ? unitId : 1; stopping = false; worker = std::thread([this] { run(); });
    return {};
}

void ModbusSimulator::stop() {
    stopping = true;
    if (listener != invalidSocket) { closesocket(SOCKET(listener)); listener = invalidSocket; }
    if (worker.joinable()) worker.join();
}

void ModbusSimulator::run() {
    while (!stopping) {
        auto native=SOCKET(listener);
        fd_set set{}; FD_SET(native, &set); timeval timeout{0, 200000};
        if (select(0, &set, nullptr, nullptr, &timeout) <= 0) continue;
        auto client = accept(native, nullptr, nullptr);
        if (client == INVALID_SOCKET) continue;
        DWORD receiveTimeout=200;
        setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<const char*>(&receiveTimeout),sizeof(receiveTimeout));
        while (!stopping) {
            uint8_t header[7]; int read = recv(client, reinterpret_cast<char*>(header), sizeof(header), MSG_WAITALL);
            if (read != sizeof(header) || header[2] != 0 || header[3] != 0) break;
            auto length = uint16_t(header[4] << 8 | header[5]);
            if (length < 2 || length > 253) break;
            std::vector<uint8_t> request(header, header + sizeof(header));
            request.resize(7 + length - 1);
            read = recv(client, reinterpret_cast<char*>(request.data() + 7), int(length - 1), MSG_WAITALL);
            if (read != int(length - 1)) break;
            if (request[6] != unit) continue;
            auto response = tcpResponse(request);
            if (response.empty() || send(client, reinterpret_cast<const char*>(response.data()), int(response.size()), 0) != int(response.size())) break;
        }
        closesocket(client);
    }
}
}
