#include "View/TextView.h"
#include "Core/App.h"
#include "Core/Window.h"
#include "Core/Focus.h"
#include "Core/NodeLib.h"
#include "Dialog/Toast.h"
#include "Layout/LayoutLinear.h"
#include "View/Slider.h"
#include "View/Button.h"
#include "View/EditText.h"
#include "View/DockLayout.h"
#include "View/TableView.h"
#include <iostream>
#include <windows.h>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

static void closures() {
    struct Counter : GuiObject {
        int value = 0;
        Ref<Closure<int(int)>> callback{this};
        int add(int n) { return value += n; }
        int read() const { return value; }
    };
    auto first = gc::make<Counter>();
    auto second = gc::make<Counter>();
    first->callback = CLOSURE([first](int n) { return first->add(n); });
    auto read = CLOSURE([second] { return second->read(); });
    auto update = CLOSURE([first, second, step = 0](int n) mutable {
        second->value = first->callback->invoke(n) + ++step;
    });
    CHECK(first->root_count() == 1 && second->root_count() == 1);
    first.reset();
    second.reset();
    gc::default_heap().collect();
    update->invoke(3);
    CHECK(read->invoke() == 4);
    update->invoke(5);
    CHECK(read->invoke() == 10);

    auto counter = gc::make<Counter>();
    auto outer = CLOSURE([=] {
        return CLOSURE([=](int n) { return counter->add(n); });
    });
    auto inner = outer->invoke();
    CHECK(counter->root_count() == 1);
    counter.reset();
    outer.reset();
    gc::default_heap().collect();
    CHECK(inner->invoke(7) == 7);

    auto owner = gc::make<Counter>();
    owner->callback = CLOSURE([=](int n) {
        owner->callback.reset();
        gc::default_heap().collect();
        return owner->add(n);
    });
    CHECK(owner->root_count() == 1);
    CHECK(owner->callback.get()->invoke(9) == 9 && !owner->callback);
}

static void tree() {
    auto root = gc::make<View>();
    auto temporary = gc::make<View>();
    auto* borrowed = temporary.get();
    root->appendChild(borrowed);
    temporary.reset();
    gc::default_heap().collect();
    auto retained = pinRef(borrowed);
    root->removeChild(borrowed);
    gc::default_heap().collect();
    CHECK(retained->root_count() == 1 && !retained->parent);
    auto first = Node_getOrCreate<Button>(root.get(), "first");
    auto next = Node_getOrCreate<Button>(root.get(), "next");
    Node_removeUnusedKids(root.get());
    CHECK(Node_getOrCreate<Button>(root.get(), "next") == next);
    Node_removeUnusedKids(root.get());
    CHECK(!first->parent && root->getChildrenCount() == 1);
    auto slider = gc::make<Slider>();
    root->appendChild(slider.get());
    slider.reset();
    gc::default_heap().collect();
    auto* child = root->findChildByClass<Slider>();
    CHECK(child && child->parent == root && child->drag->onDrag);
    child->drag->onDrag->invoke(child->drag.get());

    auto table = gc::make<TableView>();
    table->addColumn(100, "column");
    CHECK(table->columns.at(0)->width == 100);
    auto dock = gc::make<DockLayout>();
    CHECK(dock->root);
    auto edit = gc::make<EditText>();
    edit->setValue("abc");
    CHECK(edit->getValue() == "abc");
}

static void chineseInput() {
    auto win = gc::make<Window>();
    auto edit = gc::make<EditText>();
    win->setRootView(edit.get());
    win->setSize(400, 160);
    win->layout();
    win->draw();
    insFocus()->focus(edit.get());
    auto hwnd = reinterpret_cast<HWND>(win->id);
    CHECK(IsWindowUnicode(hwnd));
    auto type = [hwnd](UINT msg, const wchar_t* text) {
        while (*text) SendMessageW(hwnd, msg, *text++, 1);
    };
    type(WM_IME_CHAR, L"中文输入，");
    CHECK(edit->value == "中文输入，");
    type(WM_CHAR, L"A测试");
    CHECK(edit->value == "中文输入，A测试");
    edit->selectAll();
    CHECK(edit->selection.end == 8);
    edit->selection.set_start(4);
    edit->selection.set_end(2);
    CHECK(edit->selection.get_range_value() == "输入");
    dispatchImeComposition("bianji", 6, 0, win->id);
    win->draw();
    CHECK(edit->value == "中文输入，A测试");
    SendMessageW(hwnd, WM_IME_ENDCOMPOSITION, 0, 0);
    CHECK(!edit->text_editing && edit->selection.get_range_value() == "输入");
    dispatchImeComposition("bianji", 6, 0, win->id);
    type(WM_IME_CHAR, L"编辑");
    CHECK(!edit->text_editing);
    CHECK(edit->value == "中文编辑，A测试" && edit->selection.end == 4);
    type(WM_CHAR, L"\U00020000");
    CHECK(edit->value == "中文编辑\U00020000，A测试" && edit->selection.end == 5);
    CHECK(edit->selection.backspace() == "中文编辑，A测试");
    edit->blur();
    win->close();
}

static void window() {
    auto win = gc::make<Window>();
    CHECK(win->id && win->canvas->data);
    auto root = gc::make<LayoutLinear>();
    auto* button = gocButton(root.get(), 0);
    button->setLabel("ink");
    button->react();
    auto* label = button->findChildByClass<TextView>();
    CHECK(label && label->text == "ink");
    button->onClick = CLOSURE([b = pinRef(button)](MouseEvent*) { b->isActive = true; });
    auto mouse = gc::make<MouseEvent>();
    mouse->isMouseUp = true;
    button->emit(mouse.get());
    CHECK(button->isActive);
    win->setRootView(root.get());
    CHECK(button->mounted && button->getWindow() == win.get());
    win->setSize(400, 260);
    win->layout();
    CHECK(root->frame.width > 0);
    showToast("ink", 2000);
    CHECK(win->toast && win->toast->visible);
    win->draw();
    auto canvas = win->canvas.load();
    canvas->fontSize(16);
    CHECK(canvas->textBounds(0, 0, "ink", nullptr, nullptr) > 0);
    unsigned char rgba[4] = {255, 0, 0, 255};
    auto image = canvas->createImageRGBA(1, 1, rgba);
    CHECK(image && image->width() == 1);
    auto arrow = canvas->createImage("asset/arrow-right.png");
    CHECK(arrow && arrow->width() > 0);
    win->close();
    CHECK(!win->data && !canvas->data && !win->rootView && !App_use()->windows->size());
}

int main() {
    try {
        auto& heap = gc::default_heap();
        App_use()->processMessageList();
        insFocus();
        heap.collect();
        auto before = heap.stats().objects;
        closures();
        heap.collect();
        CHECK(heap.stats().objects == before);
        tree();
        App_use()->processMessageList();
        heap.collect();
        CHECK(heap.stats().objects == before);
        auto toast = gc::make<Toast>();
        toast->showMessage("ink", 10);
        insTimerMgr()->tick(10);
        insTimerMgr()->fire();
        CHECK(!toast->visible);
        toast.reset();
        CHECK(!insTimerMgr()->items->size());
        chineseInput();
        for (int i = 0; i < 3; ++i) {
            window();
            App_use()->processMessageList();
            heap.collect();
            CHECK(heap.stats().objects == before);
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
