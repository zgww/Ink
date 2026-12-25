#pragma once
#include "Workspace.h"
namespace studio {
struct SvgDocument {
    virtual ~SvgDocument() = default;
    virtual string svgText() = 0;
};
// Draw once, either to an Ink canvas or a standalone SVG.
struct VectorArt {
    Canvas* canvas;
    string xml;
    VectorArt(Canvas* c, float w, float h);
    void rect(float x, float y, float w, float h, int color, float r = 0);
    void text(float x, float y, const string& s, int color = ink, float size = 14, float limit = 0);
    void segment(float x, float y, float xx, float yy, int color, float width = 1);
    void path(const vector<Vec2>& points, int color, float width = 0);
    void curve(float x, float y, float xx, float yy, int color, float width);
    string svg() const { return xml + "</svg>\n"; }
};
inline constexpr int hues[] = {0xff3266da, 0xff088775, 0xffd27a20, 0xff8951c8,
                               0xffc84268, 0xff1388ba, 0xff66762e, 0xff465571};
} // namespace studio
