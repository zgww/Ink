#pragma once
#include "Workspace.h"

namespace studio {
struct Camera {
    float x = 0, y = 0, scale = 1;
    Vec2 world(float px, float py) const { return {(px - x) / scale, (py - y) / scale}; }
    Vec2 screen(float u, float v) const { return {u * scale + x, v * scale + y}; }
    void zoom(float px, float py, float ratio) {
        auto p = world(px, py);
        scale = std::clamp(scale * ratio, .08f, 12.f);
        x = px - scale * p.x;
        y = py - scale * p.y;
    }
};
struct InfiniteCanvas : Workspace {
    using Workspace::Workspace;
    Camera camera;
    bool panning = false;
    float lastX = 0, lastY = 0;
    void backdrop(Canvas* c, float bottom);
    bool navigate(MouseEvent& event, float x, float y, bool blank);
};
} // namespace studio
