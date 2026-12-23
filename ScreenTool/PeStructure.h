#pragma once
#include <pe-parse/parse.h>
#include "Inspect.h"
#include <span>

namespace tools {
Inspection peStructure(peparse::parsed_pe& image, std::span<const uint8_t> bytes, TreeEntry root);
Inspection peResources(peparse::parsed_pe& image, TreeEntry root);
}
