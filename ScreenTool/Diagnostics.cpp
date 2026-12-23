#include "Inspect.h"
#include <UIAutomation.h>
#include <wrl/client.h>
#include <restartmanager.h>
#include <shellscalingapi.h>
#include <algorithm>
#include <charconv>
#include <format>
#include <memory>

namespace tools {
namespace {
using Microsoft::WRL::ComPtr;
std::string singleLine(std::string text) {
    for (auto& c : text) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    return text;
}
void prop(TreeEntry& node, std::string name, std::string value) {
    if (!value.empty()) node.children.push_back({std::move(name),value,true,{},singleLine(value)});
}
std::string rectText(RECT r) {
    return std::format("{} × {}   ({}, {}) – ({}, {})",r.right-r.left,r.bottom-r.top,r.left,r.top,r.right,r.bottom);
}
std::string handle(HWND w) { return std::format("0x{:08X}",uintptr_t(w)); }
bool valid(HWND w, DWORD pid) {
    DWORD actual{};
    return w && GetWindowThreadProcessId(w,&actual) && actual == pid;
}
std::string message(DWORD code) {
    wchar_t* text = nullptr;
    auto n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                            nullptr, code, 0, reinterpret_cast<LPWSTR>(&text), 0, nullptr);
    if (!n) return {};
    while (n && iswspace(text[n-1])) --n;
    auto result = utf8({text,n});
    LocalFree(text);
    return result;
}
const char* symbol(DWORD code) {
    switch (code) {
#define NAME(c) case DWORD(c): return #c
    NAME(ERROR_SUCCESS); NAME(ERROR_INVALID_FUNCTION); NAME(ERROR_FILE_NOT_FOUND); NAME(ERROR_PATH_NOT_FOUND);
    NAME(ERROR_ACCESS_DENIED); NAME(ERROR_INVALID_HANDLE); NAME(ERROR_NOT_ENOUGH_MEMORY); NAME(ERROR_INVALID_DATA);
    NAME(ERROR_OUTOFMEMORY); NAME(ERROR_INVALID_DRIVE); NAME(ERROR_NO_MORE_FILES); NAME(ERROR_WRITE_PROTECT);
    NAME(ERROR_NOT_READY); NAME(ERROR_CRC); NAME(ERROR_GEN_FAILURE); NAME(ERROR_SHARING_VIOLATION);
    NAME(ERROR_LOCK_VIOLATION); NAME(ERROR_NOT_SUPPORTED); NAME(ERROR_BAD_NETPATH); NAME(ERROR_FILE_EXISTS);
    NAME(ERROR_INVALID_PARAMETER); NAME(ERROR_BROKEN_PIPE); NAME(ERROR_DISK_FULL); NAME(ERROR_INSUFFICIENT_BUFFER);
    NAME(ERROR_INVALID_NAME); NAME(ERROR_MOD_NOT_FOUND); NAME(ERROR_PROC_NOT_FOUND); NAME(ERROR_DIR_NOT_EMPTY);
    NAME(ERROR_ALREADY_EXISTS); NAME(ERROR_BAD_EXE_FORMAT); NAME(ERROR_FILENAME_EXCED_RANGE); NAME(ERROR_MORE_DATA);
    NAME(ERROR_NO_MORE_ITEMS); NAME(ERROR_OPERATION_ABORTED); NAME(ERROR_IO_PENDING); NAME(ERROR_NOT_FOUND);
    NAME(ERROR_CANCELLED); NAME(ERROR_TIMEOUT); NAME(ERROR_PRIVILEGE_NOT_HELD); NAME(ERROR_INVALID_WINDOW_HANDLE);
    NAME(E_FAIL); NAME(E_ABORT); NAME(E_ACCESSDENIED); NAME(E_HANDLE); NAME(E_INVALIDARG); NAME(E_NOINTERFACE);
    NAME(E_NOTIMPL); NAME(E_OUTOFMEMORY); NAME(E_POINTER); NAME(E_UNEXPECTED); NAME(REGDB_E_CLASSNOTREG);
    NAME(CO_E_NOTINITIALIZED); NAME(RPC_E_CHANGED_MODE); NAME(DISP_E_TYPEMISMATCH); NAME(DXGI_ERROR_DEVICE_REMOVED);
#undef NAME
    default: return "";
    }
}
}

Inspection inspectError(const std::string& input) {
    std::string_view s(input);
    while (!s.empty() && isspace((unsigned char)s.front())) s.remove_prefix(1);
    while (!s.empty() && isspace((unsigned char)s.back())) s.remove_suffix(1);
    if (s.empty()) return {{},"请输入 Windows 错误码"};
    bool hex = s.starts_with("0x") || s.starts_with("0X");
    if (hex) s.remove_prefix(2);
    int64_t value{};
    auto [end,ec] = std::from_chars(s.data(),s.data()+s.size(),value,hex ? 16 : 10);
    if (ec != std::errc{} || end != s.data()+s.size() || value < INT32_MIN || value > UINT32_MAX || (hex && value < 0))
        return {{},"请输入 32 位十进制或 0x 开头的十六进制数"};
    DWORD code = DWORD(value);
    auto formatted = std::format("0x{:08X}",code);
    TreeEntry root{formatted,formatted};
    auto text = message(code);
    if (text.empty() && HRESULT_FACILITY(code) == FACILITY_WIN32) text = message(HRESULT_CODE(code));
    prop(root,"系统消息",text.empty() ? "未找到对应的系统消息" : text);
    prop(root,"符号名",symbol(code));
    prop(root,"无符号十进制",std::to_string(code));
    prop(root,"有符号十进制",std::to_string(LONG(code)));
    if (code <= 0xffff) prop(root,"HRESULT_FROM_WIN32",std::format("0x{:08X}",DWORD(HRESULT_FROM_WIN32(code))));
    else {
        prop(root,"HRESULT · Facility",std::to_string(HRESULT_FACILITY(code)));
        prop(root,"HRESULT · Code",std::to_string(HRESULT_CODE(code)));
        if (HRESULT_FACILITY(code) == FACILITY_WIN32) prop(root,"Win32 符号名",symbol(HRESULT_CODE(code)));
    }
    return {std::move(root)};
}

Inspection inspectProbe(HWND w, DWORD pid) {
    if (!valid(w,pid)) return {{},"目标窗口已关闭，请重新选择"};
    TreeEntry root{"HWND   " + handle(w),handle(w)};
    wchar_t cls[256]{},title[1024]{};
    GetClassNameW(w,cls,256);
    GetWindowTextW(w,title,1024);
    prop(root,"窗口类",utf8(cls)); prop(root,"窗口标题",utf8(title));
    prop(root,"进程 ID",std::to_string(pid));
    prop(root,"线程 ID",std::to_string(GetWindowThreadProcessId(w,nullptr)));
    RECT r{};
    if (GetWindowRect(w,&r)) prop(root,"窗口位置",rectText(r));
    if (GetClientRect(w,&r)) {
        MapWindowPoints(w,nullptr,reinterpret_cast<POINT*>(&r),2);
        prop(root,"客户区",rectText(r));
    }
    prop(root,"DPI",std::to_string(GetDpiForWindow(w)));
    prop(root,"窗口样式",std::format("0x{:08X}",DWORD(GetWindowLongW(w,GWL_STYLE))));
    prop(root,"扩展样式",std::format("0x{:08X}",DWORD(GetWindowLongW(w,GWL_EXSTYLE))));
    prop(root,"父窗口",handle(GetAncestor(w,GA_PARENT)));
    prop(root,"根窗口",handle(GetAncestor(w,GA_ROOT)));
    prop(root,"状态",std::string(IsWindowVisible(w)?"可见":"隐藏") + (IsWindowEnabled(w)?" · 可用":" · 禁用") + (topmost(w)?" · 置顶":""));
    return {std::move(root)};
}

Inspection inspectDisplays() {
    TreeEntry root{"显示器"};
    EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR mon,HDC,LPRECT,LPARAM p)->BOOL {
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(mon,&info)) return TRUE;
        DISPLAY_DEVICEW device{sizeof(device)};
        EnumDisplayDevicesW(info.szDevice,0,&device,0);
        TreeEntry node{utf8(info.szDevice) + ((info.dwFlags & MONITORINFOF_PRIMARY) ? "   主显示器" : "")};
        prop(node,"设备名称",utf8(device.DeviceString));
        prop(node,"分辨率与位置",rectText(info.rcMonitor));
        prop(node,"工作区",rectText(info.rcWork));
        DEVMODEW dm{};
        dm.dmSize = sizeof(dm);
        if (EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&dm)) {
            prop(node,"刷新率",std::format("{} Hz",dm.dmDisplayFrequency));
            prop(node,"颜色深度",std::format("{} bpp",dm.dmBitsPerPel));
            prop(node,"旋转",std::format("{}°",dm.dmDisplayOrientation * 90));
        }
        UINT x{},y{};
        if (SUCCEEDED(GetDpiForMonitor(mon,MDT_EFFECTIVE_DPI,&x,&y)))
            prop(node,"缩放与 DPI",std::format("{}%   {} × {} DPI",MulDiv(x,100,96),x,y));
        reinterpret_cast<TreeEntry*>(p)->children.push_back(std::move(node));
        return TRUE;
    },LPARAM(&root));
    if (root.children.empty()) return {{},"未能获取显示器信息"};
    root.label += std::format(" ({})",root.children.size());
    return {std::move(root)};
}

namespace {
struct AutomationClient {
    HRESULT init = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    ComPtr<IUIAutomation> api;
    AutomationClient() {
        if (FAILED(init) || FAILED(CoCreateInstance(CLSID_CUIAutomation8,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&api)))) return;
        ComPtr<IUIAutomation2> settings;
        if (SUCCEEDED(api.As(&settings))) { settings->put_ConnectionTimeout(1500); settings->put_TransactionTimeout(1500); }
    }
    ~AutomationClient() { api.Reset(); if (SUCCEEDED(init)) CoUninitialize(); }
};
}

RECT automationBounds(POINT point) {
    AutomationClient client;
    ComPtr<IUIAutomationElement> hit;
    RECT bounds{};
    if (client.api && SUCCEEDED(client.api->ElementFromPoint(point,&hit)) && hit &&
        SUCCEEDED(hit->get_CurrentBoundingRectangle(&bounds)) && PtInRect(&bounds,point)) return bounds;
    return {};
}

Inspection inspectAutomation(HWND w, DWORD pid, std::optional<POINT> point) {
    if (!valid(w,pid)) return {{},"目标窗口已关闭，请重新选择"};
    auto top = GetAncestor(w,GA_ROOT);
    AutomationClient client;
    auto& api = client.api;
    ComPtr<IUIAutomationTreeWalker> walker;
    ComPtr<IUIAutomationCacheRequest> cache;
    ComPtr<IUIAutomationElement> root,hit;
    if (!api || FAILED(api->get_ControlViewWalker(&walker)) || FAILED(api->CreateCacheRequest(&cache)))
        return {{},"UI Automation 不可用"};
    for (auto id : {UIA_NamePropertyId,UIA_AutomationIdPropertyId,UIA_ClassNamePropertyId,UIA_FrameworkIdPropertyId,
                    UIA_LocalizedControlTypePropertyId,UIA_IsEnabledPropertyId,UIA_IsOffscreenPropertyId,
                    UIA_IsPasswordPropertyId,UIA_BoundingRectanglePropertyId,UIA_ControlTypePropertyId,
                    UIA_NativeWindowHandlePropertyId,UIA_ProcessIdPropertyId}) cache->AddProperty(id);
    if (point && WindowFromPoint(*point)==w)
        api->ElementFromPointBuildCache(*point,cache.Get(),&hit);
    if (!hit && (point || w!=top)) api->ElementFromHandleBuildCache(w,cache.Get(),&hit);
    if (!top || FAILED(api->ElementFromHandleBuildCache(top,cache.Get(),&root)) || !root)
        return {{},"无法访问此窗口的控件"};
    size_t count = 0;
    const auto deadline = GetTickCount64()+8000;
    bool partial = false, located = false;
    auto describe = [&](IUIAutomationElement* element,int depth,bool picked) {
        auto stringProp = [&](auto get) {
            BSTR str{};
            (element->*get)(&str);
            std::string value = str ? utf8(str) : "";
            SysFreeString(str);
            return singleLine(value);
        };
        BOOL secret{},enabled{},offscreen{};
        element->get_CachedIsPassword(&secret);
        auto name = secret ? "" : stringProp(&IUIAutomationElement::get_CachedName);
        auto type = stringProp(&IUIAutomationElement::get_CachedLocalizedControlType);
        TreeEntry node{(type.empty()?"控件":type) + "   " + name,name,picked || depth < 2};
        node.located = picked;
        TreeEntry properties{"属性",{},picked};
        CONTROLTYPEID id{};
        if (SUCCEEDED(element->get_CachedControlType(&id))) prop(properties,"ControlType",std::to_string(id));
        prop(properties,"Name",name);
        prop(properties,"AutomationId",stringProp(&IUIAutomationElement::get_CachedAutomationId));
        prop(properties,"ClassName",stringProp(&IUIAutomationElement::get_CachedClassName));
        prop(properties,"FrameworkId",stringProp(&IUIAutomationElement::get_CachedFrameworkId));
        UIA_HWND native{};
        int process{};
        if (SUCCEEDED(element->get_CachedProcessId(&process))) prop(properties,"ProcessId",std::to_string(process));
        if (SUCCEEDED(element->get_CachedNativeWindowHandle(&native)) && native)
            prop(properties,"NativeWindowHandle",handle(HWND(native)));
        RECT rect{};
        if (SUCCEEDED(element->get_CachedBoundingRectangle(&rect))) prop(properties,"BoundingRectangle",rectText(rect));
        if (SUCCEEDED(element->get_CachedIsEnabled(&enabled))) prop(properties,"IsEnabled",enabled?"true":"false");
        if (SUCCEEDED(element->get_CachedIsOffscreen(&offscreen))) prop(properties,"IsOffscreen",offscreen?"true":"false");
        if (picked) {
            node.detail="准星定位";
            if (!secret) {
                auto window=inspectProbe(w,pid);
                if (window.error.empty()) {
                    window.root.label="窗口探针 · "+window.root.label;
                    window.root.open=false;
                    node.children.push_back(std::move(window.root));
                }
            }
        }
        node.children.push_back(std::move(properties));
        return node;
    };
    auto build = [&](auto& self, IUIAutomationElement* element, int depth) -> TreeEntry {
        ++count;
        BOOL same{};
        if (hit && !located) api->CompareElements(element,hit.Get(),&same);
        if (same) located=true;
        auto node=describe(element,depth,same!=FALSE);
        if (depth >= 48 || count >= 3000 || GetTickCount64() >= deadline) { partial = true; return node; }
        ComPtr<IUIAutomationElement> child;
        HRESULT hr = walker->GetFirstChildElementBuildCache(element,cache.Get(),&child);
        while (SUCCEEDED(hr) && child) {
            bool searching=hit && !located;
            node.children.push_back(self(self,child.Get(),depth+1));
            if (searching && located) node.open=true;
            if (partial || GetTickCount64() >= deadline) { partial = true; break; }
            ComPtr<IUIAutomationElement> next;
            hr = walker->GetNextSiblingElementBuildCache(child.Get(),cache.Get(),&next);
            child = std::move(next);
        }
        if (FAILED(hr)) node.children.push_back({"部分控件无法读取"});
        return node;
    };
    auto tree = build(build,root.Get(),0);
    if (!valid(w,pid) || GetAncestor(w,GA_ROOT)!=top) return {{},"目标窗口已关闭，请重新选择"};
    // Raw UIA elements may be absent from the control view, or fall beyond the walk limit.
    if (hit && !located) {
        auto picked=describe(hit.Get(),1,true);
        picked.detail="准星定位 · 独立快照";
        tree.children.insert(tree.children.begin(),std::move(picked));
    }
    tree.detail = std::format("{} 个控件{}",count,partial?" · 部分结果":"");
    if (tree.located) tree.detail+=" · 准星定位";
    return {std::move(tree)};
}

Inspection inspectLocks(const std::filesystem::path& path) {
    DWORD session{};
    WCHAR key[CCH_RM_SESSION_KEY+1]{};
    DWORD err = RmStartSession(&session,0,key);
    if (err) return {{},"无法启动重启管理器：" + message(err)};
    struct End { DWORD id; ~End(){ RmEndSession(id); } } end{session};
    LPCWSTR file = path.c_str();
    err = RmRegisterResources(session,1,&file,0,nullptr,0,nullptr);
    UINT needed{}, count{};
    DWORD reason{};
    std::vector<RM_PROCESS_INFO> users;
    if (!err) for (int i=0;i<5;++i) {
        count = UINT(users.size());
        err = RmGetList(session,&needed,&count,users.data(),&reason);
        if (err != ERROR_MORE_DATA) break;
        users.resize(needed);
    }
    if (err) return {{},"查询失败：" + message(err)};
    TreeEntry root{utf8(path.filename().wstring()) + std::format("   ({} 个进程)",count),utf8(path.wstring())};
    if (!count) root.children.push_back({"重启管理器未报告占用进程"});
    for (UINT i=0;i<count;++i) {
        auto& user = users[i];
        DWORD pid = user.Process.dwProcessId;
        TreeEntry node{utf8(user.strAppName) + std::format("   PID {}",pid),std::to_string(pid)};
        prop(node,"进程 ID",std::to_string(pid));
        prop(node,"服务",utf8(user.strServiceShortName));
        prop(node,"会话 ID",std::to_string(user.TSSessionId));
        root.children.push_back(std::move(node));
    }
    return {std::move(root)};
}
}
