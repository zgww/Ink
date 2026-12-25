#pragma once
#include "Inspect.h"

namespace tools {
struct MetadataField {
    std::string key, label, text;
    size_t chunk=0;
};

struct ImageMetadata {
    std::filesystem::path path;
    std::filesystem::file_time_type modified{};
    uintmax_t bytes=0;
    unsigned width=0,height=0;
    std::string format;
    std::vector<MetadataField> fields;
    struct Preview { unsigned width=0,height=0; std::vector<unsigned char> rgba; } preview;
    Inspection properties;
};

bool imageExtension(const std::filesystem::path& path);
ImageMetadata readMetadata(const std::filesystem::path& path);
std::string writeMetadata(const ImageMetadata& original,const std::vector<std::string>& edits,
                          const std::filesystem::path& destination);
}
