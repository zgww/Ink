#pragma once
#include "Workspace.h"
#include <atomic>
#include <array>

namespace studio::storage {
using Bytes = uint64_t;
struct Usage {
    Bytes logical = 0, allocated = 0;
    unsigned files = 0, folders = 0;
    Bytes size(bool physical) const { return physical ? allocated : logical; }
    void add(const Usage& other);
};

// Children are consecutive in the breadth-first index. Only store path components.
struct Entry {
    std::wstring name;
    int parent = -1;
    bool directory = false, shared = false, incomplete = false;
    int begin = 0, end = 0;
    Usage usage;
};
struct Progress {
    std::atomic<bool> cancel{false};
    std::atomic<unsigned> files{0}, folders{0};
    std::atomic<Bytes> bytes{0};
};
struct Report {
    Path root;
    vector<Entry> entries;
    std::map<std::wstring, Usage> types;
    std::array<vector<int>, 2> largest;
    unsigned errors = 0, links = 0, shared = 0;
    bool deduplicated = false;
    Path path(int index) const;
    string csvFor(const vector<int>& indices, bool byType) const;
};
Report scan(const Path& path, Progress& progress);
string human(Bytes bytes);
} // namespace studio::storage
