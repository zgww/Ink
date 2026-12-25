#pragma once
#include <windows.h>
#include <string>

namespace tools {
class HejuPoll {
    ULONGLONG next=0;
public:
    bool due(ULONGLONG now) const { return next && now>=next; }
    void started(ULONGLONG now) { next=now+30ULL*60*1000; }
    void stop() { next=0; }
};

enum class KeyChange { cancelled, saved, removed };
KeyChange configureHeju(HWND owner);
bool hasHejuKey();
struct HejuBalance {
    std::wstring message;
    std::wstring badge;
};
HejuBalance queryHeju();
HejuBalance hejuBalance(const std::string& body);
// Caller owns the icon and releases it with DestroyIcon.
HICON hejuIcon(const std::wstring& badge,int size);
}
