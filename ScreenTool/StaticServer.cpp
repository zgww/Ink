#include "third_party/httplib/httplib.h"
#include "StaticServer.h"
#include "Desktop.h"
#include <iphlpapi.h>
#include <charconv>
#include <thread>

namespace tools {
namespace fs = std::filesystem;
// The wildcard listener covers every adapter. Prefer a connected LAN for sharing.
std::string serverAddress() {
    ULONG size=15*1024;
    constexpr ULONG flags=GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST |
                          GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    std::vector<unsigned char> buffer(size);
    auto adapters=reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
    auto status=GetAdaptersAddresses(AF_INET,flags,nullptr,adapters,&size);
    if (status==ERROR_BUFFER_OVERFLOW) {
        buffer.resize(size);
        adapters=reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
        status=GetAdaptersAddresses(AF_INET,flags,nullptr,adapters,&size);
    }
    if (status!=NO_ERROR) return "127.0.0.1";
    int best=-1;
    std::string address="127.0.0.1";
    for (auto a=adapters;a;a=a->Next) {
        if (a->OperStatus!=IfOperStatusUp || a->IfType==IF_TYPE_SOFTWARE_LOOPBACK) continue;
        int score=(a->IfType==IF_TYPE_ETHERNET_CSMACD || a->IfType==IF_TYPE_IEEE80211 ? 2 : 0)
                  + (a->FirstGatewayAddress ? 1 : 0);
        if (score<=best) continue;
        for (auto u=a->FirstUnicastAddress;u;u=u->Next) {
            if (u->DadState!=IpDadStatePreferred || u->Address.lpSockaddr->sa_family!=AF_INET) continue;
            auto ip=reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr)->sin_addr;
            char text[INET_ADDRSTRLEN]{};
            if (!InetNtopA(AF_INET,&ip,text,sizeof(text))) continue;
            address=text;
            best=score;
            break;
        }
    }
    return address;
}

int parsePort(const std::string& text) {
    int port{};
    auto end = text.data()+text.size();
    auto [p,ec] = std::from_chars(text.data(),end,port);
    return ec==std::errc{} && p==end && port>0 && port<=65535 ? port : 0;
}

namespace {
std::string escaped(const std::string& name) {
    std::string out;
    for (char c : name) {
        if (c=='&') out+="&amp;";
        else if (c=='<') out+="&lt;";
        else if (c=='>') out+="&gt;";
        else out+=c;
    }
    return out;
}

bool visible(DWORD attr) {
    return attr!=INVALID_FILE_ATTRIBUTES && !(attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM));
}

// Directory listings use the same public files as the static mount. Never follow junctions.
void directoryIndex(const fs::path& dir, const std::string& path, httplib::Response& res) {
    std::error_code ec;
    fs::directory_iterator it(dir,ec);
    if (ec) { res.status=404; return; }
    std::string html="<!doctype html><meta charset=utf-8><title>ScreenTool</title>"
        "<style>body{font:16px/1.9 system-ui;margin:3rem;color:#1d3034}a{color:#087966}</style><h2>"+escaped(path)+"</h2>";
    if (path!="/") html+="<a href='../'>../</a><br>";
    for (; !ec && it!=fs::directory_iterator{}; it.increment(ec)) {
        auto name=utf8(it->path().filename().wstring());
        auto attr=GetFileAttributesW(it->path().c_str());
        if (!visible(attr) || name.starts_with('.')) continue;
        if (attr & FILE_ATTRIBUTE_DIRECTORY) name+='/';
        auto href=httplib::encode_path_component(name.substr(0,name.find('/')));
        if (name.ends_with('/')) href+='/';
        html+="<a href=\"./"+escaped(href)+"\">"+escaped(name)+"</a><br>";
    }
    res.set_header("Content-Security-Policy","default-src 'none'; style-src 'unsafe-inline'");
    res.set_content(std::move(html),"text/html; charset=utf-8");
}
}

struct StaticServer::Listener {
    httplib::Server http;
    std::thread worker;
    ~Listener() {
        http.stop();
        if (worker.joinable()) worker.join();
    }
};

StaticServer::StaticServer() = default;
StaticServer::~StaticServer() = default;
bool StaticServer::running() const { return listener && listener->http.is_running(); }

std::string StaticServer::start(const fs::path& directory, int port) {
    if (running()) return "服务已启动";
    if (port<1 || port>65535) return "端口范围为 1 到 65535";
    std::error_code ec;
    auto root=fs::canonical(directory,ec);
    if (ec || !fs::is_directory(root,ec)) return "目录不存在或无法读取";
    auto next=std::make_unique<Listener>();
    auto& http=next->http;
    if (!http.set_mount_point("/",utf8(root.wstring()))) return "无法访问目录";
    http.new_task_queue=[] { return new httplib::ThreadPool(2,4,32); };
    http.set_socket_options([](socket_t s) {
        BOOL exclusive=TRUE;
        setsockopt(s,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<const char*>(&exclusive),sizeof(exclusive));
    });
    http.set_read_timeout(2).set_write_timeout(2).set_keep_alive_max_count(1);
    http.set_default_headers({{"X-Content-Type-Options","nosniff"},{"Cache-Control","no-cache"}});
    http.set_pre_routing_handler([root,port](const httplib::Request& req, httplib::Response& res) {
        using Result=httplib::Server::HandlerResponse;
        auto host=req.get_header_value("Host");
        auto suffix=":"+std::to_string(port);
        if (port==80 && host.find(':')==host.npos) host+=suffix;
        if (host!=req.local_addr+suffix && !(req.local_addr=="127.0.0.1" && host=="localhost"+suffix)) res.status=403;
        else if (req.method!="GET" && req.method!="HEAD") res.status=405;
        else if (!httplib::detail::is_valid_path(req.path) || req.path.find("/.")!=req.path.npos) res.status=403;
        else {
            auto file=root;
            for (const auto& part : fs::path(wide(req.path.substr(1)))) {
                if (part.empty()) continue;
                file/=part;
                if (!visible(GetFileAttributesW(file.c_str()))) { res.status=404; return Result::Handled; }
            }
            if (req.path.ends_with('/')) {
                auto index=GetFileAttributesW((file/L"index.html").c_str());
                if (!visible(index) || (index & FILE_ATTRIBUTE_DIRECTORY)) {
                    directoryIndex(file,req.path,res);
                    return Result::Handled;
                }
            }
            return Result::Unhandled;
        }
        return Result::Handled;
    });
    if (!http.bind_to_port("0.0.0.0",port)) return "端口已被占用或无法绑定";
    next->worker=std::thread([&http] { http.listen_after_bind(); });
    http.wait_until_ready();
    if (!http.is_running()) return "启动 HTTP 服务失败";
    listener=std::move(next);
    return {};
}
}
