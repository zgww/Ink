#include "ContextMenu.h"
#include <windows.h>
using namespace inkui;

void ContextMenu::populate(MenuNativeItem* parent, const std::vector<Item>& entries) {
    for (const auto& entry : entries) {
        auto node = mkMenuNativeItem(parent, entry.label);
        node->id = entry.id;
        node->enabled = entry.enabled;
        node->checked = entry.checked;
        node->separator = entry.label.empty();
        if (!entry.children.empty())
            populate(node.get(), entry.children);
        else if (!node->separator)
            node->onActive = CLOSURE([self = pinRef(this)](MenuNativeItem* item) {
                if (self->onCommand) self->onCommand->invoke(item->id);
            });
    }
}
void ContextMenu::showAt(View* owner, float x, float y) {
    if (tracking || items.empty() || !owner || !owner->getWindow()) return;
    auto keepAlive = pinRef(this);
    auto pt = owner->localToWorld(x, y);
    auto root = mkMenuNativeItem(nullptr, "");
    populate(root.get(), items);
    auto menu = MenuNative::mk(root.get());
    menu->windowId = owner->getWindow()->id;
    if (GetCapture() == HWND(menu->windowId)) ReleaseCapture();
    tracking = true;
    track(menu.get(), int(pt.x), int(pt.y));
    tracking = false;
    if (onDismissed) onDismissed->invoke();
}
void ContextMenu::track(MenuNative* menu, int x, int y) {
    menu->showAt(x, y);
}
void ContextMenu::layoutContent(Frame* f) {
    if (getChildrenCount()) place(getChildAsView(0), 0, 0, f->width, f->height);
}
void ContextMenu::paint(Canvas* c, float w, float h) {
    if (getChildrenCount()) return;
    box(c, 0, 0, w, h, surface, 9);
    label(c, 0, h / 2 - 13, w, caption, text, 16, true);
    label(c, 0, h / 2 + 15, w, "右键  /  Shift + F10", muted, 13, true);
}
void ContextMenu::onMounted() {
    keyWindow = ownerWindow;
    if (keyWindow) keyWindow->addListenerOnce(this);
}
void ContextMenu::onUnmounting() {
    if (keyWindow) keyWindow->removeListener(this);
    keyWindow = nullptr;
    Control::onUnmounting();
}
// Key events go to the focused node and then the window. Handle a focused descendant too.
void ContextMenu::onListenerEvent(Event* e) {
    auto k = dynamic_cast<KeyEvent*>(e);
    if (!k || !k->isKeyDown || k->isStopPropagation || items.empty() || !mounted ||
        !(k->char_code == VK_APPS || (k->shift && k->char_code == VK_F10)))
        return;
    for (auto p = insFocus()->getFocusNode(); p; p = p->parent.get()) {
        if (p == this) {
            k->stopPropagation();
            showAt(this, frame.width / 2, frame.height / 2);
            return;
        }
    }
}
void ContextMenu::onEvent(Event* e) {
    if (auto m = dynamic_cast<MouseEvent*>(e); m && m->isCapture && m->button == 2 && !items.empty()) {
        if (m->isMouseDown) {
            auto p = insFocus()->getFocusNode();
            while (p && p != this)
                p = p->parent.get();
            if (!p) insFocus()->focus(this);
        }
        if (m->isMouseDown || m->isMouseUp) m->stopPropagation();
        if (m->isMouseUp && m->isClick()) {
            auto p = worldToLocal(m->clientX, m->clientY);
            showAt(this, p.x, p.y);
        }
        return;
    }
    Control::onEvent(e);
}
