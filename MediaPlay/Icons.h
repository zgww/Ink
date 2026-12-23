#pragma once
#include "Core/Canvas.h"

namespace media {
// Paths adapted from lucide-static 0.468.0. See LICENSE-Lucide.txt.
enum class Icon {
    clapperboard, folderOpen, maximize, minimize, music, pause, play,
    refreshCw, rotateCcw, rotateCw, volume2, volumeX
};

inline void drawIcon(Canvas* c, float x, float y, Icon icon, float size, int color) {
    c->save();
    c->translate(x - size / 2, y - size / 2);
    c->scale(size / 24, size / 24);
    c->beginPath();
    switch (icon) {
    case Icon::clapperboard:
        c->moveTo(20.2f, 6);
        c->lineTo(3, 11);
        c->lineTo(2.1f, 8.6f);
        c->bezierTo(1.8f, 7.5f, 2.4f, 6.4f, 3.4f, 6.1f);
        c->lineTo(16.9f, 2.1f);
        c->bezierTo(18, 1.8f, 19.1f, 2.4f, 19.4f, 3.4f);
        c->closePath();
        c->moveTo(6.2f, 5.3f);
        c->lineTo(9.3f, 9.2f);
        c->moveTo(12.4f, 3.4f);
        c->lineTo(15.5f, 7.4f);
        c->moveTo(3, 11);
        c->lineTo(21, 11);
        c->lineTo(21, 19);
        c->bezierTo(21, 20.105f, 20.105f, 21, 19, 21);
        c->lineTo(5, 21);
        c->bezierTo(3.895f, 21, 3, 20.105f, 3, 19);
        c->closePath();
        break;
    case Icon::folderOpen:
        c->moveTo(6, 14);
        c->lineTo(7.5f, 11.1f);
        c->bezierTo(7.832f, 10.44f, 8.501f, 10.017f, 9.24f, 10);
        c->lineTo(20, 10);
        c->bezierTo(20.619f, 9.999f, 21.204f, 10.285f, 21.584f, 10.774f);
        c->bezierTo(21.963f, 11.263f, 22.095f, 11.9f, 21.94f, 12.5f);
        c->lineTo(20.4f, 18.5f);
        c->bezierTo(20.171f, 19.388f, 19.367f, 20.006f, 18.45f, 20);
        c->lineTo(4, 20);
        c->bezierTo(2.895f, 20, 2, 19.105f, 2, 18);
        c->lineTo(2, 5);
        c->bezierTo(2, 3.895f, 2.895f, 3, 4, 3);
        c->lineTo(7.9f, 3);
        c->bezierTo(8.58f, 2.993f, 9.216f, 3.332f, 9.59f, 3.9f);
        c->lineTo(10.4f, 5.1f);
        c->bezierTo(10.77f, 5.662f, 11.397f, 6, 12.07f, 6);
        c->lineTo(18, 6);
        c->bezierTo(19.105f, 6, 20, 6.895f, 20, 8);
        c->lineTo(20, 10);
        break;
    case Icon::maximize:
        c->moveTo(8, 3);
        c->lineTo(5, 3);
        c->bezierTo(3.895f, 3, 3, 3.895f, 3, 5);
        c->lineTo(3, 8);
        c->moveTo(21, 8);
        c->lineTo(21, 5);
        c->bezierTo(21, 3.895f, 20.105f, 3, 19, 3);
        c->lineTo(16, 3);
        c->moveTo(3, 16);
        c->lineTo(3, 19);
        c->bezierTo(3, 20.105f, 3.895f, 21, 5, 21);
        c->lineTo(8, 21);
        c->moveTo(16, 21);
        c->lineTo(19, 21);
        c->bezierTo(20.105f, 21, 21, 20.105f, 21, 19);
        c->lineTo(21, 16);
        break;
    case Icon::minimize:
        c->moveTo(8, 3);
        c->lineTo(8, 6);
        c->bezierTo(8, 7.105f, 7.105f, 8, 6, 8);
        c->lineTo(3, 8);
        c->moveTo(21, 8);
        c->lineTo(18, 8);
        c->bezierTo(16.895f, 8, 16, 7.105f, 16, 6);
        c->lineTo(16, 3);
        c->moveTo(3, 16);
        c->lineTo(6, 16);
        c->bezierTo(7.105f, 16, 8, 16.895f, 8, 18);
        c->lineTo(8, 21);
        c->moveTo(16, 21);
        c->lineTo(16, 18);
        c->bezierTo(16, 16.895f, 16.895f, 16, 18, 16);
        c->lineTo(21, 16);
        break;
    case Icon::music:
        c->moveTo(9, 18);
        c->lineTo(9, 5);
        c->lineTo(21, 3);
        c->lineTo(21, 16);
        c->circle(6, 18, 3);
        c->circle(18, 16, 3);
        break;
    case Icon::pause:
        c->roundRect(14, 4, 4, 16, 1);
        c->roundRect(6, 4, 4, 16, 1);
        break;
    case Icon::play:
        c->moveTo(6, 3);
        c->lineTo(20, 12);
        c->lineTo(6, 21);
        c->lineTo(6, 3);
        c->closePath();
        break;
    case Icon::refreshCw:
        c->moveTo(3, 12);
        c->bezierTo(3, 7.029f, 7.029f, 3, 12, 3);
        c->bezierTo(14.516f, 3.009f, 16.931f, 3.991f, 18.74f, 5.74f);
        c->lineTo(21, 8);
        c->moveTo(21, 3);
        c->lineTo(21, 8);
        c->lineTo(16, 8);
        c->moveTo(21, 12);
        c->bezierTo(21, 16.971f, 16.971f, 21, 12, 21);
        c->bezierTo(9.484f, 20.991f, 7.069f, 20.009f, 5.26f, 18.26f);
        c->lineTo(3, 16);
        c->moveTo(8, 16);
        c->lineTo(3, 16);
        c->lineTo(3, 21);
        break;
    case Icon::rotateCcw:
        c->moveTo(3, 12);
        c->bezierTo(3, 16.971f, 7.029f, 21, 12, 21);
        c->bezierTo(16.971f, 21, 21, 16.971f, 21, 12);
        c->bezierTo(21, 7.029f, 16.971f, 3, 12, 3);
        c->bezierTo(9.484f, 3.009f, 7.069f, 3.991f, 5.26f, 5.74f);
        c->lineTo(3, 8);
        c->moveTo(3, 3);
        c->lineTo(3, 8);
        c->lineTo(8, 8);
        break;
    case Icon::rotateCw:
        c->moveTo(21, 12);
        c->bezierTo(21, 16.971f, 16.971f, 21, 12, 21);
        c->bezierTo(7.029f, 21, 3, 16.971f, 3, 12);
        c->bezierTo(3, 7.029f, 7.029f, 3, 12, 3);
        c->bezierTo(14.52f, 3, 16.93f, 4, 18.74f, 5.74f);
        c->lineTo(21, 8);
        c->moveTo(21, 3);
        c->lineTo(21, 8);
        c->lineTo(16, 8);
        break;
    case Icon::volume2:
        c->moveTo(11, 4.702f);
        c->bezierTo(11, 4.417f, 10.828f, 4.161f, 10.565f, 4.052f);
        c->bezierTo(10.301f, 3.943f, 9.999f, 4.003f, 9.797f, 4.204f);
        c->lineTo(6.413f, 7.587f);
        c->bezierTo(6.149f, 7.852f, 5.79f, 8.001f, 5.416f, 8);
        c->lineTo(3, 8);
        c->bezierTo(2.448f, 8, 2, 8.448f, 2, 9);
        c->lineTo(2, 15);
        c->bezierTo(2, 15.552f, 2.448f, 16, 3, 16);
        c->lineTo(5.416f, 16);
        c->bezierTo(5.79f, 15.999f, 6.149f, 16.148f, 6.413f, 16.413f);
        c->lineTo(9.796f, 19.797f);
        c->bezierTo(9.998f, 19.999f, 10.301f, 20.06f, 10.565f, 19.95f);
        c->bezierTo(10.829f, 19.841f, 11, 19.583f, 11, 19.298f);
        c->closePath();
        c->moveTo(16, 9);
        c->bezierTo(17.333f, 10.778f, 17.333f, 13.222f, 16, 15);
        c->moveTo(19.364f, 18.364f);
        c->bezierTo(21.052f, 16.676f, 22, 14.387f, 22, 12);
        c->bezierTo(22, 9.613f, 21.052f, 7.324f, 19.364f, 5.636f);
        break;
    case Icon::volumeX:
        c->moveTo(11, 4.702f);
        c->bezierTo(11, 4.417f, 10.828f, 4.161f, 10.565f, 4.052f);
        c->bezierTo(10.301f, 3.943f, 9.999f, 4.003f, 9.797f, 4.204f);
        c->lineTo(6.413f, 7.587f);
        c->bezierTo(6.149f, 7.852f, 5.79f, 8.001f, 5.416f, 8);
        c->lineTo(3, 8);
        c->bezierTo(2.448f, 8, 2, 8.448f, 2, 9);
        c->lineTo(2, 15);
        c->bezierTo(2, 15.552f, 2.448f, 16, 3, 16);
        c->lineTo(5.416f, 16);
        c->bezierTo(5.79f, 15.999f, 6.149f, 16.148f, 6.413f, 16.413f);
        c->lineTo(9.796f, 19.797f);
        c->bezierTo(9.998f, 19.999f, 10.301f, 20.06f, 10.565f, 19.95f);
        c->bezierTo(10.829f, 19.841f, 11, 19.583f, 11, 19.298f);
        c->closePath();
        c->moveTo(22, 9);
        c->lineTo(16, 15);
        c->moveTo(16, 9);
        c->lineTo(22, 15);
        break;
    }
    if (icon == Icon::play || icon == Icon::pause) {
        c->fillColorByInt32(color);
        c->fill();
    } else {
        c->strokeColorByInt32(color);
        c->strokeWidth(2);
        c->lineCap(CANVAS_CAP_ROUND);
        c->lineJoin(CANVAS_JOIN_ROUND);
        c->stroke();
    }
    c->restore();
}
} // namespace media
