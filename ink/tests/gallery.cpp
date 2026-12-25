#include "examples/gallery/Gallery.h"
#include "Core/App.h"
#include "Core/Mouse.h"
#include "Core/Keyboard.h"
#include <shellapi.h>
#include <iostream>
#include <stdexcept>

#define CHECK(expr)                                                                                          \
    do {                                                                                                     \
        if (!(expr)) throw std::runtime_error(std::format("line {}: {}", __LINE__, #expr));                  \
    } while (false)

namespace {
// Test the actual copy button without replacing the user's clipboard contents.
struct Page : gallery::Gallery {
    std::string copied;
    bool copyCode(const std::string& code) override {
        copied = code;
        return true;
    }
};
// Inspect the actual Win32 menu without blocking the test in TrackPopupMenu.
struct TestMenu : ContextMenu {
    int shown = 0, lastX = 0, lastY = 0;
    void track(MenuNative* menu, int x, int y) override {
        ++shown;
        lastX = x;
        lastY = y;
        auto handle = HMENU(menu->id);
        CHECK(GetMenuItemCount(handle) == 4);
        CHECK(GetMenuState(handle, 0, MF_BYPOSITION) & MF_CHECKED);
        CHECK(GetMenuState(handle, 1, MF_BYPOSITION) & MF_SEPARATOR);
        CHECK(GetMenuState(handle, 2, MF_BYPOSITION) & MF_GRAYED);
        auto sub = GetSubMenu(handle, 3);
        CHECK(sub && GetMenuItemCount(sub) == 1);
        CHECK(!menu->dispatchCommand(menu->root.get(), getWindow(), GetMenuItemID(handle, 2)));
        if (shown == 1) CHECK(menu->dispatchCommand(menu->root.get(), getWindow(), GetMenuItemID(sub, 0)));
    }
};
// Exercise Win32 message routing without sending desktop notifications during CTest.
struct TestNotification : WindowsNotification {
    NOTIFYICONDATAW added{};
    unsigned removed = 0;
    bool accept = true;
    bool notifyShell(unsigned command, NOTIFYICONDATAW& data) override {
        if (command == NIM_ADD) {
            if (!accept) return false;
            added = data;
        } else {
            CHECK(command == NIM_DELETE && data.hWnd == added.hWnd);
            removed = data.uID;
        }
        return true;
    }
};
struct Fixture {
    Ref<Page> page = gc::make<Page>();
    Ref<Window> win = gallery::createWindow(page.get());
    ~Fixture() {
        sinsHoverSentive()->onmouseleave();
        win->close();
    }
    void draw() {
        win->layout();
        win->draw();
    }
    void key(int code) { SendMessageW(HWND(win->id), WM_KEYDOWN, code, 0); }
    void type(const wchar_t* s) {
        while (*s)
            SendMessageW(HWND(win->id), WM_CHAR, *s++, 0);
    }
    void click(View* v, float x, float y, float drag = 0) {
        x += v->frame.x;
        y += v->frame.y;
        Mouse_onMouseDown(win->id, x, y, 0, false, false, false);
        if (drag) Mouse_onMouseMove(win->id, x + drag, y, false, false, false);
        Mouse_onMouseUp(win->id, x + drag, y, 0, false, false, false);
    }
    template <class T> T* open(const char* name) {
        auto& all = gallery::catalog();
        auto it = std::find_if(all.begin(), all.end(), [&](auto& e) { return e.name == name; });
        CHECK(it != all.end());
        page->open(int(it - all.begin()));
        draw();
        auto v = dynamic_cast<T*>(page->preview());
        CHECK(v && v->mounted);
        return v;
    }
    void catalog() {
        const auto& all = gallery::catalog();
        CHECK(all.size() >= 40 && page->resultCount() == int(all.size()));
        auto source = page->findChildByClass<CodeEditor>();
        CHECK(source);
        for (int i = 0; i < int(all.size()); ++i) {
            auto prev = pinRef(page->preview());
            page->open(i);
            gc::default_heap().collect();
            draw();
            auto v = page->preview();
            CHECK(!prev->mounted && !prev->parent && v->mounted && v->getWindow() == win.get());
            CHECK(v->frame.width > 0 && v->frame.height > 0);
            CHECK(source->value == all[i].code &&
                  source->value.find("make" + all[i].name + "() {") != std::string::npos);
            CHECK(source->value.ends_with("return v;\n}"));
        }
        page->step(1);
        CHECK(page->selected() == 0);
        page->step(-1);
        CHECK(page->selected() == int(all.size()) - 1);
        page->focusSearch();
        type(L"dAtAgRiD");
        draw();
        CHECK(page->resultCount() == 1 && dynamic_cast<DataGrid*>(page->preview()));
        type(L"xxx");
        CHECK(page->resultCount() == 0);
        page->step(1);
        key(VK_ESCAPE);
        CHECK(page->resultCount() == int(all.size()));
        type(L"树形");
        key(VK_RETURN);
        draw();
        CHECK(page->resultCount() == 1 && dynamic_cast<TreeView*>(page->preview()));
        auto groups = page->findChildByClass<SegmentedControl>();
        CHECK(groups);
        click(groups, groups->frame.width * .92f, 16);
        draw();
        CHECK(page->resultCount() == 7 && all[page->selected()].group == "状态与反馈");
        click(groups, 12, 16);
        draw();
        CHECK(page->resultCount() == int(all.size()));
        click(source, 92, 24);
        type(L"不能编辑");
        key(VK_DELETE);
        key(VK_RETURN);
        CHECK(source->value == all[page->selected()].code);
        for (int i = 0; i < page->getChildrenCount(); ++i) {
            auto b = dynamic_cast<Button*>(page->getChild(i));
            if (b && b->label == "复制代码") click(b, 30, 15);
        }
        CHECK(page->copied == source->value && page->eventCount() == 2);
    }
    void inputs() {
        auto n = open<NumberBox>("NumberBox");
        click(n, 190, 20);
        CHECK(n->value() == 40 && page->eventCount() == 2);
        auto field = n->findChildByClass<EditText>();
        CHECK(field);
        click(n, 90, 20);
        field->selectAll();
        type(L"210");
        key(VK_RETURN);
        CHECK(n->value() == 100 && field->value == "100");
        click(n, 90, 20);
        field->selectAll();
        type(L"xyz");
        key(VK_RETURN);
        CHECK(n->value() == 100 && field->value == "100");
        auto range = open<RangeSlider>("RangeSlider");
        click(range, 56, 19, 80);
        CHECK(range->lower() > .4f && range->lower() < .45f);
        key(VK_SPACE);
        key(VK_RIGHT);
        CHECK(range->upper() > .825f);
        range->setRange(3, -1);
        CHECK(range->lower() == 0 && range->upper() == 1);
        auto date = open<DatePicker>("DatePicker");
        CHECK(!date->setDate(std::chrono::year(2027) / 2 / 29));
        insFocus()->focus(date);
        key(VK_RIGHT);
        CHECK(date->date() == std::chrono::year(2028) / 3 / 1);
        auto time = open<TimePicker>("TimePicker");
        CHECK(time->setTime(23, 59) && !time->setTime(24, 0));
        click(time, 150, 10);
        CHECK(time->minutes() == 0);
        auto code = open<CodeEditor>("CodeEditor");
        insFocus()->focus(code);
        code->selectAll();
        type(L"int 变量 = 3;");
        key(VK_RETURN);
        type(L"// 注释");
        draw();
        CHECK(code->value == "int 变量 = 3;\r\n// 注释");
    }
    void data() {
        auto list = open<VirtualList>("VirtualList");
        int calls = 0;
        list->setSource(100000, CLOSURE([&calls](int i) {
                            ++calls;
                            return std::to_string(i);
                        }));
        draw();
        CHECK(calls > 0 && calls <= 8);
        click(list, 50, 12);
        key(VK_END);
        draw();
        CHECK(list->selected() == 99999 && list->firstVisible() > 99990);
        key(VK_HOME);
        Mouse_onWheel(win->id, list->frame.x + 12, list->frame.y + 25, -120, 0, false, false, false);
        CHECK(list->firstVisible() == 3);
        auto tree = open<TreeView>("TreeView");
        CHECK(!tree->setItems({{0, "a"}, {2, "b"}}) && tree->rowCount() == 6);
        tree->toggle(1);
        CHECK(tree->selectedItem() == 1 && tree->rowCount() == 4);
        tree->select(2);
        tree->toggle(1);
        CHECK(tree->selectedItem() == 4 && tree->selected() == 4);
        auto grid = open<DataGrid>("DataGrid");
        click(grid, 190, 48);
        key(VK_F2);
        draw();
        type(L"已修改");
        key(VK_RETURN);
        CHECK(grid->data()[0][1] == "已修改" && insFocus()->isFocus(grid));
        key(VK_F2);
        draw();
        type(L"取消");
        key(VK_ESCAPE);
        CHECK(grid->data()[0][1] == "已修改");
        click(grid, 30, 80);
        click(grid, 30, 80);
        draw();
        CHECK(dynamic_cast<EditText*>(insFocus()->getFocusNode()));
        type(L"AAA");
        click(grid, 30, 14);
        CHECK(grid->data()[0][0] == "AAA" && grid->selected() == -1);
        click(grid, 30, 14);
        CHECK(grid->data().back()[0] == "AAA");
        auto properties = open<PropertyGrid>("PropertyGrid");
        click(properties, 22, 44);
        key(VK_F2);
        CHECK(insFocus()->isFocus(properties));
        key(VK_RIGHT);
        key(VK_F2);
        draw();
        type(L"Ink");
        properties->finishEdit(true);
        CHECK(properties->data()[0][1] == "Ink" && insFocus()->isFocus(properties));
    }
    void layoutAndFeedback() {
        auto tabs = open<TabView>("TabView");
        click(tabs, 260, 20);
        draw();
        CHECK(tabs->selected() == 1 && !tabs->getChildAsView(0)->visible);
        tabs->removePage(0);
        draw();
        CHECK(tabs->selected() == 0 && tabs->getChildAsView(0)->visible);
        tabs->removePage(0);
        CHECK(tabs->selected() == -1);
        auto expander = open<Expander>("Expander");
        click(expander, 26, 15);
        draw();
        CHECK(!expander->expanded() && !expander->getChildAsView(0)->visible);
        auto split = open<SplitView>("SplitView");
        click(split, split->frame.width * split->ratio(), 40, 72);
        draw();
        CHECK(split->ratio() > .54f);
        split->vertical = true;
        draw();
        CHECK(split->getChildAsView(1)->frame.y > 80);
        auto ring = open<ProgressRing>("ProgressRing");
        auto slider = page->findChildByClass<Slider>();
        CHECK(slider);
        click(slider, 75, 8);
        CHECK(std::abs(ring->value() - .25f) < .01f);
        auto info = open<InfoBar>("InfoBar");
        click(info, info->frame.width - 15, 20);
        CHECK(!info->visible);
        info->show("提示");
        CHECK(info->visible);
        auto chart = open<ChartView>("ChartView");
        click(chart, 20, 60);
        CHECK(chart->selected() == 0);
        CHECK(!chart->setValues({NAN}) && chart->selected() == 0);
    }
    void notifications() {
        auto bar = open<ToolBar>("Toast");
        click(bar, 120, 15);
        draw();
        auto toast = win->toast.load();
        CHECK(toast && toast->visible && toast->level == Toast::Level::Success);
        CHECK(toast->message == "项目已保存" && toast->duration == 3000 && page->eventCount() >= 2);
        auto timer = toast->dismissTimer.load();
        insTimerMgr()->tick(2900);
        click(bar, 215, 15);
        insTimerMgr()->tick(100);
        insTimerMgr()->fire();
        CHECK(!timer->alive && toast->visible && toast->level == Toast::Level::Warning);
        insTimerMgr()->tick(2900);
        insTimerMgr()->fire();
        CHECK(!toast->visible && !toast->dismissTimer);
        click(bar, 310, 15);
        CHECK(toast->visible && toast->level == Toast::Level::Error);
        click(bar, 405, 15);
        CHECK(!toast->visible && !toast->dismissTimer);
        showToast(win.get(), std::string(400, 'w'));
        draw();
        CHECK(toast->frame.x >= 0 && toast->frame.x + toast->frame.width <= win->getClientSize().x);
        auto send = open<Button>("WindowsNotification");
        CHECK(!toast->visible && !win->notification && send->onClick);

        auto n = gc::make<TestNotification>();
        using Event = WindowsNotification::Event;
        std::vector<Event> events;
        n->onEvent = CLOSURE([&events](Event e) { events.push_back(e); });
        CHECK(!n->show(nullptr, "标题", "内容") && !n->show(win.get(), "标题", ""));
        CHECK(n->show(win.get(), "标题", "通知正文", WindowsNotification::Level::Warning, true));
        CHECK(n->active() && win->notification == n && n->added.hWnd == HWND(win->id));
        CHECK(std::wstring(n->added.szInfoTitle) == L"标题" && std::wstring(n->added.szInfo) == L"通知正文");
        CHECK((n->added.uFlags & NIF_INFO) && n->added.dwInfoFlags == (NIIF_WARNING | NIIF_NOSOUND));
        auto dispatch = [&](unsigned id, unsigned code) {
            SendMessageW(HWND(win->id), n->added.uCallbackMessage, id, code);
        };
        unsigned first = n->added.uID;
        dispatch(first, NIN_BALLOONSHOW);
        CHECK(events.size() == 1 && events.back() == Event::Shown && n->active());
        n->accept = false;
        CHECK(!n->show(win.get(), "失败", "正文") && n->active() && !n->removed);
        n->accept = true;
        CHECK(n->show(win.get(), std::string(62, 'x') + "😀", std::string(254, 'y') + "😀"));
        CHECK(wcslen(n->added.szInfoTitle) == 62 && wcslen(n->added.szInfo) == 254);
        CHECK(n->removed == first && n->added.uID != first);
        dispatch(first, NIN_BALLOONHIDE);
        CHECK(n->active() && events.size() == 1);
        dispatch(n->added.uID, NIN_BALLOONUSERCLICK);
        CHECK(!win->notification && !n->active() && events.back() == Event::Clicked);
        CHECK(n->show(win.get(), "标题", "正文"));
        dispatch(n->added.uID, NIN_BALLOONTIMEOUT);
        CHECK(!n->active() && events.back() == Event::TimedOut);
        CHECK(n->show(win.get(), "标题", "正文"));
        dispatch(n->added.uID, NIN_BALLOONHIDE);
        CHECK(!n->active() && events.back() == Event::Dismissed);
        CHECK(n->show(win.get(), "标题", "正文"));
        insTimerMgr()->tick(60000);
        insTimerMgr()->fire();
        CHECK(!n->active() && n->removed == n->added.uID && events.size() == 4);
        auto other = gc::make<Window>();
        CHECK(n->show(other.get(), "标题", "正文"));
        other->close();
        CHECK(!n->active() && !other->notification && n->removed == n->added.uID);
    }
    void contextMenu() {
        auto demo = open<ContextMenu>("ContextMenu");
        demo->onCommand->invoke(3);
        CHECK(demo->caption.starts_with("导出为 PDF") && page->eventCount() == 2);
        auto menu = gc::make<TestMenu>();
        auto field = gc::make<TextArea>();
        field->setValue("保留选区");
        menu->appendChild(field.get());
        menu->setItems(
            {{1, "已选", {}, true, true}, {}, {2, "关闭", {}, false}, {0, "导出", {{44, "子项"}}}});
        int command = -1, dismissed = 0;
        menu->onCommand = CLOSURE([&command](int id) { command = id; });
        menu->onDismissed = CLOSURE([&dismissed] { ++dismissed; });
        page->appendChild(menu.get());
        inkui::place(menu.get(), 460, 230, 300, 100);
        draw();
        insFocus()->focus(field.get());
        field->selectAll();
        auto point = menu->localToWorld(40, 28);
        Mouse_onMouseDown(win->id, point.x, point.y, 2, false, false, false);
        Mouse_onMouseUp(win->id, point.x, point.y, 2, false, false, false);
        CHECK(command == 44 && dismissed == 1 && menu->lastX == int(point.x) && menu->lastY == int(point.y));
        CHECK(insFocus()->isFocus(field.get()) && field->selection.is_range());
        command = -1;
        Keyboard_onKeyDown(win->id, VK_F10, "F10", true, false, false);
        CHECK(command == -1 && dismissed == 2 && menu->lastX == 610 && menu->lastY == 280);
        key(VK_APPS);
        CHECK(menu->shown == 3 && dismissed == 3);
        page->removeChild(menu.get());
        CHECK(!win->listeners->include(menu.get()));
    }
    void richText() {
        auto rich = open<RichText>("RichText");
        CHECK(rich->styleAt(0).bold && rich->styleAt(0).size == 23);
        CHECK(rich->styleAt(13).underline && rich->styleAt(18).bold);
        rich->selection.set_start(0);
        rich->selection.set_end(4);
        click(rich, 100, 18);
        CHECK(rich->styleAt(0).italic && rich->styleAt(0).bold && !rich->styleAt(4).italic);
        CHECK(page->eventCount() == 2 && insFocus()->isFocus(rich));
        type(L"X");
        CHECK(rich->value.starts_with("X\n\n周三") && rich->styleAt(0).italic && rich->styleAt(10).underline);
        Keyboard_onKeyDown(win->id, 'U', "U", false, true, false);
        type(L"图\U0001F680");
        draw();
        CHECK(rich->selection.end == 3 && rich->styleAt(1).underline && rich->styleAt(2).underline &&
              !rich->styleAt(3).underline);
        key(VK_BACK);
        key(VK_RETURN);
        CHECK(rich->styleAt(3).underline && !rich->styleAt(4).underline);
        key(VK_BACK);
        CHECK(rich->value.starts_with("X图\n\n周三") && rich->styleAt(11).underline);
        rich->selection.set_collapse_pos(2);
        rich->selection.set_end(0);
        key(VK_DELETE);
        CHECK(rich->value.starts_with("\n\n周三"));
        CHECK(rich->styleAt(9).underline);
        CHECK(rich->setStyle(0, 1, {.color = 0xff123456}) && !rich->setStyle(-1, 1, {}));
        rich->selectAll();
        rich->apply(RichText::Format::Clear);
        CHECK(rich->styleAt(0) == RichText::Style{} && !rich->styleAt(9).underline);
        rich->setToolbarVisible(false);
        CHECK(rich->padding.top == 13);
    }
    void drawer() {
        auto d = open<Drawer>("Drawer");
        auto filter = dynamic_cast<VirtualList*>(d->getChild(1));
        auto grid = dynamic_cast<DataGrid*>(d->getChild(0));
        CHECK(d->isOpen() && filter && grid && grid->data().size() == 3);
        d->durationMs = 0;
        click(d, 80, 120);
        draw();
        CHECK(filter->selected() == 2 && grid->data().size() == 1 && grid->data()[0][1] == "图片");
        CHECK(insFocus()->isFocus(filter));
        key(VK_ESCAPE);
        draw();
        CHECK(!d->isOpen() && !filter->visible && !insFocus()->isFocus(filter));
        click(d, 18, 19, 130);
        draw();
        CHECK(d->isOpen() && filter->visible && filter->selected() == 2);
        click(d, 350, 90);
        draw();
        CHECK(!d->isOpen() && grid->selected() == -1);
        d->setSide(Drawer::Side::Right);
        click(d, 560, 18);
        draw();
        CHECK(d->isOpen() && filter->frame.x > 300 && page->eventCount() == 5);
        click(d, 435, 19, 115);
        draw();
        CHECK(!d->isOpen());
        key(VK_LEFT);
        draw();
        CHECK(d->isOpen());
        click(d, 565, 19);
        CHECK(!d->isOpen());
        click(d, 560, 18, -1400);
        draw();
        CHECK(d->isOpen() && filter->visible);
        click(d, 435, 19, 1100);
        draw();
        CHECK(!d->isOpen() && !filter->visible);
        d->setPanel(nullptr);
        CHECK(d->getChildrenCount() == 1);
        d->setPanel(d);
        CHECK(d->getChildrenCount() == 1);
        d->durationMs = 200;
        d->setOpen(true);
    }
    void carousel() {
        auto v = open<Carousel>("Carousel");
        CHECK(v->count() == 3 && v->selected() == 0 && v->autoPlay() == 4000);
        v->durationMs = 0;
        auto advance = [](int ms) {
            insTimerMgr()->tick(ms);
            insTimerMgr()->fire();
        };
        v->setHover(true);
        advance(4000);
        CHECK(v->selected() == 0);
        v->setHover(false);
        advance(4000);
        CHECK(v->selected() == 1 && page->eventCount() == 2);
        v->setAutoPlay(0);
        advance(4000);
        CHECK(v->selected() == 1);
        click(v, 555, v->frame.height / 2);
        CHECK(v->selected() == 2);
        key(VK_RIGHT);
        CHECK(v->selected() == 0);
        click(v, 20, v->frame.height / 2);
        CHECK(v->selected() == 2);
        click(v, 290, v->frame.height - 15);
        CHECK(v->selected() == 1);
        click(v, 310, 85, -140);
        CHECK(v->selected() == 2);
        click(v, 210, 85, 120);
        CHECK(v->selected() == 1);
        click(v, 310, 85, -12);
        v->select(5);
        CHECK(v->selected() == 1);
        click(v, 310, 85, -1400);
        CHECK(v->selected() == 2);
        v->setAutoPlay(1000);
        advance(1000);
        CHECK(v->selected() == 0);
        v->setAutoPlay(0);
        v->drawSlide = nullptr;
        v->setSlides({{"asset/arrow-right.png", "图片"}, {"missing.png", "占位"}});
        draw();
        v->next();
        draw();
        v->setSlides({});
        v->previous();
        draw();
        CHECK(v->selected() == -1);
        v->setSlides({{"asset/arrow-down.png"}});
        v->next();
        CHECK(v->selected() == 0);
        v->setSlides({{"a"}, {"b"}});
        v->setAutoPlay(1000);
        auto saved = pinRef(v);
        open<Steps>("Steps");
        advance(1200);
        CHECK(!saved->mounted && saved->selected() == 0);
    }
    void steps() {
        auto v = open<Steps>("Steps");
        using S = Steps::Status;
        CHECK(v->count() == 4 && v->selected() == 1);
        CHECK(v->statusAt(0) == S::Complete && v->statusAt(1) == S::Active && v->statusAt(2) == S::Waiting);
        click(v, 352, 35);
        CHECK(v->selected() == 2 && page->eventCount() == 2);
        v->setStatus(S::Error);
        CHECK(v->statusAt(2) == S::Error);
        key(VK_END);
        v->next();
        CHECK(v->selected() == 3 && v->statusAt(2) == S::Complete);
        v->setStatus(S::Complete);
        CHECK(v->statusAt(3) == S::Complete);
        auto bar = page->findChildByClass<ToolBar>();
        CHECK(bar);
        click(bar, 220, 18);
        draw();
        CHECK(v->vertical());
        click(v, 40, v->frame.height * .35f);
        CHECK(v->selected() == 1);
        key(VK_UP);
        v->previous();
        CHECK(v->selected() == 0);
        v->setItems({});
        v->next();
        draw();
        CHECK(v->selected() == -1);
    }
    void navigationPane() {
        auto nav = open<NavigationPane>("NavigationPane");
        CHECK(nav->selected() == 0 && nav->getChildAsView(0)->visible);
        auto old = nav->getChildAsView(0);
        click(nav, 60, 116);
        draw();
        CHECK(!old->visible && nav->getChildAsView(1)->visible);
        auto notes = dynamic_cast<TextArea*>(nav->getChildAsView(1));
        CHECK(notes);
        insFocus()->focus(notes);
        notes->selectAll();
        type(L"内容保留");
        auto width = notes->frame.width;
        click(nav, 24, 18);
        draw();
        CHECK(nav->collapsed() && notes->frame.width > width && page->eventCount() == 3);
        key(VK_END);
        draw();
        CHECK(nav->getChildAsView(3)->visible && !nav->getChildAsView(1)->visible);
        nav->select(-1);
        CHECK(nav->selected() == 3);
        key(VK_RIGHT);
        key(VK_HOME);
        key(VK_DOWN);
        draw();
        CHECK(!nav->collapsed() && nav->selected() == 1 && notes->visible && notes->value == "内容保留");
        insFocus()->focus(notes);
        nav->select(0);
        CHECK(!insFocus()->isFocus(notes));
        nav->clear();
        CHECK(nav->selected() == -1 && nav->getChildrenCount() == 0);
    }
};
} // namespace
int main() {
    try {
        App_use()->processMessageList();
        insFocus();
        sinsHoverSentive();
        auto& heap = gc::default_heap();
        heap.collect();
        {
            Fixture test;
            test.catalog();
            test.inputs();
            test.data();
            test.layoutAndFeedback();
            test.contextMenu();
            test.richText();
            test.navigationPane();
            test.drawer();
            test.carousel();
            test.steps();
            test.notifications();
        }
        App_use()->processMessageList();
        heap.collect();
        CHECK(!insFocus()->getFocusNode() && !App_use()->windows->size());
        auto baseline = heap.stats().objects;
        {
            Fixture test;
            test.draw();
            test.page->focusSearch();
        }
        App_use()->processMessageList();
        heap.collect();
        CHECK(heap.stats().objects == baseline);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
