#pragma once
#include "Workspace.h"
#include <array>

namespace studio::tasks {
constexpr int stages = 4, done = stages - 1;
struct Card {
    string title, notes, owner, tag, due;
    int priority = 1;
    bool archived = false;
    bool operator==(const Card&) const = default;
};
using Board = std::array<vector<Card>, stages>;
enum class Filter { All, High, Today, Late };
bool matches(const Card& card, int stage, Filter filter, const string& date, const string& query);
string localDate(int offset = 0);
void validate(const Card& card);
// The insertion position is measured before removing the source card.
void moveCard(Board& board, int from, int index, int to, int position);
string encode(const Board& board);
Board decode(const string& json);
} // namespace studio::tasks
