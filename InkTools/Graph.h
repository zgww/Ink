#pragma once
#include "Workspace.h"
namespace studio {
struct Commit {
    string hash, author, date, refs, subject;
    vector<string> parents;
    int lane = 0;
    vector<std::pair<int, int>> edges;
};
void layoutGraph(vector<Commit>& commits);
} // namespace studio
