#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include "SystemTools.h"
#include <tlhelp32.h>
#include <psapi.h>
#include <winternl.h>
#include <algorithm>
#include <format>
#include <filesystem>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>
#include <thread>

namespace tools {
namespace {
using NtStatus=LONG;
constexpr NtStatus statusInfoLengthMismatch=static_cast<NtStatus>(0xC0000004u);
std::string imagePath(HANDLE handle) {
    if (!handle) return {};
    wchar_t path[32768]{};
    DWORD size=std::size(path);
    auto ok=QueryFullProcessImageNameW(handle,0,path,&size);
    return ok ? utf8(std::wstring(path,size)) : std::string{};
}

std::string processPath(DWORD pid) {
    auto handle=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    auto result=imagePath(handle);
    if (handle) CloseHandle(handle);
    return result;
}

std::string processLabel(DWORD pid, std::unordered_map<DWORD,std::string>& names) {
    if (auto found=names.find(pid); found!=names.end()) return found->second;
    std::string result;
    auto handle=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (handle) {
        wchar_t name[MAX_PATH]{};
        DWORD size=std::size(name);
        if (QueryFullProcessImageNameW(handle,0,name,&size))
            result=utf8(std::filesystem::path(std::wstring(name,size)).filename().wstring());
        CloseHandle(handle);
    }
    if (result.empty()) result="未知进程";
    return names.emplace(pid,std::move(result)).first->second;
}

void value(TreeEntry& node,std::string label,std::string text) {
    if (!text.empty()) node.children.push_back({std::move(label),text,true,{},std::move(text)});
}

std::string stateName(DWORD state) {
    static constexpr const char* names[]={"","CLOSED","LISTENING","SYN-SENT","SYN-RECEIVED","ESTABLISHED",
        "FIN-WAIT-1","FIN-WAIT-2","CLOSE-WAIT","CLOSING","LAST-ACK","DELETE-TCB"};
    return state < std::size(names) ? names[state] : std::format("STATE {}",state);
}

std::string ipv4(DWORD address, WORD port) {
    IN_ADDR addr{address};
    char text[INET_ADDRSTRLEN]{};
    InetNtopA(AF_INET,&addr,text,std::size(text));
    return std::format("{}:{}",text,ntohs(port));
}

TreeEntry threadNode(const THREADENTRY32& thread) {
    TreeEntry node{std::format("TID {}",thread.th32ThreadID),std::to_string(thread.th32ThreadID)};
    value(node,"所有者 PID",std::to_string(thread.th32OwnerProcessID));
    value(node,"基准优先级",std::to_string(thread.tpBasePri));
    value(node,"线程标志",std::format("0x{:08X}",thread.dwFlags));
    return node;
}

template<class T>
bool snapshotNext(HANDLE snapshot,T& entry,BOOL(WINAPI* next)(HANDLE,T*)) { return next(snapshot,&entry)!=FALSE; }

using NtQuerySystemInformationFn=NtStatus(NTAPI*)(ULONG,PVOID,ULONG,PULONG);
struct HandleEntry {
    PVOID Object; ULONG_PTR ProcessId; ULONG_PTR Handle; ULONG GrantedAccess;
    USHORT CreatorBackTraceIndex; USHORT TypeIndex; ULONG HandleAttributes; ULONG Reserved;
};
struct HandleTable { ULONG_PTR Count; ULONG_PTR Reserved; HandleEntry Entries[1]; };

Inspection inspectHandleTable() {
    auto ntdll=GetModuleHandleW(L"ntdll.dll");
    auto system=reinterpret_cast<NtQuerySystemInformationFn>(GetProcAddress(ntdll,"NtQuerySystemInformation"));
    if (!system) return {{},"Windows 句柄接口不可用"};
    ULONG size=1<<20, needed=0;
    std::vector<unsigned char> buffer;
    NtStatus status{};
    for (int attempt=0;attempt<8;++attempt) {
        buffer.resize(size);
        status=system(64,buffer.data(),size,&needed);
        if (status>=0) break;
        if (needed>size) size=needed+65536;
        else size*=2;
    }
    if (status<0 || buffer.size()<sizeof(HandleTable)) return {{},"无法读取系统句柄表"};
    auto* table=reinterpret_cast<const HandleTable*>(buffer.data());
    TreeEntry root{std::format("内核句柄 ({} 个)",table->Count)};
    std::map<DWORD,TreeEntry> groups;
    std::unordered_map<DWORD,std::string> names;
    const auto limit=std::min<ULONG_PTR>(table->Count,10000);
    for (ULONG_PTR i=0;i<limit;++i) {
        const auto& source=table->Entries[i];
        DWORD pid=DWORD(source.ProcessId);
        if (!pid || pid==GetCurrentProcessId()) continue;
        auto& group=groups[pid];
        if (group.label.empty()) {
            group.label=std::format("{}   PID {}",processLabel(pid,names),pid);
            group.open=false;
        }
        auto type=std::format("Type #{}",source.TypeIndex);
        TreeEntry item{std::format("{}   0x{:X}",type,source.Handle),std::to_string(source.Handle),false};
        value(item,"对象类型",type); value(item,"进程 ID",std::to_string(pid));
        value(item,"访问权限",std::format("0x{:08X}",source.GrantedAccess));
        value(item,"属性",std::format("0x{:08X}",source.HandleAttributes));
        group.children.push_back(std::move(item));
    }
    for (auto& [pid,group]:groups) {
        group.label+=std::format("   ({} 个)",group.children.size());
        root.children.push_back(std::move(group));
    }
    if (root.children.empty()) root.children.push_back({"没有可访问的句柄。可能需要管理员权限。"});
    root.detail=(table->Count>limit?"已限制为前 10000 个":"按进程分组")+std::string(" · 类型名称和对象名称未读取");
    return {std::move(root)};
}
}

Inspection inspectProcesses() {
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if (snapshot==INVALID_HANDLE_VALUE) return {{},"无法枚举进程"};
    struct Close { HANDLE value; ~Close(){CloseHandle(value);} } close{snapshot};
    std::unordered_map<DWORD,std::vector<THREADENTRY32>> threads;
    auto threadSnapshot=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);
    if (threadSnapshot!=INVALID_HANDLE_VALUE) {
        THREADENTRY32 entry{sizeof(entry)};
        if (Thread32First(threadSnapshot,&entry)) do { threads[entry.th32OwnerProcessID].push_back(entry); }
        while (Thread32Next(threadSnapshot,&entry));
        CloseHandle(threadSnapshot);
    }
    TreeEntry root{"进程与线程"};
    PROCESSENTRY32 entry{sizeof(entry)};
    size_t count=0;
    if (!Process32First(snapshot,&entry)) return {{},"无法读取进程列表"};
    do {
        if (++count>4096) break;
        std::wstring image(entry.szExeFile);
        TreeEntry process{utf8(image)+std::format("   PID {}",entry.th32ProcessID),std::to_string(entry.th32ProcessID),false};
        value(process,"进程 ID",std::to_string(entry.th32ProcessID));
        value(process,"父进程 ID",std::to_string(entry.th32ParentProcessID));
        value(process,"线程数",std::to_string(entry.cntThreads));
        value(process,"优先级",std::to_string(entry.pcPriClassBase));
        value(process,"路径",processPath(entry.th32ProcessID));
        auto& list=threads[entry.th32ProcessID];
        TreeEntry group{std::format("线程 ({})",list.size()),{},false};
        for (auto& thread:list) group.children.push_back(threadNode(thread));
        process.children.push_back(std::move(group));
        root.children.push_back(std::move(process));
    } while (Process32Next(snapshot,&entry));
    root.label+=std::format(" ({})",root.children.size());
    root.detail="Toolhelp32 · 进程与线程实时快照";
    return {std::move(root)};
}

Inspection inspectKernelHandles() { return inspectHandleTable(); }

namespace {
std::string commandLine(HANDLE process) {
    // ProcessCommandLineInformation returns a UNICODE_STRING in the caller's buffer.
    using Query=NTSTATUS(NTAPI*)(HANDLE,ULONG,PVOID,ULONG,PULONG);
    static auto query=reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQueryInformationProcess"));
    if (!query || !process) return {};
    ULONG size{};
    query(process,60,nullptr,0,&size);
    if (size<sizeof(UNICODE_STRING) || size>131072) return {};
    std::vector<BYTE> buffer(size);
    if (query(process,60,buffer.data(),size,&size)<0) return {};
    auto& line=*reinterpret_cast<const UNICODE_STRING*>(buffer.data());
    auto offset=uintptr_t(line.Buffer)-uintptr_t(buffer.data());
    if (offset>buffer.size() || line.Length>buffer.size()-offset || line.Length%2) return {};
    return utf8(std::wstring_view(line.Buffer,line.Length/sizeof(wchar_t)));
}

uint64_t ticks(FILETIME t) {return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;}
struct ProcessSample {
    DWORD parent{};
    HANDLE handle{};
    uint64_t created{},cpu{},start{};
    TreeEntry node;
    std::vector<DWORD> children;
    bool visited=false;
    ~ProcessSample(){if (handle) CloseHandle(handle);}
};
}

Inspection inspectProcessTree() {
    auto snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if (snapshot==INVALID_HANDLE_VALUE) return {{},"无法枚举进程"};
    std::map<DWORD,ProcessSample> samples;
    PROCESSENTRY32W entry{sizeof(entry)};
    if (Process32FirstW(snapshot,&entry)) do {
        auto pid=entry.th32ProcessID;
        if (!pid) continue;
        auto& p=samples[pid];
        p.parent=entry.th32ParentProcessID;
        p.node={std::format("{}   PID {}",utf8(entry.szExeFile),pid),std::to_string(pid)};
        TreeEntry info{"进程详情",{},false};
        value(info,"父进程 ID",std::to_string(p.parent));
        value(info,"线程数",std::to_string(entry.cntThreads));
        p.node.children.push_back(std::move(info));
        p.handle=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        FILETIME created,exit,kernel,user;
        if (p.handle && GetProcessTimes(p.handle,&created,&exit,&kernel,&user)) {
            p.created=ticks(created); p.cpu=ticks(kernel)+ticks(user); p.start=GetTickCount64();
        }
    } while (Process32NextW(snapshot,&entry));
    CloseHandle(snapshot);
    if (samples.empty()) return {{},"无法读取进程列表"};
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    auto cores=std::max(1UL,GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    std::vector<DWORD> roots;
    for (auto& [pid,p]:samples) {
        auto& info=p.node.children.front();
        auto path=imagePath(p.handle),args=commandLine(p.handle);
        value(info,"文件路径",path.empty()?"不可用":path);
        value(info,"启动命令行",args.empty()?"不可用":args);
        std::string cpu="不可用",memory="不可用";
        if (p.handle) {
            FILETIME created,exit,kernel,user;
            if (p.created && GetProcessTimes(p.handle,&created,&exit,&kernel,&user)) {
                double elapsed=double(GetTickCount64()-p.start)*10000*cores;
                if (elapsed>0) cpu=std::format("{:.1f}%",std::min(100.,(ticks(kernel)+ticks(user)-p.cpu)*100./elapsed));
            }
            PROCESS_MEMORY_COUNTERS_EX counters{sizeof(counters)};
            if (GetProcessMemoryInfo(p.handle,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),sizeof(counters))) {
                memory=std::format("{:.1f} MiB",counters.WorkingSetSize/1048576.);
                value(info,"专用提交",std::format("{:.1f} MiB",counters.PrivateUsage/1048576.));
            }
            DWORD handles{};
            if (GetProcessHandleCount(p.handle,&handles)) value(info,"句柄数",std::to_string(handles));
            IO_COUNTERS io{};
            if (GetProcessIoCounters(p.handle,&io)) value(info,"累计 I/O",std::format("读 {:.1f} MiB   写 {:.1f} MiB",io.ReadTransferCount/1048576.,io.WriteTransferCount/1048576.));
        }
        value(info,"CPU",cpu); value(info,"工作集",memory);
        p.node.detail=std::format("CPU {}   {}",cpu,memory);
        auto parent=samples.find(p.parent);
        if (parent!=samples.end() && pid!=p.parent && !(p.created && parent->second.created>p.created))
            parent->second.children.push_back(pid);
        else {
            if (p.parent) info.detail="父进程已退出或不可用";
            roots.push_back(pid);
        }
    }
    TreeEntry root{std::format("进程树 ({})",samples.size())};
    auto build=[&](auto& self,DWORD pid,int depth)->TreeEntry {
        auto& p=samples.at(pid);
        p.visited=true;
        auto node=std::move(p.node);
        node.open=depth<2 && !p.children.empty();
        if (depth<64) for (auto child:p.children) if (!samples.at(child).visited)
            node.children.push_back(self(self,child,depth+1));
        return node;
    };
    for (auto pid:roots) root.children.push_back(build(build,pid,0));
    // A disappearing parent or an inaccessible creation time can leave a cycle.
    for (auto& [pid,p]:samples) if (!p.visited) root.children.push_back(build(build,pid,0));
    return {std::move(root)};
}

Inspection inspectPorts() {
    TreeEntry root{"端口与连接"};
    // Toolhelp also lists system processes that cannot be opened for path queries.
    std::unordered_map<DWORD,std::string> names{{0,"无所属进程"},{4,"System"}};
    auto snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if (snapshot!=INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W entry{sizeof(entry)};
        if (Process32FirstW(snapshot,&entry)) do {
            if (entry.szExeFile[0]) names.try_emplace(entry.th32ProcessID,utf8(entry.szExeFile));
        } while (Process32NextW(snapshot,&entry));
        CloseHandle(snapshot);
    }
    ULONG size=0;
    GetExtendedTcpTable(nullptr,&size,FALSE,AF_INET,TCP_TABLE_OWNER_PID_ALL,0);
    std::vector<unsigned char> tcp(size);
    if (size && GetExtendedTcpTable(tcp.data(),&size,FALSE,AF_INET,TCP_TABLE_OWNER_PID_ALL,0)==NO_ERROR) {
        auto* table=reinterpret_cast<MIB_TCPTABLE_OWNER_PID*>(tcp.data());
        TreeEntry group{std::format("TCP IPv4 ({})",table->dwNumEntries),{},false};
        for (DWORD i=0;i<table->dwNumEntries;++i) {
            auto& row=table->table[i];
            auto process=processLabel(row.dwOwningPid,names);
            TreeEntry item{std::format("{}   PID {}   {} → {}   {}",process,row.dwOwningPid,ipv4(row.dwLocalAddr,row.dwLocalPort),
                ipv4(row.dwRemoteAddr,row.dwRemotePort),stateName(row.dwState)),
                std::to_string(row.dwOwningPid),false};
            value(item,"协议","TCP IPv4"); value(item,"本地地址",ipv4(row.dwLocalAddr,row.dwLocalPort));
            value(item,"远端地址",ipv4(row.dwRemoteAddr,row.dwRemotePort)); value(item,"状态",stateName(row.dwState));
            value(item,"进程",process); value(item,"进程 ID",std::to_string(row.dwOwningPid)); group.children.push_back(std::move(item));
        }
        root.children.push_back(std::move(group));
    }
    size=0; GetExtendedUdpTable(nullptr,&size,FALSE,AF_INET,UDP_TABLE_OWNER_PID,0);
    std::vector<unsigned char> udp(size);
    if (size && GetExtendedUdpTable(udp.data(),&size,FALSE,AF_INET,UDP_TABLE_OWNER_PID,0)==NO_ERROR) {
        auto* table=reinterpret_cast<MIB_UDPTABLE_OWNER_PID*>(udp.data());
        TreeEntry group{std::format("UDP IPv4 ({})",table->dwNumEntries),{},false};
        for (DWORD i=0;i<table->dwNumEntries;++i) {
            auto& row=table->table[i];
            auto process=processLabel(row.dwOwningPid,names);
            TreeEntry item{std::format("{}   PID {}   {}",process,row.dwOwningPid,ipv4(row.dwLocalAddr,row.dwLocalPort)),
                std::to_string(row.dwOwningPid),false};
            value(item,"协议","UDP IPv4"); value(item,"本地地址",ipv4(row.dwLocalAddr,row.dwLocalPort));
            value(item,"进程",process); value(item,"进程 ID",std::to_string(row.dwOwningPid)); group.children.push_back(std::move(item));
        }
        root.children.push_back(std::move(group));
    }
    if (root.children.empty()) return {{},"无法读取 TCP/UDP 连接表"};
    root.detail="IPv4 · TCP 与 UDP · 实时快照";
    return {std::move(root)};
}
}
