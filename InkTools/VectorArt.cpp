#include "VectorArt.h"
namespace studio {
namespace {
string rgb(int c) {
    return format("#{:06x}", c & 0xffffff);
}
string escapeXml(const string& s) {
    string out;
    for (unsigned char ch : s) {
        if (ch == '&')
            out += "&amp;";
        else if (ch == '<')
            out += "&lt;";
        else if (ch == '>')
            out += "&gt;";
        else if (ch >= 32)
            out += char(ch);
        else
            out += ' ';
    }
    return out;
}
} // namespace
VectorArt::VectorArt(Canvas* c, float w, float h) : canvas(c) {
    if (!c)
        xml = format(
            R"(<svg xmlns="http://www.w3.org/2000/svg" width="{}" height="{}" viewBox="0 0 {} {}" font-family="Microsoft YaHei, sans-serif">)",
            w, h, w, h);
}
void VectorArt::rect(float x, float y, float w, float h, int color, float r) {
    if (w <= 0 || h <= 0) return;
    if (canvas) return box(canvas, x, y, w, h, color, r);
    xml += format(R"(<rect x="{}" y="{}" width="{}" height="{}" rx="{}" fill="{}"/>)", x, y, w, h, r,
                  rgb(color));
}
void VectorArt::text(float x, float y, const string& s, int color, float size, float limit) {
    if (s.empty() || limit < 0) return;
    if (canvas) return label(canvas, x, y, s, color, size, limit);
    if (limit)
        xml += format(R"(<svg x="{}" y="{}" width="{}" height="{}" overflow="hidden">)", x, y - size, limit,
                      size * 2);
    xml += format(R"(<text x="{}" y="{}" font-size="{}" fill="{}">{}</text>)", limit ? 0 : x,
                  (limit ? size : y) + size * .35f, size, rgb(color), escapeXml(s));
    if (limit) xml += "</svg>";
}
void VectorArt::segment(float x, float y, float xx, float yy, int color, float width) {
    if (canvas) return line(canvas, x, y, xx, yy, color, width);
    xml += format(R"(<line x1="{}" y1="{}" x2="{}" y2="{}" stroke="{}" stroke-width="{}"/>)", x, y, xx, yy,
                  rgb(color), width);
}
void VectorArt::path(const vector<Vec2>& points, int color, float width) {
    if (points.size() < 2) return;
    if (canvas) {
        canvas->beginPath();
        canvas->moveTo(points[0].x, points[0].y);
        for (size_t i = 1; i < points.size(); ++i)
            canvas->lineTo(points[i].x, points[i].y);
        if (width) {
            canvas->strokeWidth(width);
            canvas->strokeColorByInt32(color);
            canvas->stroke();
        } else {
            canvas->closePath();
            canvas->fillColorByInt32(color);
            canvas->fill();
        }
    } else {
        xml += width ? format(R"(<polyline fill="none" stroke="{}" stroke-width="{}" points=")", rgb(color),
                              width)
                     : format(R"(<polygon fill="{}" points=")", rgb(color));
        for (auto p : points)
            xml += format("{},{} ", p.x, p.y);
        xml += "\"/>";
    }
}
void VectorArt::curve(float x, float y, float xx, float yy, int color, float width) {
    float mid = (x + xx) / 2;
    if (canvas) {
        canvas->beginPath();
        canvas->moveTo(x, y);
        canvas->bezierTo(mid, y, mid, yy, xx, yy);
        canvas->strokeWidth(width);
        canvas->strokeColorByInt32(color);
        canvas->stroke();
    } else
        xml += format(R"(<path d="M{} {} C{} {} {} {} {} {}" stroke="{}" stroke-width="{}" fill="none"/>)", x,
                      y, mid, y, mid, yy, xx, yy, rgb(color), width);
}
} // namespace studio
