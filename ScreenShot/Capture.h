#pragma once
#include <windows.h>
#include <cstdint>
#include <vector>

namespace snip {
// Top-down, opaque BGRA. All rectangles use exclusive right and bottom edges.
struct Pixels {
    int width = 0, height = 0;
    std::vector<uint32_t> data;
    POINT origin{};

    static Pixels grab(RECT desktop);
    Pixels crop(RECT region) const;
    bool copy(HWND owner) const;
    bool save(const wchar_t* path) const;
};
}
