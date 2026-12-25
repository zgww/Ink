#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace tools {

struct SshProfile {
    std::string name;
    std::string host;
    std::string user;
    int port = 22;
    std::string jumpHost;
    std::string jumpUser;
    int jumpPort = 22;
    std::string remotePath = "/";
};

struct SshFile {
    std::string name;
    std::string path;
    bool directory = false;
    uint64_t size = 0;
};

struct SshTransferResult {
    bool ok = false;
    std::string output;
};

std::string serializeSshProfile(const SshProfile& profile);
bool parseSshProfile(const std::string& text, SshProfile& profile);
bool saveSshPassword(int64_t id, const std::string& password, bool jump = false);
std::string loadSshPassword(int64_t id, bool jump = false);
void removeSshPasswords(int64_t id);

class SshSession {
    void* console = nullptr;
    void* input = nullptr;
    void* output = nullptr;
    void* process = nullptr;
    std::thread reader;
    std::mutex outputMutex;
    std::mutex inputMutex;
    std::mutex commandMutex;
    std::string outputText;
    size_t displayOffset = 0;
    std::vector<std::string> passwords;
    std::atomic_bool stopping = false;
    std::atomic_bool active = false;
    size_t passwordIndex = 0;
    std::string promptTail;

    bool startProcess(const std::wstring& command);
    void readLoop();
    bool writeRaw(const std::string& text);
    std::string outputSince(size_t offset) const;
public:
    SshSession() = default;
    ~SshSession();
    SshSession(const SshSession&) = delete;
    bool start(const SshProfile& profile, const std::string& password, const std::string& jumpPassword = {});
    bool startCommand(const std::wstring& command, const std::vector<std::string>& promptPasswords);
    void stop();
    bool running() const { return active && !stopping; }
    bool processSucceeded() const;
    bool send(const std::string& text);
    std::string pollOutput();
    std::string remoteCommand(const std::string& command, int timeoutMs = 10000);
    std::vector<SshFile> listRemote(const std::string& path, std::string& error);
};

SshTransferResult sshUpload(const SshProfile& profile, const std::string& password,
                            const std::string& jumpPassword, const std::string& local,
                            const std::string& remote);
SshTransferResult sshDownload(const SshProfile& profile, const std::string& password,
                              const std::string& jumpPassword, const std::string& remote,
                              const std::string& local);

}
