#include "Designer.h"
#include "Preview.h"
#include "Layout/LayoutGrid.h"
#include "Layout/LayoutAlign.h"
#include "View/EditText.h"
#include "View/Select.h"
#include "View/Switch.h"
#include "Naga/Utf8Util.h"
#include "Core/App.h"
#include "Layout/RowWrap.h"
#include "View/Button.h"
#include "View/ImageView.h"
#include "View/MenuNative.h"
#include "View/TextView.h"
#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
using namespace winrt::Windows::Data::Json;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

static ViewBase* find(Node* node, const std::string& key) {
    if (node->gocKey == key) return dynamic_cast<ViewBase*>(node);
    for (int i = 0; i < node->getChildrenCount(); ++i)
        if (auto* result = find(node->getChild(i), key)) return result;
    return nullptr;
}

static void frame(Window* window) {
    App_use()->processMessageList();
    App_use()->processDirtyReacts();
    window->layout();
    window->draw();
}

// Capture the real HMENU without entering the modal Windows menu loop.
static Ref<MenuNative> popup;
static int popupCount = 0;

static void captureMenu(MenuNative* menu, int, int) {
    popup = pinRef(menu);
    ++popupCount;
}

static int menuIndex(HMENU menu, const wchar_t* label) {
    for (int i = 0; i < GetMenuItemCount(menu); ++i) {
        wchar_t text[128]{};
        GetMenuStringW(menu, i, text, 128, MF_BYPOSITION);
        if (std::wstring_view(text) == label) return i;
    }
    return -1;
}

static void choose(Window* window, HMENU menu, const wchar_t* label) {
    int index = menuIndex(menu, label);
    CHECK(index >= 0);
    CHECK(popup->dispatchCommand(popup->root.get(), window, GetMenuItemID(menu, index)));
    popup = nullptr;
    frame(window);
}

static HMENU rightClick(Window* window, Vec2 pos) {
    auto hwnd = reinterpret_cast<HWND>(window->id);
    auto point = MAKELPARAM(int(pos.x), int(pos.y));
    popup = nullptr;
    popupCount = 0;
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, point);
    SendMessageW(hwnd, WM_RBUTTONDOWN, MK_RBUTTON, point);
    CHECK(!popup);
    SendMessageW(hwnd, WM_RBUTTONUP, 0, point);
    CHECK(popupCount == 1 && popup && popup->windowId == window->id);
    return reinterpret_cast<HMENU>(popup->id);
}

static void click(Window* window, const std::string& key) {
    auto* root = window->rootView.get();
    auto* view = dynamic_cast<View*>(find(root, key));
    if (!view) throw std::runtime_error("Missing control: " + key);
    auto rect = view->getViewRect_baseClient();
    std::cerr << key << " " << rect.toString() << '\n';
    CHECK(rect.w > 0 && rect.h > 0);
    int x = int(rect.centerX()), y = int(rect.centerY());
    auto* hit = root->hitTest(float(x), float(y));
    if (hit) std::cerr << "hit " << hit->getClassName() << " " << hit->gocKey << '\n';
    CHECK(hit && (hit == view || hit->getAncestorByClass<Button>() == view));
    auto hwnd = reinterpret_cast<HWND>(window->id);
    auto point = MAKELPARAM(x, y);
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, point);
    SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, point);
    frame(window);
    SendMessageW(hwnd, WM_LBUTTONUP, 0, point);
    frame(window);
}

static JsonObject savedRoot(const fs::path& project) {
    std::ifstream file(project / "NewPrefab.prefab", std::ios::binary);
    CHECK(file.good());
    std::string text((std::istreambuf_iterator<char>(file)), {});
    std::cerr << text << '\n';
    return JsonObject::Parse(winrt::to_hstring(text)).GetNamedObject(L"root");
}

static void checkDesigner(Window* window, const fs::path& project) {
    frame(window);
    auto* root = window->rootView.get();
    CHECK(find(root, "node:1") && find(root, "node:2"));
    for (auto label : {"文件", "编辑", "窗口", "关于"}) {
        auto* item = dynamic_cast<Button*>(find(root, label));
        CHECK(item && item->findNodeByClass<TextView>());
        CHECK(item->findNodeByClass<TextView>()->color == 0xff21383c);
        auto rect = item->getViewRect_baseClient();
        SendMessageW(reinterpret_cast<HWND>(window->id), WM_MOUSEMOVE, 0,
                     MAKELPARAM(int(rect.centerX()), int(rect.centerY())));
        CHECK(item->hover && item->backgroundColor == 0xffdce9e8);
        CHECK(item->findNodeByClass<TextView>()->color == 0xff21383c);
    }
    for (auto key : {"project-folder", "save", "add-button", "add-text", "add-panel", "choose-type", "remove"}) {
        auto* tool = dynamic_cast<Button*>(find(root, key));
        CHECK(tool && tool->label.empty() && tool->icon);
    }
    auto* cards = dynamic_cast<RowWrap*>(find(root, "project-cards"));
    CHECK(cards && cards->getChildrenViewCount() == 12);
    auto* first = cards->getChildViewAt(0);
    auto* second = cards->getChildViewAt(1);
    auto* last = cards->getChildViewAt(11);
    CHECK(second->frame.x > first->frame.x && first->frame.y == second->frame.y);
    CHECK(last->frame.y > first->frame.y);
    CHECK(!find(root, "project-actions") && !find(root, "choose-child"));
    for (int i = 0; i < cards->getChildrenViewCount(); ++i) {
        auto* card = cards->getChildViewAt(i);
        CHECK(card->frame.width == 112 && card->frame.height == 92);
        auto* icon = dynamic_cast<ImageView*>(find(card, "icon"));
        auto* name = dynamic_cast<TextView*>(find(card, "filename"));
        CHECK(icon && icon->_img && name && !name->text.empty());
        CHECK(icon->frame.y + icon->frame.height <= name->frame.y);
        CHECK(name->frame.y + name->frame.height <= card->frame.height);
    }
    auto menu = rightClick(window, first->localToWorld(56, 24));
    CHECK(menuIndex(menu, L"复制路径") >= 0 && menuIndex(menu, L"删除…") >= 0);
    CHECK(menuIndex(menu, L"新建 Prefab") >= 0 && menuIndex(menu, L"打开") < 0);
    menu = rightClick(window, first->localToWorld(116, 24)); // gap between cards
    CHECK(menuIndex(menu, L"删除…") < 0 && menuIndex(menu, L"返回上级") < 0);
    choose(window, menu, L"新建目录");
    CHECK(fs::is_directory(project / "NewFolder"));
    auto* folder = cards->getChildViewAt(0);
    menu = rightClick(window, find(folder, "filename")->localToWorld(4, 4));
    CHECK(cards->getChildrenViewCount() == 13);
    choose(window, menu, L"打开");
    CHECK(cards->getChildrenViewCount() == 0);
    auto* panel = find(root, "project");
    CHECK(panel);
    menu = rightClick(window, panel->localToWorld(60, 70));
    CHECK(menuIndex(menu, L"删除…") < 0);
    choose(window, menu, L"新建 Prefab");
    CHECK(fs::exists(project / "NewFolder" / "NewPrefab.prefab"));
    menu = rightClick(window, cards->getChildViewAt(0)->localToWorld(56, 24));
    CHECK(menuIndex(menu, L"打开") >= 0);
    choose(window, menu, L"返回上级");
    CHECK(cards->getChildrenViewCount() == 13);
    click(window, "add-button");
    menu = rightClick(window, panel->localToWorld(123, 70));
    choose(window, menu, L"新建 Prefab");
    auto children = savedRoot(project).GetNamedArray(L"children");
    CHECK(children.Size() == 2);
    auto button = children.GetObjectAt(1);
    CHECK(button.GetNamedString(L"name") == L"Button3");
    CHECK(button.GetNamedArray(L"children").Size() == 0);
    CHECK(find(root, "node:3") && !find(root, "node:4"));
    click(window, "node:1");
    menu = rightClick(window, find(root, "node:3")->localToWorld(20, 15));
    CHECK(menuIndex(menu, L"删除节点") >= 0);
    auto types = GetSubMenu(menu, menuIndex(menu, L"添加子节点"));
    CHECK(types && GetMenuItemCount(types) == 29);
    choose(window, types, L"TextView");
    click(window, "save");
    auto nested = savedRoot(project).GetNamedArray(L"children").GetObjectAt(1).GetNamedArray(L"children");
    CHECK(nested.Size() == 1 && nested.GetObjectAt(0).GetNamedString(L"name") == L"TextView4");
    CHECK(find(root, "node:4") && !find(root, "node:5"));
    for (auto type : {"LayoutLinear", "LayoutGrid", "RowWrap", "Switch", "TreeSelfCtrlView"}) {
        click(window, "choose-type");
        click(window, std::string("type:") + type);
        CHECK(!find(root, "view-types"));
    }
    click(window, "save");
    auto parent = savedRoot(project).GetNamedArray(L"children").GetObjectAt(1).GetNamedArray(L"children").GetObjectAt(0);
    for (auto type : {L"LayoutLinear", L"LayoutGrid", L"RowWrap", L"Switch", L"TreeSelfCtrlView"}) {
        auto kids = parent.GetNamedArray(L"children");
        CHECK(kids.Size() == 1);
        parent = kids.GetObjectAt(0);
        CHECK(parent.GetNamedString(L"type") == type);
    }
    auto* scene = find(root, "scene");
    CHECK(scene);
    auto* titleView = dynamic_cast<TextView*>(find(scene, "preview:2:TextView"));
    CHECK(titleView && titleView->text == "Hello Ink");
    CHECK(dynamic_cast<Button*>(find(scene, "preview:3:Button")));
    CHECK(dynamic_cast<Switch*>(find(scene, "preview:8:Switch")));
    menu = rightClick(window, titleView->localToWorld(10, 10));
    choose(window, GetSubMenu(menu, menuIndex(menu, L"添加子节点")), L"Switch");
    click(window, "save");
    auto title = savedRoot(project).GetNamedArray(L"children").GetObjectAt(0);
    CHECK(title.GetNamedArray(L"children").GetObjectAt(0).GetNamedString(L"type") == L"Switch");
}

static void drag(Window* window, Vec2 from, Vec2 to) {
    auto hwnd = reinterpret_cast<HWND>(window->id);
    auto start = MAKELPARAM(int(from.x), int(from.y));
    auto finish = MAKELPARAM(int(to.x), int(to.y));
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, start);
    SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, start);
    frame(window);
    SendMessageW(hwnd, WM_MOUSEMOVE, MK_LBUTTON, finish);
    frame(window);
    SendMessageW(hwnd, WM_LBUTTONUP, 0, finish);
    frame(window);
}

static void checkLayouts(Window* window, const fs::path& project) {
    auto* root = window->rootView.get();
    auto file = project / "NewPrefab.prefab";
    auto open = [&] { click(window, "entry:" + Utf8Util::toutf8(file.wstring())); };
    auto preview = [&](const std::string& key) {
        auto* view = find(find(root, "scene"), "preview:" + key);
        if (!view || !view->mounted) throw std::runtime_error("Missing preview: " + key);
        return view;
    };
    auto edit = [&](int field, const std::string& value) {
        auto* row = find(root, "field:" + std::to_string(field));
        CHECK(row);
        auto* input = dynamic_cast<EditText*>(find(row, "input"));
        CHECK(input);
        input->set_value(value, true);
    };
    for (int i = 0; i < 12; ++i) fs::remove(project / (std::to_string(i) + ".txt"));
    click(window, "save");
    std::ofstream(file) << R"({"format":"InkPrefab","version":2,"root":{
        "id":1,"type":"LayoutLinear","width":210,"height":160,"x":20,"y":20,"children":[
        {"id":2,"type":"Button","width":80,"height":30},
        {"id":3,"type":"TextView","width":80,"height":30},
        {"id":4,"type":"Switch","width":60,"height":30}]}})";
    open();
    CHECK(dynamic_cast<LayoutLinear*>(preview("1:LayoutLinear")));
    auto button = [&] { return preview("2:Button"); };
    auto text = [&] { return preview("3:TextView"); };
    auto toggle = [&] { return preview("4:Switch"); };
    CHECK(button()->frame.x < text()->frame.x && button()->frame.y == text()->frame.y);
    auto* direction = dynamic_cast<Select*>(find(find(root, "field:7"), "choice"));
    CHECK(direction);
    direction->setValue(1);
    direction->fire_onChanged();
    click(window, "apply");
    CHECK(text()->frame.y == button()->frame.y + 30 && text()->frame.x == button()->frame.x);
    drag(window, button()->localToWorld(10, 10), text()->localToWorld(10, 10));
    CHECK(text()->frame.y < button()->frame.y && !find(root, "field:2"));
    click(window, "save");
    CHECK(savedRoot(project).GetNamedString(L"direction") == L"column");
    CHECK(savedRoot(project).GetNamedArray(L"children").GetObjectAt(0).GetNamedNumber(L"id") == 3);
    open();
    CHECK(text()->frame.y < button()->frame.y);
    edit(1, "LayoutGrid");
    click(window, "apply");
    edit(10, "2");
    edit(11, "10");
    edit(12, "6");
    click(window, "apply");
    CHECK(dynamic_cast<LayoutGrid*>(preview("1:LayoutGrid")));
    CHECK(button()->frame.x == 110 && toggle()->frame.y == 36);
    click(window, "save");
    edit(1, "RowWrap");
    click(window, "apply");
    CHECK(dynamic_cast<RowWrap*>(preview("1:RowWrap")));
    CHECK(button()->frame.x == 80 && toggle()->frame.y == 30);
    open();
    CHECK(dynamic_cast<LayoutGrid*>(preview("1:LayoutGrid")));
    CHECK(button()->frame.x == 110 && toggle()->frame.y == 36);
    edit(1, "LayoutAlign");
    click(window, "apply");
    edit(13, "0.5");
    edit(14, "1");
    click(window, "apply");
    CHECK(dynamic_cast<LayoutAlign*>(preview("1:LayoutAlign")));
    CHECK(text()->frame.x == 65 && text()->frame.y == 130);
    std::ofstream(file) << R"({"format":"InkPrefab","version":1,"root":{
        "id":1,"type":"View","x":20,"y":20,"children":[
        {"id":2,"type":"View","x":40,"y":30,"children":[
        {"id":3,"type":"TextView","x":51,"y":45,"width":80,"height":30}]}]}})";
    open();
    CHECK(text()->frame.x == 11 && text()->frame.y == 15);
    drag(window, text()->localToWorld(5, 5), text()->localToWorld(25, 15));
    CHECK(text()->frame.x == 31 && text()->frame.y == 25);
    click(window, "save");
    open();
    CHECK(text()->frame.x == 31 && text()->frame.y == 25);

    // Overlap the controls so all types are within the scene clip during the draw pass.
    std::ofstream catalog(file);
    catalog << R"({"format":"InkPrefab","version":2,"root":{
        "id":1,"type":"View","x":20,"y":20,"width":400,"height":300,"children":[)";
    int id = 2;
    for (const auto& type : previewTypes()) {
        if (id > 2) catalog << ',';
        catalog << "{\"id\":" << id++ << ",\"type\":\"" << type.name << "\",\"x\":0,\"y\":0,\"width\":180,\"height\":80}";
    }
    catalog << "]}}";
    catalog.close();
    open();
    id = 2;
    for (const auto& type : previewTypes()) {
        auto* view = preview(std::to_string(id++) + ":" + type.name);
        if (!(view->frame.width > 0 && view->frame.height > 0))
            throw std::runtime_error(std::string("Empty layout: ") + type.name);
    }
}

int main() {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    auto project = fs::temp_directory_path() / ("ink-designer-" + std::to_string(GetCurrentProcessId()));
    if (!fs::create_directory(project)) return 1;
    int result = 0;
    for (int i = 0; i < 12; ++i) std::ofstream(project / (std::to_string(i) + ".txt"));
    auto window = createDesignerWindow(project, captureMenu);
    try {
        checkDesigner(window.get(), project);
        checkLayouts(window.get(), project);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        result = 1;
    } catch (const winrt::hresult_error& e) {
        std::cerr << winrt::to_string(e.message()) << '\n';
        result = 1;
    }
    popup = nullptr;
    window->close();
    fs::remove_all(project);
    return result;
}
