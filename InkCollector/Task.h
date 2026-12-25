#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace collector {
using Row = std::vector<std::string>;
using Table = std::vector<Row>;
inline constexpr char exampleUrl[] = "ink:demo";
struct Field {
    std::string name, css, attr = "text";
    bool operator==(const Field&) const = default;
};
struct Task {
    std::string url = exampleUrl, row, next;
    std::vector<Field> fields;
    int limit = 1;
    std::string json(const std::string& mode = "") const;
    static Task parse(const std::string& json);
    void apply(const std::string& mode, const std::string& result);
    std::string error() const;
    bool operator==(const Task&) const = default;
};
struct Page { Table rows; std::string next; };
Page parsePage(const std::string& json, size_t columns);
std::string origin(const std::string& address);
std::string csv(const Task& task, const Table& rows);
std::string jsonRows(const Task& task, const Table& rows);
void writeFile(const std::filesystem::path& path, const std::string& data);
Task loadTask(const std::filesystem::path& path);
}
