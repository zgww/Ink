#include "Browser.h"
#include "Task.h"
#include "Pages.h"
#include <windows.h>
#include <shlobj.h>
#include <wrl.h>
#include <WebView2.h>
#include <winrt/base.h>
#include <filesystem>
#include <format>

namespace collector {
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using winrt::to_hstring;
using winrt::to_string;

struct Browser::State : std::enable_shared_from_this<State> {
    HWND parent{};
    Events events;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> web;
    std::string local;
    UINT64 current = 0;
    RECT rect{};

    HRESULT setup(ICoreWebView2Controller* c) {
        controller = c;
        if (FAILED(c->get_CoreWebView2(&web))) return E_FAIL;
        ComPtr<ICoreWebView2Settings> settings;
        if (FAILED(web->get_Settings(&settings))) return E_FAIL;
        settings->put_AreHostObjectsAllowed(FALSE);
        settings->put_AreDefaultScriptDialogsEnabled(FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_AreDevToolsEnabled(FALSE);
        ComPtr<ICoreWebView2Settings4> privacy;
        if (SUCCEEDED(settings.As(&privacy))) {
            privacy->put_IsPasswordAutosaveEnabled(FALSE);
            privacy->put_IsGeneralAutofillEnabled(FALSE);
        }
        EventRegistrationToken token{};
        auto weak = weak_from_this();
        web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [](ICoreWebView2*,ICoreWebView2NewWindowRequestedEventArgs* e) -> HRESULT {
                return e->put_Handled(TRUE);
            }).Get(),&token);
        web->add_PermissionRequested(Callback<ICoreWebView2PermissionRequestedEventHandler>(
            [](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* e) -> HRESULT {
                return e->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
            }).Get(),&token);
        ComPtr<ICoreWebView2_4> web4;
        if (SUCCEEDED(web.As(&web4))) web4->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>(
            [](ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs* e) -> HRESULT {
                return e->put_Cancel(TRUE);
            }).Get(),&token);
        auto hr = web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
            [weak](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* e) -> HRESULT {
                auto s = weak.lock();
                if (!s) return e->put_Cancel(TRUE);
                LPWSTR raw{};
                if (FAILED(e->get_Uri(&raw))) return e->put_Cancel(TRUE);
                auto url = to_string(raw); CoTaskMemFree(raw);
                if ((url == "about:blank" || url.starts_with("data:text/html")) && !s->local.empty()) url = s->local;
                else if (url == "https://example.invalid/2" && s->local == exampleUrl) {
                    e->put_Cancel(TRUE);
                    s->local = "ink:demo/2";
                    std::wstring html(demo);
                    html.replace(html.find(L"__PAGE__"),8,L"2");
                    return s->web->NavigateToString(html.c_str());
                } else if (!url.starts_with("https://") && !url.starts_with("http://")) return e->put_Cancel(TRUE);
                else s->local.clear();
                if (origin(url).empty() || !s->events.starting(url)) return e->put_Cancel(TRUE);
                e->get_NavigationId(&s->current);
                return S_OK;
            }).Get(),&token);
        if (FAILED(hr)) return hr;
        hr = web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [weak](ICoreWebView2* view, ICoreWebView2NavigationCompletedEventArgs* e) -> HRESULT {
                auto s = weak.lock();
                UINT64 id{}; e->get_NavigationId(&id);
                if (!s || s->current != id) return S_OK;
                BOOL success{}; e->get_IsSuccess(&success);
                if (!success) { s->events.error("网页加载失败，请检查网址和网络"); return S_OK; }
                LPWSTR source{};
                if (FAILED(view->get_Source(&source))) return E_FAIL;
                auto url = to_string(source); CoTaskMemFree(source);
                if (!s->local.empty()) url = s->local;
                s->events.loaded(url);
                return S_OK;
            }).Get(),&token);
        if (FAILED(hr)) return hr;
        hr = web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [weak](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* e) -> HRESULT {
                auto s = weak.lock();
                LPWSTR raw{};
                if (!s || FAILED(e->get_WebMessageAsJson(&raw))) return S_OK;
                auto json = to_string(raw); CoTaskMemFree(raw);
                if (json.size() < 65536) s->events.picked(json);
                return S_OK;
            }).Get(),&token);
        if (FAILED(hr)) return hr;
        c->put_Bounds(rect);
        return c->put_IsVisible(TRUE);
    }
};

void Browser::init(void* hwnd, Events events) {
    state = std::make_shared<State>();
    state->events = std::move(events);
    state->parent = HWND(hwnd);
    PWSTR path{};
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&path))) {
        state->events.error("无法打开本地应用目录"); return;
    }
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr,exe,MAX_PATH);
    auto dir = std::filesystem::path(path) / L"InkCollector" / std::filesystem::path(exe).stem();
    CoTaskMemFree(path);
    auto weak = std::weak_ptr(state);
    auto hr = CreateCoreWebView2EnvironmentWithOptions(nullptr,dir.c_str(),nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
        [weak](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
            auto s = weak.lock();
            if (!s) return S_OK;
            if (FAILED(result) || !env || FAILED(env->CreateCoreWebView2Controller(s->parent,
                Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [weak](HRESULT result, ICoreWebView2Controller* c) -> HRESULT {
                    auto s = weak.lock();
                    if (!s) return S_OK;
                    auto code = FAILED(result) ? result : c ? s->setup(c) : E_POINTER;
                    if (FAILED(code)) s->events.error(std::format("浏览器初始化失败 0x{:08X}",unsigned(code)));
                    else s->events.ready();
                    return S_OK;
                }).Get()))) s->events.error("无法启动浏览器，请检查 WebView2 运行时");
            return S_OK;
        }).Get());
    if (FAILED(hr)) state->events.error("请安装 Microsoft Edge WebView2 Runtime");
}

void Browser::bounds(int x,int y,int w,int h) {
    RECT r{x,y,x+w,y+h};
    if (!state || EqualRect(&r,&state->rect)) return;
    state->rect = r;
    if (state->controller) state->controller->put_Bounds(r);
}

void Browser::navigate(const std::string& address) {
    if (!state || !state->web) return;
    HRESULT hr{};
    if (origin(address) == exampleUrl) {
        state->local = address;
        std::wstring html(demo);
        html.replace(html.find(L"__PAGE__"),8,address == exampleUrl ? L"1" : L"2");
        hr = state->web->NavigateToString(html.c_str());
    } else {
        state->local.clear();
        hr = state->web->Navigate(to_hstring(address).c_str());
    }
    if (FAILED(hr)) state->events.error("无法打开网址");
}

void Browser::eval(const std::wstring& code, std::function<void(std::string)> done) {
    if (!state || !state->web) return;
    auto hr = state->web->ExecuteScript(code.c_str(),Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
        [weak=std::weak_ptr(state),done=std::move(done)](HRESULT result, LPCWSTR json) -> HRESULT {
            if (auto s=weak.lock()) done(SUCCEEDED(result) && json ? to_string(json) : "null");
            return S_OK;
        }).Get());
    if (FAILED(hr)) state->events.error("无法读取网页");
}

void Browser::run(const std::string& config, std::function<void(std::string)> done) {
    std::wstring code(script);
    code += L"("; code += to_hstring(config); code += L")";
    eval(code,std::move(done));
}
void Browser::stop() {
    if (state && state->web) { state->current=0; state->web->Stop(); }
}
void Browser::close() {
    if (state && state->controller) state->controller->Close();
    state.reset();
}
}
