#include "Diagnostics.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <format>
#include <memory>

namespace diag {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

static std::string utf8(const wchar_t* text) {
    int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (!n) return {};
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, text, -1, s.data(), n, nullptr, nullptr);
    s.pop_back();
    return s;
}

static std::string numeric(const sockaddr* address) {
    if (!address) return {};
    char text[NI_MAXHOST]{};
    int size = address->sa_family == AF_INET ? sizeof(sockaddr_in) : sizeof(sockaddr_in6);
    if (getnameinfo(address, size, text, sizeof(text), nullptr, 0, NI_NUMERICHOST)) return {};
    return text;
}

std::vector<Adapter> adapters() {
    std::vector<Adapter> result;
    ULONG size = 16384;
    std::vector<unsigned char> buffer;
    IP_ADAPTER_ADDRESSES* first = nullptr;
    constexpr ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_ANYCAST;
    for (;;) {
        buffer.resize(size);
        first = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
        auto err = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, first, &size);
        if (err == ERROR_BUFFER_OVERFLOW) continue;
        if (err != NO_ERROR) return {};
        break;
    }
    MIB_IPNET_TABLE2* cache = nullptr;
    GetIpNetTable2(AF_INET, &cache);
    std::unique_ptr<MIB_IPNET_TABLE2, decltype(&FreeMibTable)> cleanup(cache, FreeMibTable);
    for (auto a = first; a; a = a->Next) {
        if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->IfType == IF_TYPE_TUNNEL) continue;
        auto& item = result.emplace_back();
        item.id = a->AdapterName;
        item.name = utf8(a->FriendlyName);
        item.up = a->OperStatus == IfOperStatusUp;
        if (item.up && a->ReceiveLinkSpeed && a->ReceiveLinkSpeed != UINT64_MAX)
            item.speed = std::format("{} Mbps", a->ReceiveLinkSpeed / 1000000);
        auto collect = [](auto entry, auto& out) {
            for (; entry; entry = entry->Next) {
                auto ip = numeric(entry->Address.lpSockaddr);
                if (!ip.empty()) out.push_back(ip);
            }
            std::stable_partition(out.begin(), out.end(), [](const auto& ip) { return ip.find(':') == ip.npos; });
        };
        collect(a->FirstUnicastAddress, item.addresses);
        collect(a->FirstGatewayAddress, item.gateways);
        collect(a->FirstDnsServerAddress, item.dns);
        for (ULONG i = 0; cache && i < cache->NumEntries; ++i) {
            const auto& row = cache->Table[i];
            if (row.InterfaceIndex != a->IfIndex || row.PhysicalAddressLength != 6 ||
                row.State == NlnsUnreachable || row.State == NlnsIncomplete || (row.PhysicalAddress[0] & 1)) continue;
            auto m = row.PhysicalAddress;
            item.neighbors.push_back({numeric(reinterpret_cast<const sockaddr*>(&row.Address.Ipv4)),
                std::format("{:02X}:{:02X}:{:02X}:{:02X}:{:02X}:{:02X}", m[0], m[1], m[2], m[3], m[4], m[5])});
        }
    }
    std::stable_sort(result.begin(), result.end(), [](const Adapter& a, const Adapter& b) {
        auto rank = [](const Adapter& item) { return item.up ? (item.gateways.empty() ? 1 : 2) : 0; };
        return rank(a) > rank(b);
    });
    return result;
}

std::string parseTarget(std::string host, std::string port, Target& target) {
    for (auto s : {&host, &port}) {
        s->erase(0, s->find_first_not_of(" \r\n\t"));
        s->erase(s->find_last_not_of(" \r\n\t") + 1);
    }
    if (host.starts_with('[') && host.ends_with(']')) host = host.substr(1, host.size() - 2);
    if (host.empty() || host.size() > 1024 || host.find_first_of("/\\?#@,; []\t\r\n") != host.npos ||
        host.find('\0') != host.npos || std::count(host.begin(), host.end(), ':') == 1)
        return "请输入单个域名或 IP 地址";
    unsigned short number = 0;
    if (!port.empty()) {
        auto end = port.data() + port.size();
        auto [pos, err] = std::from_chars(port.data(), end, number);
        if (err != std::errc{} || pos != end || !number) return "TCP 端口范围为 1 到 65535，也可留空";
    }
    target = {std::move(host), number};
    return {};
}

Statistics summarize(const std::vector<Sample>& samples) {
    Statistics stats;
    for (auto ms : samples) {
        if (!ms) continue;
        if (!stats.replies || *ms < stats.minimum) stats.minimum = *ms;
        stats.maximum = std::max(stats.maximum, *ms);
        stats.average += *ms;
        ++stats.replies;
    }
    if (stats.replies) stats.average /= stats.replies;
    if (!samples.empty()) stats.loss = 100. * (samples.size() - stats.replies) / samples.size();
    return stats;
}

bool Result::active() const {
    return stage == Stage::resolving || stage == Stage::connecting || stage == Stage::pinging;
}

std::string Result::status() const {
    switch (stage) {
    case Stage::resolving: return "正在解析";
    case Stage::connecting: return "正在连接";
    case Stage::pinging: return std::format("Ping  {}/{}", samples.size(), probes);
    case Stage::stopped: return "已停止";
    case Stage::failed: return "检测失败";
    case Stage::done: return "检测完成";
    default: return "待检测";
    }
}

std::string Result::summary() const {
    if (!error.empty()) return error;
    if (stage != Stage::done) return status();
    auto stats = summarize(samples);
    if (target.port && !connected)
        return stats.replies ? "Ping 有响应，TCP 连接失败，请检查服务和端口" : "TCP 连接失败，Ping 未收到响应";
    if (!stats.replies) return connected ? "TCP 已连接，目标可能限制了 ICMP" : "未收到 Ping 响应，目标可能限制了 ICMP";
    if (stats.loss > 0) return "部分 Ping 未收到响应";
    return connected ? "TCP 已连接，Ping 无丢包" : "Ping 无丢包";
}

std::string report(const Result& r, const Adapter* a) {
    std::string out = "NetDiag 网络诊断\r\n";
    if (a) {
        out += std::format("网卡：{}  {}  {}\r\n", a->name, a->up ? "已连接" : "未连接", a->speed);
        for (const auto& ip : a->addresses) out += "IP：" + ip + "\r\n";
        for (const auto& ip : a->gateways) out += "网关：" + ip + "\r\n";
        for (const auto& ip : a->dns) out += "DNS：" + ip + "\r\n";
    }
    if (r.stage == Stage::idle) return out;
    out += std::format("\r\n{}  {}  {}\r\n地址解析：{}  {}\r\n", r.timestamp, r.target.host, r.status(), r.address, r.dns);
    if (r.target.port) out += std::format("TCP {}：{}\r\n", r.target.port, r.tcp.empty() ? "未完成" : r.tcp);
    if (!r.samples.empty()) {
        auto s = summarize(r.samples);
        out += std::format("Ping：发送 {}，收到 {}，丢包 {:.1f}%\r\n", r.samples.size(), s.replies, s.loss);
        if (s.replies) out += std::format("最小 {} ms，平均 {:.1f} ms，最大 {} ms\r\n", s.minimum, s.average, s.maximum);
        for (auto v : r.samples) out += v ? std::format("{} ms  ", *v) : "无响应  ";
        out += "\r\n";
    }
    return out + r.summary() + "\r\n";
}

static auto elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

static bool resolve(std::stop_token stop, Result& r, SOCKADDR_INET& dest) {
    const auto& host = r.target.host;
    wchar_t name[1025]{};
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, host.c_str(), -1, name, 1025)) {
        r.error = "目标地址无效";
        return false;
    }
    ADDRINFOEXW hints{};
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_family = AF_UNSPEC;
    ADDRINFOEXW* list = nullptr;
    OVERLAPPED operation{};
    operation.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!operation.hEvent) {
        r.error = "无法启动解析";
        return false;
    }
    auto start = Clock::now();
    HANDLE cancel = nullptr;
    int err = GetAddrInfoExW(name, nullptr, NS_DNS, nullptr, &hints, &list, nullptr, &operation, nullptr, &cancel);
    if (err == WSA_IO_PENDING) {
        while (WaitForSingleObject(operation.hEvent, 50) == WAIT_TIMEOUT) {
            if (stop.stop_requested() || elapsed(start) >= 5000) {
                GetAddrInfoExCancel(&cancel);
                // The resolver still owns the OVERLAPPED until completion is signaled.
                WaitForSingleObject(operation.hEvent, INFINITE);
                r.error = "地址解析超时";
                break;
            }
        }
        err = GetAddrInfoExOverlappedResult(&operation);
    }
    CloseHandle(operation.hEvent);
    std::unique_ptr<ADDRINFOEXW, decltype(&FreeAddrInfoExW)> cleanup(list, FreeAddrInfoExW);
    if (stop.stop_requested() || !r.error.empty()) return false;
    if (err || !list || list->ai_addrlen > sizeof(dest)) {
        r.error = std::format("地址解析失败 ({})", err);
        return false;
    }
    memcpy(&dest, list->ai_addr, list->ai_addrlen);
    r.address = numeric(reinterpret_cast<sockaddr*>(&dest));
    r.dns = host == r.address ? "IP 直连" : std::format("{:.1f} ms", elapsed(start));
    return true;
}

static void checkTcp(std::stop_token stop, Result& r, SOCKADDR_INET dest) {
    auto s = socket(dest.si_family, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        r.tcp = "无法创建套接字";
        return;
    }
    auto start = Clock::now();
    u_long nonblocking = 1;
    if (dest.si_family == AF_INET) dest.Ipv4.sin_port = htons(r.target.port);
    else dest.Ipv6.sin6_port = htons(r.target.port);
    int size = dest.si_family == AF_INET ? sizeof(dest.Ipv4) : sizeof(dest.Ipv6);
    int err = 0;
    if (ioctlsocket(s, FIONBIO, &nonblocking) || connect(s, reinterpret_cast<sockaddr*>(&dest), size))
        err = WSAGetLastError();
    while (err == WSAEWOULDBLOCK && !stop.stop_requested()) {
        fd_set writable{}, failed{};
        FD_SET(s, &writable);
        FD_SET(s, &failed);
        timeval wait{0, 50000};
        int count = select(0, nullptr, &writable, &failed, &wait);
        int len = sizeof(err);
        if (count == SOCKET_ERROR) err = WSAGetLastError();
        else if (count) {
            if (getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len)) err = WSAGetLastError();
        } else if (elapsed(start) >= 2500) err = WSAETIMEDOUT;
    }
    closesocket(s);
    if (stop.stop_requested()) return;
    r.connected = err == 0;
    switch (err) {
    case 0: r.tcp = std::format("已连接   {:.1f} ms", elapsed(start)); break;
    case WSAECONNREFUSED: r.tcp = "连接被拒绝"; break;
    case WSAETIMEDOUT: r.tcp = "连接超时"; break;
    case WSAEHOSTUNREACH: case WSAENETUNREACH: r.tcp = "网络或主机不可达"; break;
    default: r.tcp = std::format("连接失败 ({})", err);
    }
}

static Sample echo(HANDLE handle, SOCKADDR_INET& dest) {
    alignas(ICMP_ECHO_REPLY) unsigned char reply[512]{};
    char data[] = "NetDiag";
    if (dest.si_family == AF_INET) {
        if (IcmpSendEcho(handle, dest.Ipv4.sin_addr.s_addr, data, sizeof(data), nullptr, reply, sizeof(reply), 800)) {
            auto p = reinterpret_cast<ICMP_ECHO_REPLY*>(reply);
            if (p->Status == IP_SUCCESS) return p->RoundTripTime;
        }
    } else {
        sockaddr_in6 source{};
        source.sin6_family = AF_INET6;
        if (Icmp6SendEcho2(handle, nullptr, nullptr, nullptr, &source, &dest.Ipv6, data, sizeof(data),
                           nullptr, reply, sizeof(reply), 800)) {
            auto p = reinterpret_cast<ICMPV6_ECHO_REPLY*>(reply);
            if (p->Status == IP_SUCCESS) return p->RoundTripTime;
        }
    }
    return {};
}

Result Job::snapshot() const {
    std::lock_guard lock(mutex);
    return current;
}

void Job::publish(const Result& value) {
    std::lock_guard lock(mutex);
    current = value;
}

void Job::start(Target target) {
    if (snapshot().active()) return;
    SYSTEMTIME t{};
    GetLocalTime(&t);
    Result value{std::move(target), Stage::resolving};
    value.timestamp = std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    publish(value);
    worker = std::jthread([this, value](std::stop_token stop) { run(stop, value); });
}

void Job::run(std::stop_token stop, Result r) {
    SOCKADDR_INET dest{};
    if (resolve(stop, r, dest)) {
        if (r.target.port) {
            r.stage = Stage::connecting;
            publish(r);
            checkTcp(stop, r, dest);
        }
        auto handle = dest.si_family == AF_INET ? IcmpCreateFile() : Icmp6CreateFile();
        if (handle == INVALID_HANDLE_VALUE) r.error = "无法启动 Ping";
        else {
            r.stage = Stage::pinging;
            std::condition_variable_any delay;
            std::mutex waitMutex;
            std::unique_lock lock(waitMutex);
            for (int i = 0; i < probes && !stop.stop_requested(); ++i) {
                publish(r);
                auto next = Clock::now() + 500ms;
                auto reply = echo(handle, dest);
                if (stop.stop_requested()) break;
                r.samples.push_back(reply);
                if (i + 1 == probes) break;
                publish(r);
                delay.wait_until(lock, stop, next, [] { return false; });
            }
            IcmpCloseHandle(handle);
        }
    }
    if (stop.stop_requested()) {
        r.error.clear();
        r.stage = Stage::stopped;
    } else r.stage = r.error.empty() ? Stage::done : Stage::failed;
    publish(r);
}
}
