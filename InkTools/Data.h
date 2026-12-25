#pragma once
#include "Workspace.h"
namespace studio {
using Row = vector<string>;
using Table = vector<Row>;
Table parseCsv(const string& text);
string csv(const Table& data);
string calculate(const Table& data, int row, int col);
} // namespace studio
