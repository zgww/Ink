#pragma once
#include "Agent.h"
#include <string_view>

namespace agent {
// Feed raw HTTP bytes; a network read may end anywhere, including inside a UTF-8 character.
class CompletionStream {
    struct Call { string id, name, arguments; };
    vector<Call> calls;
    Progress onText;
    string line, data, text, reason, json;
    size_t bytes = 0;
    bool detected = false, plain = false, afterCR = false, done = false;
    void readLine();
    void dispatch();
  public:
    explicit CompletionStream(Progress publish) : onText(std::move(publish)) {}
    bool push(std::string_view chunk);
    string finish();
};
} // namespace agent
