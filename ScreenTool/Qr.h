#pragma once
#include "Capture.h"
#include <string>

namespace tools {
snip::Pixels makeQr(const std::string& text);
std::string readQr(const snip::Pixels& image);
}
