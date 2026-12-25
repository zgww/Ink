#pragma once
#include <string>
#include <vector>
#include <cstdint>

struct sqlite3;
namespace tools {
enum class Page { todo, notes, ocr, color, history, pin, launch, settings, dependencies, handles, pe,
                  probe, automation, resources, errors, locks, displays, record, live, qr, inspector,
                   processes, kernelHandles, ports, server, markdown, metadata, processTree, portable, communication, ssh };
struct Item {
    int64_t id = 0;
    std::string text;
    bool marked = false;
    int format = 0;
    std::string detail;
};

class Store {
    sqlite3* db = nullptr;
public:
    Store() = default;
    Store(const Store&) = delete;
    ~Store();
    bool open(const wchar_t* path);
    std::vector<Item> list(Page page) const;
    int64_t add(Page page, const std::string& text, int format = 0, const std::string& blob = {});
    bool update(const Item& item);
    bool updateConfig(const Item& item, int format, const std::string& blob);
    bool remove(int64_t id);
    bool clear(Page page);
    std::string payload(int64_t id) const;
    bool recording() const;
    bool setRecording(bool on);
};
}
