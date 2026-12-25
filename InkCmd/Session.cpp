#include "Session.h"
#include <format>
#include <vector>

namespace cmd {
namespace {
void release(HANDLE& handle) {
    if (handle) CloseHandle(handle);
    handle = nullptr;
}
}

std::string Session::start(int cols, int rows) {
    close();
    HANDLE readEnd{}, writeEnd{};
    auto fail = [&](const char* stage, DWORD code) {
        release(readEnd); release(writeEnd); close();
        return std::format("{}失败 (0x{:08X})",stage,code);
    };
    if (!CreatePipe(&readEnd,&input,nullptr,0) || !CreatePipe(&output,&writeEnd,nullptr,0))
        return fail("创建管道",GetLastError());
    auto hr = CreatePseudoConsole({SHORT(cols),SHORT(rows)},readEnd,writeEnd,0,&console);
    release(readEnd); release(writeEnd);
    if (FAILED(hr)) return fail("创建伪控制台",hr);

    wchar_t system[MAX_PATH]{};
    auto n = GetSystemDirectoryW(system,MAX_PATH);
    if (!n || n>=MAX_PATH) return fail("定位系统目录",GetLastError());
    std::wstring path = std::wstring(system) + L"\\cmd.exe";
    std::wstring command = L"\"" + path + L"\" /D";
    SIZE_T bytes{};
    InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
    std::vector<unsigned char> buffer(bytes);
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    // Ignore a launching console's redirected stdin/stdout (e.g. CTest).
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    auto attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buffer.data());
    startup.lpAttributeList = attrs;
    if (!InitializeProcThreadAttributeList(attrs,1,0,&bytes)) return fail("初始化进程属性",GetLastError());
    PROCESS_INFORMATION info{};
    bool ok = UpdateProcThreadAttribute(attrs,0,PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
            console,sizeof(console),nullptr,nullptr) &&
        CreateProcessW(path.c_str(),command.data(),nullptr,nullptr,FALSE,EXTENDED_STARTUPINFO_PRESENT,
            nullptr,nullptr,&startup.StartupInfo,&info);
    DWORD error = GetLastError();
    DeleteProcThreadAttributeList(attrs);
    if (!ok) return fail("启动 CMD",error);
    CloseHandle(info.hThread);
    process = info.hProcess;
    stopping = false;
    reader = std::thread(&Session::readLoop,this);
    writer = std::thread(&Session::writeLoop,this);
    return {};
}

void Session::readLoop() {
    char buf[16384];
    DWORD n{};
    while (ReadFile(output,buf,sizeof(buf),&n,nullptr) && n) {
        std::unique_lock lock(mutex);
        wake.wait(lock,[&]{ return stopping || incoming.size() < 512*1024; });
        // Keep draining during ClosePseudoConsole, even on pre-24H2 Windows.
        if (incoming.size() < 1024*1024) incoming.append(buf,n);
    }
}

void Session::writeLoop() {
    for (;;) {
        std::string data;
        COORD size{};
        {
            std::unique_lock lock(mutex);
            wake.wait(lock,[&]{return stopping || requested.X || !outgoing.empty();});
            if (stopping) return;
            size=requested; requested={}; data.swap(outgoing);
        }
        if (size.X) ResizePseudoConsole(console,size);
        for (size_t pos=0; pos<data.size();) {
            DWORD n{};
            if (!WriteFile(input,data.data()+pos,DWORD(data.size()-pos),&n,nullptr) || !n) return;
            pos+=n;
        }
    }
}

bool Session::send(std::string_view bytes) {
    std::lock_guard lock(mutex);
    if (stopping || outgoing.size()+bytes.size()>128*1024) return false;
    outgoing.append(bytes);
    wake.notify_all();
    return true;
}

void Session::resize(int cols,int rows) {
    std::lock_guard lock(mutex);
    if (!stopping) { requested={SHORT(cols),SHORT(rows)}; wake.notify_all(); }
}

std::string Session::take() {
    std::lock_guard lock(mutex);
    std::string data;
    data.swap(incoming);
    if (!data.empty()) wake.notify_all();
    return data;
}

bool Session::exited(DWORD& code) const {
    return process && WaitForSingleObject(process,0)==WAIT_OBJECT_0 && GetExitCodeProcess(process,&code);
}

std::string Session::close() {
    {
        std::lock_guard lock(mutex);
        stopping=true;
        wake.notify_all();
    }
    if (writer.joinable()) {
        // A write may start just after the first cancellation request.
        do {
            CancelSynchronousIo(writer.native_handle());
        } while (WaitForSingleObject(writer.native_handle(),25)==WAIT_TIMEOUT);
        writer.join();
    }
    release(input);
    if (console) { ClosePseudoConsole(console); console=nullptr; }
    if (reader.joinable()) reader.join();
    release(output); release(process);
    outgoing.clear(); requested={};
    return take();
}
}
