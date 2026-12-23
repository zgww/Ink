// ============================================================================
// Network.cpp
// ============================================================================
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <cstdio>
#include <cstring>

#include "Network.h"

#pragma comment(lib, "ws2_32.lib")

using namespace rdproto;

namespace {
class WsaGuard {
public:
    WsaGuard() {
        WSADATA wsa;
        ok = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    }
    ~WsaGuard() { if (ok) WSACleanup(); }
    bool ok = false;
};
WsaGuard g_wsa;

bool sendAll(SOCKET s, const void* data, int len) {
    const char* p = (const char*)data;
    while (len > 0) {
        int n = send(s, p, len, 0);
        if (n <= 0) return false;
        p += n;
        len -= n;
    }
    return true;
}
bool recvAll(SOCKET s, void* data, int len) {
    char* p = (char*)data;
    while (len > 0) {
        int n = recv(s, p, len, 0);
        if (n <= 0) return false;
        p += n;
        len -= n;
    }
    return true;
}
} // namespace

bool NetClient::connectTo(const std::string& host, int port) {
    disconnect();
    if (!g_wsa.ok) return false;

    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == INVALID_SOCKET) return false;

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((u_short)port);
    if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        // 域名解析
        addrinfo hints{}, *res = nullptr;
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) {
            closesocket(sock);
            return false;
        }
        addr.sin_addr = ((sockaddr_in*)res->ai_addr)->sin_addr;
        freeaddrinfo(res);
    }

    u_long nonblocking = 1;
    ioctlsocket(sock, FIONBIO, &nonblocking);
    if (connect(sock, (sockaddr*)&addr, sizeof(addr)) != 0) {
        WSAPOLLFD fd{sock, POLLWRNORM, 0};
        if (WSAGetLastError() != WSAEWOULDBLOCK || WSAPoll(&fd, 1, 3000) <= 0 ||
            !(fd.revents & POLLWRNORM) || (fd.revents & (POLLERR | POLLHUP))) {
            closesocket(sock);
            return false;
        }
    }
    nonblocking = 0;
    ioctlsocket(sock, FIONBIO, &nonblocking);
    DWORD timeout = 2000;
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char*)&timeout, sizeof(timeout));

    // 启用 TCP_NODELAY（低延迟远程桌面）
    int nodelay = 1;
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, (const char*)&nodelay, sizeof(nodelay));

    s = sock;
    running = true;
    recvTh = std::thread([this] { recvLoop(); });
    return true;
}

void NetClient::disconnect() {
    running = false;
    if (s != INVALID_SOCKET) shutdown(s, SD_BOTH);
    if (recvTh.joinable()) recvTh.join();
    std::lock_guard lock(sendMtx);
    if (s != INVALID_SOCKET) {
        closesocket(s);
        s = INVALID_SOCKET;
    }
    takeMessages();
}

bool NetClient::send(uint8_t type, const void* payload, uint32_t len) {
    std::lock_guard<std::mutex> lk(sendMtx);
    if (!running || s == INVALID_SOCKET) return false;
    uint8_t hdr[sizeof(Header)];
    encodeHeader(hdr, type, len);
    if (!sendAll(s, hdr, sizeof(hdr)) || (len && !sendAll(s, payload, (int)len))) {
        running = false;
        shutdown(s, SD_BOTH);
        return false;
    }
    return true;
}

void NetClient::recvLoop() {
    while (running.load()) {
        uint8_t hdr[sizeof(Header)];
        if (!recvAll(s, hdr, sizeof(hdr))) break;
        uint8_t type;
        uint32_t len;
        if (!parseHeader(hdr, type, len)) break;
        std::vector<uint8_t> payload(len);
        if (len && !recvAll(s, payload.data(), (int)len)) break;
        std::lock_guard lock(inboxMtx);
        if (inbox.size() >= 512 || queuedBytes + len > 32 * 1024 * 1024) break;
        queuedBytes += len;
        inbox.push_back({type, std::move(payload)});
    }
    running = false;
    shutdown(s, SD_BOTH);
}

std::deque<NetClient::Message> NetClient::takeMessages() {
    std::deque<Message> out;
    std::lock_guard lock(inboxMtx);
    out.swap(inbox);
    queuedBytes = 0;
    return out;
}
