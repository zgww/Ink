#include "ImageViewerApp.h"
#include "ImageCanvasView.h"
#include "ThumbnailBar.h"
#include "Core/App.h"
#include "Core/Mouse.h"
#include "Core/Cursor.h"
#include "Core/MouseEvent.h"
#include "View/Button.h"
#include "View/ImageView.h"
#include "MenuBar.h"
#include <windows.h>
#include <iostream>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

static bool popupOpened;
static bool cancelPopup;

static void CALLBACK chooseItem(HWND hwnd, UINT, UINT_PTR timer, DWORD) {
    GUITHREADINFO info{sizeof(info)};
    if (!GetGUIThreadInfo(GetCurrentThreadId(), &info) || !(info.flags & GUI_INMENUMODE)) return;
    KillTimer(hwnd, timer);
    popupOpened = true;
    if (!cancelPopup) PostMessageW(hwnd, WM_KEYDOWN, VK_DOWN, 1);
    PostMessageW(hwnd, WM_KEYDOWN, cancelPopup ? VK_ESCAPE : VK_RETURN, 1);
}

static void exerciseViewer() {
    auto state = gc::make<ImageViewerState>();
    state->render();
    state->openFile("测试 图片/01 打开.png");
    auto window = state->win.load();
    window->layout();
    window->draw();
    auto view = state->canvasPtr.load();
    CHECK(view->hasImage() && view->frame.width > 0);
    CHECK(state->thumbPtr->imageFiles.size() == 2 && state->currentIndex == 0);
    int icons = 0;
    state->root->walk([&](void*, Node* n) {
        if (auto* b = dynamic_cast<Button*>(n)) {
            auto* icon = b->findChildByClass<ImageView>();
            CHECK(icon && icon->_isImageValid());
            ++icons;
        }
    }, nullptr);
    CHECK(icons == 6);

    auto* bar = state->root->findNodeByClass<MenuBar>();
    CHECK(bar && bar->getChildAsView(0));
    int commands = 0;
    bar->menus.at(0).actions.at(0).second = [&] { ++commands; };
    auto hwnd = reinterpret_cast<HWND>(window->id);
    auto openMenu = [&](ViewBase* target, bool rightClick, bool cancel) {
        auto rect = target->get_abs_rect();
        int x = int(rect.x + rect.w / 2), y = int(rect.y + rect.h / 2);
        CHECK(state->root->hitTest(x, y) == target);
        popupOpened = false;
        cancelPopup = cancel;
        SendMessageW(hwnd, rightClick ? WM_RBUTTONDOWN : WM_LBUTTONDOWN,
                     rightClick ? MK_RBUTTON : MK_LBUTTON, MAKELPARAM(x, y));
        CHECK(SetTimer(hwnd, 701, 50, chooseItem));
        CHECK(SetTimer(hwnd, 702, 2000, [](HWND, UINT, UINT_PTR, DWORD) { EndMenu(); }));
        SendMessageW(hwnd, rightClick ? WM_RBUTTONUP : WM_LBUTTONUP, 0, MAKELPARAM(x, y));
        KillTimer(hwnd, 701);
        KillTimer(hwnd, 702);
        CHECK(popupOpened);
    };
    openMenu(bar->getChildAsView(0), false, false);
    CHECK(commands == 1);
    openMenu(bar->getChildAsView(0), false, true);
    CHECK(commands == 1);

    auto initial = view->zoom;
    openMenu(view.get(), true, false);
    CHECK(std::abs(view->zoom - initial * 1.2f) < 0.001f);
    view->center();
    window->draw();
    auto wheel = gc::make<WheelEvent>();
    wheel->target = view;
    wheel->deltaY = 120;
    propagateViewEvent(wheel.get());
    CHECK(view->zoom > initial && state->currentZoom == view->zoom);
    auto drag = gc::make<MouseEvent>();
    drag->button = 2;
    drag->target = view;
    drag->isMouseDown = true;
    propagateViewEvent(drag.get());
    auto x = view->panX;
    drag->isStopPropagation = 0;
    drag->isMouseDown = false;
    drag->isMouseMove = true;
    drag->clientX = 20;
    propagateViewEvent(drag.get());
    CHECK(std::abs(view->panX - x - 20) < 0.001f);
    view->rotate90();
    auto canvas = window->canvas.load();
    canvas->save();
    canvas->resetTransform();
    canvas->rotate(view->rotation);
    Mat2d transform;
    canvas->currentTransform(&transform);
    CHECK(std::abs(transform.data[0]) < 0.001f && std::abs(transform.data[1] - 1) < 0.001f);
    canvas->restore();
    view->center();
    window->draw();
    CHECK(view->zoom == initial && view->rotation == 0 && view->panX == 0);

    auto* thumbnail = state->thumbPtr->thumbnailAt(1);
    CHECK(thumbnail && thumbnail->frame.width > 0 && thumbnail->src.ends_with("02 旋转.PNG"));
    auto bounds = thumbnail->get_abs_rect();
    CHECK(state->root->hitTest(bounds.x + bounds.w / 2, bounds.y + bounds.h / 2) == thumbnail);
    auto click = gc::make<MouseEvent>();
    click->target = pinRef(thumbnail);
    click->isMouseUp = true;
    propagateViewEvent(click.get());
    CHECK(state->currentIndex == 1 && state->currentPath.ends_with("02 旋转.PNG"));
    window->draw();
    CHECK(view->hasImage());
    for (int i = 0; i < 150; ++i) {
        Mouse_onMouseMove(window->id, 10 + i * 7, i % 2 ? 12 : 200, false, false, false);
        if (i % 10 == 0) {
            gc::default_heap().collect();
            window->layout();
            window->draw();
        }
    }
    sinsHoverSentive()->onmouseleave();
    auto timer = mkTimerTimeout(CLOSURE([window] { window->close(); }), 100);
    App_use()->runEventLoop();
    CHECK(!window->data);
}

int main() {
    try {
        auto& heap = gc::default_heap();
        App_use()->processMessageList();
        sinsHoverSentive();
        Cursor_ins();
        heap.collect();
        auto count = heap.stats().objects;
        exerciseViewer();
        App_use()->processMessageList();
        heap.collect();
        CHECK(heap.stats().objects == count);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
