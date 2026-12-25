#pragma once
#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>
#include <vector>

namespace agent {
using std::string, std::vector;
struct Config {
    string endpoint = "https://api.openai.com/v1/chat/completions", model = "gpt-4.1-mini", key;
    bool local = true;
    static Config environment();
    void completeEndpoint();
    void validate() const;
};
struct Task {
    string title;
    bool done = false;
};
struct Turn {
    string prompt, answer;
    vector<string> trace;
};
struct Chat {
    string endpoint, model;
    vector<Turn> turns;
    vector<Task> tasks;
    bool matches(const Config&) const;
};
using Progress = std::function<void(const string&)>;
// The transport publishes incremental text and returns a complete Chat Completions response.
using Transport = std::function<string(const Config&, const string&, std::stop_token, const Progress&)>;
string post(const Config&, const string&, std::stop_token, const Progress&);
// Run on a private copy. Only a completed turn may commit changes to the conversation.
Chat run(const Config&, Chat chat, string prompt, std::stop_token stop = {},
         Progress progress = {}, Transport transport = post, Progress onText = {});
string trim(const string&);
vector<Chat> load(const std::filesystem::path&);
void save(const std::filesystem::path&, const vector<Chat>&);
std::filesystem::path historyPath();
} // namespace agent
