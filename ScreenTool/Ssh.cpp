#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincred.h>
#include "Ssh.h"
#include "Desktop.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <format>
#include <sstream>

namespace tools {
namespace {
constexpr wchar_t credentialPrefix[] = L"ScreenTool/SSH/";
constexpr char beginMarker[] = "__SCREENTOOL_BEGIN__";
constexpr char endMarker[] = "__SCREENTOOL_END__";

std::wstring credentialTarget(int64_t id, bool jump) {
    return std::format(L"{}{}{}", credentialPrefix, id, jump ? L"/jump" : L"");
}

std::string stripAnsi(std::string text) {
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\x1b') { out += text[i]; continue; }
        if (i + 1 < text.size() && text[i + 1] == '[') {
            i += 2;
            while (i < text.size() && (text[i] < '@' || text[i] > '~')) ++i;
        } else if (i + 1 < text.size()) ++i;
    }
    return out;
}

std::string shellQuote(const std::string& value) {
    std::string result = "'";
    for (char c : value) {
        if (c == '\'') result += "'\\''";
        else result += c;
    }
    return result + "'";
}

std::wstring winQuote(const std::string& value) {
    auto text = wide(value);
    std::wstring result = L"\"";
    for (wchar_t c : text) {
        if (c == L'\"') result += L"\\\"";
        else result += c;
    }
    return result + L"\"";
}

std::wstring endpoint(const SshProfile& profile) {
    return winQuote(profile.user + "@" + profile.host);
}

std::wstring commonOptions(const SshProfile& profile, const wchar_t* program) {
    std::wstring command = program;
    command += L" -o StrictHostKeyChecking=accept-new -o ServerAliveInterval=30 ";
    if (profile.jumpHost.empty()) return command;
    command += L"-J ";
    command += winQuote((profile.jumpUser.empty() ? profile.user : profile.jumpUser) + "@" + profile.jumpHost + ":" + std::to_string(profile.jumpPort));
    command += L" ";
    return command;
}

std::wstring sshCommand(const SshProfile& profile) {
    auto command = commonOptions(profile, L"ssh.exe");
    command += L"-tt -p " + std::to_wstring(profile.port) + L" ";
    command += endpoint(profile);
    return command;
}

std::wstring scpCommand(const SshProfile& profile, bool upload, const std::string& local, const std::string& remote) {
    auto command = commonOptions(profile, L"scp.exe");
    command += L"-P " + std::to_wstring(profile.port) + L" ";
    if (upload) {
        command += winQuote(local) + L" ";
        command += winQuote(profile.user + "@" + profile.host + ":" + remote);
    } else {
        command += winQuote(profile.user + "@" + profile.host + ":" + remote) + L" ";
        command += winQuote(local);
    }
    return command;
}

bool saveCredential(const std::wstring& target, const std::string& password) {
    auto value = wide(password);
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<PWSTR>(target.c_str());
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    credential.CredentialBlob = reinterpret_cast<PBYTE>(value.data());
    credential.CredentialBlobSize = DWORD(value.size() * sizeof(wchar_t));
    auto ok = CredWriteW(&credential, 0) != FALSE;
    if (!value.empty()) SecureZeroMemory(value.data(), value.size() * sizeof(wchar_t));
    return ok;
}

std::string readCredential(const std::wstring& target) {
    PCREDENTIALW value{};
    if (!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &value)) return {};
    std::string result;
    if (value->CredentialBlob && value->CredentialBlobSize % sizeof(wchar_t) == 0)
        result = utf8(std::wstring(reinterpret_cast<const wchar_t*>(value->CredentialBlob), value->CredentialBlobSize / sizeof(wchar_t)));
    if (value->CredentialBlob) SecureZeroMemory(value->CredentialBlob, value->CredentialBlobSize);
    CredFree(value);
    return result;
}

void appendArg(std::wstring& command, const std::wstring& value) {
    command += L" "; command += value;
}
}

std::string serializeSshProfile(const SshProfile& profile) {
    return std::format("{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}", profile.name, profile.host, profile.user,
        profile.port, profile.jumpHost, profile.jumpUser, profile.jumpPort, profile.remotePath);
}

bool parseSshProfile(const std::string& text, SshProfile& profile) {
    std::vector<std::string> values;
    size_t start = 0;
    while (start <= text.size()) {
        auto end = text.find('\t', start);
        values.push_back(text.substr(start, end == text.npos ? text.size() - start : end - start));
        if (end == text.npos) break;
        start = end + 1;
    }
    if (values.size() < 8) return false;
    profile = {};
    profile.name = values[0]; profile.host = values[1]; profile.user = values[2];
    try {
        profile.port = std::stoi(values[3]); profile.jumpHost = values[4]; profile.jumpUser = values[5];
        profile.jumpPort = std::stoi(values[6]); profile.remotePath = values[7];
    } catch (...) { return false; }
    return !profile.host.empty() && !profile.user.empty() && profile.port > 0 && profile.port < 65536;
}

bool saveSshPassword(int64_t id, const std::string& password, bool jump) {
    return id > 0 && !password.empty() && saveCredential(credentialTarget(id, jump), password);
}

std::string loadSshPassword(int64_t id, bool jump) {
    return id > 0 ? readCredential(credentialTarget(id, jump)) : std::string{};
}

void removeSshPasswords(int64_t id) {
    if (id <= 0) return;
    CredDeleteW(credentialTarget(id, false).c_str(), CRED_TYPE_GENERIC, 0);
    CredDeleteW(credentialTarget(id, true).c_str(), CRED_TYPE_GENERIC, 0);
}

SshSession::~SshSession() { stop(); }

bool SshSession::startProcess(const std::wstring& command) {
    HANDLE inputRead{}, outputWrite{};
    SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
    if (!CreatePipe(&inputRead, reinterpret_cast<HANDLE*>(&input), &security, 0) ||
        !CreatePipe(reinterpret_cast<HANDLE*>(&output), &outputWrite, &security, 0)) {
        if (inputRead) CloseHandle(inputRead);
        if (outputWrite) CloseHandle(outputWrite);
        return false;
    }
    SetHandleInformation(reinterpret_cast<HANDLE>(input), HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(reinterpret_cast<HANDLE>(output), HANDLE_FLAG_INHERIT, 0);
    COORD size{120, 40};
    if (FAILED(CreatePseudoConsole(size, inputRead, outputWrite, 0, reinterpret_cast<HPCON*>(&console)))) {
        CloseHandle(inputRead); CloseHandle(outputWrite); CloseHandle(reinterpret_cast<HANDLE>(input)); CloseHandle(reinterpret_cast<HANDLE>(output));
        input = output = nullptr;
        return false;
    }
    CloseHandle(inputRead); CloseHandle(outputWrite);

    SIZE_T bytes{};
    InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
    auto attributes = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(HeapAlloc(GetProcessHeap(), 0, bytes));
    if (!attributes || !InitializeProcThreadAttributeList(attributes, 1, 0, &bytes) ||
        !UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
            console, sizeof(HPCON), nullptr, nullptr)) {
        if (attributes) HeapFree(GetProcessHeap(), 0, attributes);
        stop();
        return false;
    }
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.lpAttributeList = attributes;
    PROCESS_INFORMATION info{};
    auto mutableCommand = command;
    bool created = CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, FALSE,
        EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT, nullptr, nullptr,
        &startup.StartupInfo, &info) != FALSE;
    DeleteProcThreadAttributeList(attributes);
    HeapFree(GetProcessHeap(), 0, attributes);
    if (!created) { stop(); return false; }
    CloseHandle(info.hThread);
    process = info.hProcess;
    stopping = false;
    active = true;
    reader = std::thread([this] { readLoop(); });
    return true;
}

bool SshSession::start(const SshProfile& profile, const std::string& password, const std::string& jumpPassword) {
    std::vector<std::string> promptPasswords;
    if (!jumpPassword.empty()) promptPasswords.push_back(jumpPassword);
    if (!password.empty()) promptPasswords.push_back(password);
    return startCommand(sshCommand(profile), promptPasswords);
}

bool SshSession::startCommand(const std::wstring& command, const std::vector<std::string>& promptPasswords) {
    stop();
    passwords = promptPasswords;
    passwordIndex = 0;
    promptTail.clear();
    return startProcess(command);
}

void SshSession::readLoop() {
    char buffer[8192];
    while (!stopping) {
        DWORD count{};
        if (!ReadFile(reinterpret_cast<HANDLE>(output), buffer, sizeof(buffer), &count, nullptr) || !count) break;
        {
            std::lock_guard lock(outputMutex);
            outputText.append(buffer, count);
            if (outputText.size() > 2 * 1024 * 1024) {
                auto trim = outputText.size() - 1024 * 1024;
                outputText.erase(0, trim);
                displayOffset = displayOffset > trim ? displayOffset - trim : 0;
            }
        }
        promptTail.append(buffer, count);
        if (promptTail.size()>512) promptTail.erase(0,promptTail.size()-512);
        auto lower = promptTail;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (lower.find("are you sure") != std::string::npos) { writeRaw("yes\r"); promptTail.clear(); }
        else if ((lower.find("password:") != std::string::npos || lower.find("passphrase") != std::string::npos) && passwordIndex < passwords.size()) {
            writeRaw(passwords[passwordIndex++] + "\r"); promptTail.clear();
        }
    }
    active = false;
}

bool SshSession::writeRaw(const std::string& text) {
    std::lock_guard lock(inputMutex);
    if (!input || stopping) return false;
    DWORD written{};
    return WriteFile(reinterpret_cast<HANDLE>(input), text.data(), DWORD(text.size()), &written, nullptr) && written == text.size();
}

bool SshSession::send(const std::string& text) {
    std::lock_guard lock(commandMutex);
    return writeRaw(text);
}

bool SshSession::processSucceeded() const {
    if (!process) return false;
    DWORD code=STILL_ACTIVE;
    if (!GetExitCodeProcess(reinterpret_cast<HANDLE>(process),&code)) return false;
    return code==0;
}

void SshSession::stop() {
    stopping = true;
    active = false;
    if (process) TerminateProcess(reinterpret_cast<HANDLE>(process), 0);
    if (input) { CloseHandle(reinterpret_cast<HANDLE>(input)); input = nullptr; }
    if (output) { CloseHandle(reinterpret_cast<HANDLE>(output)); output = nullptr; }
    if (reader.joinable()) reader.join();
    if (process) { WaitForSingleObject(reinterpret_cast<HANDLE>(process), 1000); CloseHandle(reinterpret_cast<HANDLE>(process)); process = nullptr; }
    if (console) { ClosePseudoConsole(reinterpret_cast<HPCON>(console)); console = nullptr; }
    passwords.clear();
    promptTail.clear();
}

std::string SshSession::pollOutput() {
    std::lock_guard lock(outputMutex);
    auto result = outputText.substr(displayOffset);
    displayOffset = outputText.size();
    return stripAnsi(result);
}

std::string SshSession::outputSince(size_t offset) const {
    std::lock_guard lock(const_cast<std::mutex&>(outputMutex));
    return outputText.substr(std::min(offset, outputText.size()));
}

std::string SshSession::remoteCommand(const std::string& command, int timeoutMs) {
    std::lock_guard commandLock(commandMutex);
    if (!running()) return {};
    size_t start{};
    {
        std::lock_guard lock(outputMutex);
        start = outputText.size();
    }
    auto line = std::format("printf '\\n{}\\n'; {}; printf '\\n{}\\n'\n", beginMarker, command, endMarker);
    if (!writeRaw(line)) return {};
    auto deadline = GetTickCount64() + timeoutMs;
    for (;;) {
        auto text = outputSince(start);
        auto begin = text.find(beginMarker);
        auto end = text.find(endMarker, begin == text.npos ? 0 : begin + sizeof(beginMarker) - 1);
        if (begin != text.npos && end != text.npos) {
            auto result = text.substr(begin + sizeof(beginMarker) - 1, end - begin - sizeof(beginMarker) + 1);
            return stripAnsi(result);
        }
        if (GetTickCount64() >= deadline || !running()) return {};
        Sleep(20);
    }
}

std::vector<SshFile> SshSession::listRemote(const std::string& path, std::string& error) {
    auto quoted = shellQuote(path.empty() ? "/" : path);
    auto output = remoteCommand(std::format("for f in {}/*; do [ -e \"$f\" ] || continue; if [ -d \"$f\" ]; then printf 'D\\t%s\\n' \"$f\"; else printf 'F\\t%s\\t%s\\n' \"$f\" \"$(wc -c < \"$f\")\"; fi; done", quoted));
    if (output.empty() && !running()) { error = "SSH 连接已断开"; return {}; }
    std::vector<SshFile> result;
    std::istringstream lines(output);
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.starts_with("D\t") && !line.starts_with("F\t")) continue;
        auto first = line.find('\t'), second = line.find('\t', first + 1);
        SshFile file;
        file.directory = line[0] == 'D';
        file.path = line.substr(first + 1, second == line.npos ? line.npos : second - first - 1);
        auto slash = file.path.find_last_of('/');
        file.name = slash == file.path.npos ? file.path : file.path.substr(slash + 1);
        if (second != line.npos) {
            try { file.size = std::stoull(line.substr(second + 1)); } catch (...) { file.size = 0; }
        }
        if (!file.name.empty() && file.name != "." && file.name != "..") result.push_back(std::move(file));
    }
    if (output.find("Permission denied") != output.npos) error = "没有权限读取远程目录";
    return result;
}

namespace {
SshTransferResult transfer(const std::wstring& command, const std::string& password, const std::string& jumpPassword) {
    SshSession session;
    std::vector<std::string> promptPasswords;
    if (!jumpPassword.empty()) promptPasswords.push_back(jumpPassword);
    if (!password.empty()) promptPasswords.push_back(password);
    if (!session.startCommand(command, promptPasswords)) return {false, "无法启动 scp.exe"};
    auto deadline = GetTickCount64() + 120000;
    while (session.running() && GetTickCount64() < deadline) Sleep(50);
    auto output = session.pollOutput();
    session.stop();
    return {session.processSucceeded(),
            stripAnsi(output)};
}
}

SshTransferResult sshUpload(const SshProfile& profile, const std::string& password, const std::string& jumpPassword,
                            const std::string& local, const std::string& remote) {
    return transfer(scpCommand(profile, true, local, remote), password, jumpPassword);
}

SshTransferResult sshDownload(const SshProfile& profile, const std::string& password, const std::string& jumpPassword,
                              const std::string& remote, const std::string& local) {
    return transfer(scpCommand(profile, false, local, remote), password, jumpPassword);
}
}
