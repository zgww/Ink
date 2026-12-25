#include "Json.h"
#include "Stream.h"
#include <winrt/Windows.Web.Http.h>
#include <winrt/Windows.Web.Http.Filters.h>
#include <winrt/Windows.Web.Http.Headers.h>
#include <winrt/Windows.Storage.Streams.h>
#include <format>
#include <algorithm>
#include <set>

namespace agent {
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Web::Http;
using namespace winrt::Windows::Storage::Streams;
using namespace std::chrono;
namespace {
string env(const wchar_t* name) {
    auto n = GetEnvironmentVariableW(name, nullptr, 0);
    if (!n) return {};
    std::wstring s(n, 0);
    auto len = GetEnvironmentVariableW(name, s.data(), n);
    if (len >= n) return {};
    s.resize(len);
    return winrt::to_string(s);
}
template<class Operation>
auto wait(Operation op, std::stop_token stop, steady_clock::time_point deadline) {
    std::stop_callback cancel(stop, [&] { try { op.Cancel(); } catch (...) {} });
    auto left = duration_cast<milliseconds>(deadline - steady_clock::now());
    if (left.count() <= 0 || op.wait_for(left) == AsyncStatus::Started) {
        op.Cancel();
        throw std::runtime_error("模型请求超时，请稍后重试");
    }
    require(!stop.stop_requested(), "已停止");
    return op.GetResults();
}
Uri redirectTarget(const Uri& from, const HttpResponseMessage& response) {
    auto fail = [&](const char* detail) {
        return std::runtime_error(std::format("HTTP {}：{}。请在「模型设置」填写服务商提供的 Chat Completions 最终地址。",
                                              int(response.StatusCode()), detail));
    };
    try {
        auto headers = response.Headers();
        if (!headers.HasKey(L"Location")) throw fail("重定向缺少 Location 地址");
        auto location = headers.Lookup(L"Location");
        if (location.empty() || location.size() > 2048 || std::wstring_view(location).find_first_of(L"?#\\\r\n") != std::wstring_view::npos)
            throw fail("重定向地址无效或含查询参数");
        auto next = from.CombineUri(location);
        if (next.SchemeName() != from.SchemeName() || next.Host() != from.Host() || next.Port() != from.Port() ||
            !next.UserName().empty() || !next.Password().empty())
            throw fail("已阻止跨源重定向，未向新地址发送密钥或对话");
        return next;
    } catch (const winrt::hresult_error&) {
        throw fail("无法解析重定向地址");
    }
}
} // namespace
Config Config::environment() {
    Config c;
    auto url = env(L"INK_AGENT_URL");
    auto name = env(L"INK_AGENT_MODEL");
    c.key = env(L"INK_AGENT_KEY");
    if (!url.empty()) c.endpoint = url;
    if (!name.empty()) c.model = name;
    c.local = url.empty() && c.key.empty();
    c.completeEndpoint();
    return c;
}
void Config::completeEndpoint() {
    endpoint = trim(endpoint);
    auto scheme = endpoint.find("://");
    if (scheme == string::npos || endpoint.find_first_of("?#") != string::npos) return;
    auto path = endpoint.find('/', scheme + 3);
    if (path == string::npos || path == endpoint.size() - 1) {
        if (path != string::npos) endpoint.pop_back();
        endpoint += "/v1/chat/completions";
    } else if (endpoint.ends_with("/v1") || endpoint.ends_with("/v1/")) {
        if (endpoint.back() == '/') endpoint.pop_back();
        endpoint += "/chat/completions";
    }
}
void Config::validate() const {
    if (local) return;
    require(!trim(model).empty() && model.size() <= 180, "请填写模型名称");
    require(endpoint.size() <= 2048 && endpoint.find_first_of("?#\\ \t\r\n") == string::npos,
            "请填写完整接口地址，不含查询参数或片段");
    try {
        Uri url(to_hstring(endpoint));
        auto host = url.Host();
        bool loopback = host == L"localhost" || host == L"127.0.0.1" || host == L"[::1]";
        require(!host.empty() && url.UserName().empty() && url.Password().empty() &&
                    (url.SchemeName() == L"https" || (loopback && url.SchemeName() == L"http")),
                "请使用 HTTPS 地址，只有本机服务允许 HTTP");
        require(host != L"api.openai.com" || !key.empty(), "请填写 OpenAI API 密钥");
    } catch (const winrt::hresult_error&) {
        throw std::runtime_error("模型服务地址格式无效");
    }
    require(key.size() <= 4096 && std::all_of(key.begin(), key.end(), [](unsigned char c) {
        return c > 32 && c < 127;
    }), "密钥中包含无效字符");
}
string post(const Config& cfg, const string& body, std::stop_token stop, const Progress& onText) {
    cfg.validate();
    require(!cfg.local && !stop.stop_requested(), "请求已取消");
    require(body.size() <= 1024 * 1024, "请求过大，请缩短任务");
    try {
        Filters::HttpBaseProtocolFilter filter;
        filter.AllowAutoRedirect(false);
        filter.AllowUI(false);
        filter.CookieUsageBehavior(Filters::HttpCookieUsageBehavior::NoCookies);
        HttpClient client(filter);
        Uri target(to_hstring(cfg.endpoint));
        std::set<winrt::hstring> visited;
        auto deadline = steady_clock::now() + 90s;
        HttpResponseMessage response{nullptr};
        for (;;) {
            require(!stop.stop_requested(), "已停止");
            require(visited.insert(target.AbsoluteUri()).second && visited.size() <= 4,
                    "接口重定向循环或超过 3 次，请在「模型设置」填写最终接口地址");
            // Recreate the POST explicitly: automatic 301/302 handling can turn it into a GET.
            HttpRequestMessage request(HttpMethod::Post(), target);
            request.Headers().Append(L"Accept", L"text/event-stream, application/json");
            if (!cfg.key.empty()) request.Headers().Authorization(Headers::HttpCredentialsHeaderValue(L"Bearer", to_hstring(cfg.key)));
            request.Content(HttpStringContent(to_hstring(body), UnicodeEncoding::Utf8, L"application/json"));
            response = wait(client.SendRequestAsync(request, HttpCompletionOption::ResponseHeadersRead), stop, deadline);
            int code = int(response.StatusCode());
            if (code != 301 && code != 302 && code != 307 && code != 308) break;
            target = redirectTarget(target, response);
            response.Close();
        }
        int status = int(response.StatusCode());
        require(status != 303, "HTTP 303：服务要求改用 GET，请在「模型设置」填写可直接接收 POST 的接口地址");
        auto type = response.Content().Headers().ContentType();
        require(status != 200 || !type || type.MediaType() != L"text/html",
                "接口返回了网页，请在「模型设置」填写 Chat Completions 接口地址，例如 https://api.openai.com/v1/chat/completions");
        require(status != 401 && status != 403, "密钥无效或没有模型访问权限");
        require(status != 429, "请求过于频繁或额度不足");
        if (status != 200) throw std::runtime_error(std::format("接口返回 HTTP {}，请检查地址、模型与工具支持", status));
        auto stream = wait(response.Content().ReadAsInputStreamAsync(), stop, deadline);
        CompletionStream decoder(onText);
        Buffer buffer(16384);
        for (;;) {
            auto chunk = wait(stream.ReadAsync(buffer, buffer.Capacity(), InputStreamOptions::Partial), stop, steady_clock::now() + 90s);
            if (!chunk.Length() || decoder.push({reinterpret_cast<const char*>(chunk.data()), chunk.Length()}))
                return decoder.finish();
        }
    } catch (const winrt::hresult_error&) {
        throw std::runtime_error(stop.stop_requested() ? "已停止" : "无法连接模型，请检查服务地址、网络和证书");
    }
}
} // namespace agent
