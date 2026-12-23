#pragma once
#include "Capture.h"
#include <string>

namespace tools {
struct Recognition { std::string text, error; };
Recognition recognize(const snip::Pixels& image);
}
