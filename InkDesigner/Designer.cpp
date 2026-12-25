#include "Designer.h"
#include "Preview.h"
#include "Core/MouseEvent.h"
#include "Core/Clipboard.h"
#include "Core/Canvas.h"
#include "Layout/LayoutLinear.h"
#include "Layout/RowWrap.h"
#include "View/MenuNative.h"
#include "View/Button.h"
#include "View/DockLayout.h"
#include "View/EditText.h"
#include "View/ImageView.h"
#include "View/TextView.h"
#include "View/ScrollArea.h"
#include "View/Select.h"
#include "Naga/Utf8Util.h"
#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <format>
#include <unordered_set>

namespace fs = std::filesystem;

static const char* viewLabel(const char* type) {
    return std::string_view(type) == "TreeSelfCtrlView" ? "TreeView (TreeSelfCtrlView)" : type;
}

class DesignerIconAtlas final : public GuiObject {
    gc::GcMap<int, Image> images{this};
public:
    Ref<Canvas> canvas{this};

    Ref<Image> get(int glyph) {
        if (auto cached=images.get(glyph)) return cached;
        constexpr int side=48, columns=30, tones=4, stride=side*4;
        auto module=GetModuleHandleW(nullptr);
        auto resource=FindResourceW(module,MAKEINTRESOURCEW(102),RT_RCDATA);
        if (!resource || SizeofResource(module,resource)!=columns*stride*side*tones) return {};
        auto pixels=static_cast<const unsigned char*>(LockResource(LoadResource(module,resource)));
        if (!pixels || glyph<0 || glyph>=columns || !canvas) return {};
        unsigned char tile[side*stride]{};
        for (int y=0;y<side;y++)
            std::memcpy(tile+y*stride,pixels+(y*columns+glyph)*stride,stride);
        auto image=canvas->createImageRGBA(side,side,tile);
        if (image) images.set(glyph,image);
        return image;
    }
};

class SceneView final : public View {
public:
    Ref<Drag> drag{this, gc::make<Drag>()};
    void draw_self(Canvas* canvas) override;
    void draw_children(Canvas* canvas) override;
    void onEvent(Event* event) override;
    const char* getClassName() const override { return "InkDesignerScene"; }
};

class Designer final : public LayoutLinear {
public:
    Ref<DesignerIconAtlas> icons{this, gc::make<DesignerIconAtlas>()};
    enum Field { Name, Type, X, Y, Width, Height, Text, Direction, Align, Justify, Columns, ColGap, RowGap, AlignX, AlignY, FieldCount };
    std::array<std::string, FieldCount> draft;
    std::string status = "就绪";
    struct Entry { fs::path path; bool directory; };
    Ref<DesignNode> root{this};
    Ref<DesignNode> selected{this};
    fs::path projectRoot;
    fs::path currentDirectory;
    fs::path openedPrefab;
    int nextId = 2;
    bool dirty = false;
    bool showTypes = false;
    DesignerMenuPresenter presentMenu = nullptr;

    Designer() {
        root = gc::make<DesignNode>();
        root->id = 1; root->setType("Panel"); root->name = "Root"; root->width = 640; root->height = 420;
        root->x = root->y = 20;
        auto title = gc::make<DesignNode>();
        title->id=2; title->type="TextView"; title->name="Title";
        title->text="Hello Ink"; title->x=40; title->y=32;
        title->width=220; title->height=42; title->parent=root;
        root->children->push(title);
        selected=pinRef(root.get()); nextId=3;
        syncDraft();
        initInnerReact();
    }

    void react() override;
    void buildDock(DockLayout& dock);
    ViewBase* dockContent(DockItem* item, ViewBase& parent);
    void dockHead(DockItem* item, ViewBase& parent, int index);
    void renderHierarchy(LayoutLinear& o, DesignNode& node, int depth);
    void renderProperties(LayoutLinear& o);
    void renderProject(LayoutLinear& o);
    void openEntry(const Entry& entry);
    void showProjectMenu(MouseEvent* mouse, Entry entry = {});
    void showNodeMenu(MouseEvent* mouse, DesignNode* node);
    void showMenu(MenuNativeItem* items, float x, float y);
    void syncDraft();
    void select(DesignNode* node);
    void reorderSelected(Vec2 pos);
    void moveSelected(float dx, float dy);
    void addNode(const std::string& type);
    void removeSelected();
    void updateProperties();
    void savePrefab();
    void openPrefab(const fs::path& path);
    void createPrefab();
    void createFolder();
    void deleteProjectItem(const fs::path& path);
    void enterDirectory(const fs::path& path);
    void refreshProject();
    void chooseProject();
    void setStatus(const std::string& value);
    bool parsePrefab(const fs::path& path);

    enum class Action { Save, AddButton, AddText, AddPanel, ChooseType, Remove, ChooseProject, Up, Folder, Prefab, Maximize, Restore, About };
    void appendAction(MenuNativeItem* items, const char* label, Action action);
    void renderMenuBar(LayoutLinear& o);
    void renderTypePicker(LayoutLinear& o);
    void toolbarAction(Action action);
    void configureButton(Button& button, const std::string& text, Action action, int glyph = -1, bool primary = false);
};

static winrt::Windows::Data::Json::JsonObject nodeToJson(const DesignNode& node) {
    using namespace winrt::Windows::Data::Json;
    JsonObject object;
    object.SetNamedValue(L"id", JsonValue::CreateNumberValue(node.id));
    object.SetNamedValue(L"type", JsonValue::CreateStringValue(winrt::to_hstring(node.type)));
    object.SetNamedValue(L"name", JsonValue::CreateStringValue(winrt::to_hstring(node.name)));
    object.SetNamedValue(L"x", JsonValue::CreateNumberValue(node.x));
    object.SetNamedValue(L"y", JsonValue::CreateNumberValue(node.y));
    object.SetNamedValue(L"width", JsonValue::CreateNumberValue(node.width));
    object.SetNamedValue(L"height", JsonValue::CreateNumberValue(node.height));
    object.SetNamedValue(L"text", JsonValue::CreateStringValue(winrt::to_hstring(node.text)));
    if (node.linear()) {
        object.SetNamedValue(L"direction", JsonValue::CreateStringValue(winrt::to_hstring(node.direction)));
        object.SetNamedValue(L"justifyContent", JsonValue::CreateStringValue(winrt::to_hstring(node.justifyContent)));
    }
    if (node.linear() || node.type == "RowWrap")
        object.SetNamedValue(L"alignItems", JsonValue::CreateStringValue(winrt::to_hstring(node.alignItems)));
    if (node.type == "LayoutGrid") object.SetNamedValue(L"colCount", JsonValue::CreateNumberValue(node.colCount));
    if (node.type == "LayoutGrid" || node.type == "RowWrap") {
        object.SetNamedValue(L"colGap", JsonValue::CreateNumberValue(node.colGap));
        object.SetNamedValue(L"rowGap", JsonValue::CreateNumberValue(node.rowGap));
    }
    if (node.type == "LayoutAlign") {
        object.SetNamedValue(L"alignX", JsonValue::CreateNumberValue(node.alignX));
        object.SetNamedValue(L"alignY", JsonValue::CreateNumberValue(node.alignY));
    }
    JsonArray children;
    for (int i = 0; i < node.children->size(); ++i)
        children.Append(nodeToJson(*node.children->get(i)));
    object.SetNamedValue(L"children", children);
    return object;
}

static Ref<DesignNode> nodeFromJson(
    const winrt::Windows::Data::Json::JsonObject& object, DesignNode* parent, bool absolute) {
    auto node=gc::make<DesignNode>();
    node->id=int(object.GetNamedNumber(L"id",0));
    node->setType(winrt::to_string(object.GetNamedString(L"type",L"View")));
    node->name=winrt::to_string(object.GetNamedString(L"name",L"Node"));
    node->x=float(object.GetNamedNumber(L"x",80));
    node->y=float(object.GetNamedNumber(L"y",70));
    node->width=float(object.GetNamedNumber(L"width",180));
    node->height=float(object.GetNamedNumber(L"height",80));
    node->text=winrt::to_string(object.GetNamedString(L"text",L""));
    node->direction = winrt::to_string(object.GetNamedString(L"direction", winrt::to_hstring(node->direction)));
    node->alignItems = winrt::to_string(object.GetNamedString(L"alignItems", winrt::to_hstring(node->alignItems)));
    node->justifyContent = winrt::to_string(object.GetNamedString(L"justifyContent", L"start"));
    node->colCount = int(std::clamp(object.GetNamedNumber(L"colCount", 3), 1., 1024.));
    node->colGap = std::max(0.f, float(object.GetNamedNumber(L"colGap", node->colGap)));
    node->rowGap = std::max(0.f, float(object.GetNamedNumber(L"rowGap", node->rowGap)));
    node->alignX = std::clamp(float(object.GetNamedNumber(L"alignX", 0)), 0.f, 1.f);
    node->alignY = std::clamp(float(object.GetNamedNumber(L"alignY", 0)), 0.f, 1.f);
    node->parent=pinRef(parent);
    auto children=object.GetNamedArray(L"children",nullptr);
    if (children) {
        for (auto value : children) {
            auto child=value.GetObjectW();
            node->children->push(nodeFromJson(child,node.get(),absolute));
        }
    }
    // Convert v1 coordinates after the children have used this node's original origin.
    if (absolute && parent) {
        node->x -= parent->x;
        node->y -= parent->y;
    }
    return node;
}

static void flatten(DesignNode* node, std::vector<DesignNode*>& out) {
    out.push_back(node);
    for (int i = 0; i < node->children->size(); ++i)
        flatten(node->children->get(i),out);
}

void SceneView::draw_self(Canvas* canvas) {
    View::draw_self(canvas);
    canvas->save();
    for (int x=0;x<frame.width;x+=20) { canvas->strokeColor(220,228,230,255); canvas->strokeWidth(1); canvas->beginPath(); canvas->moveTo(float(x),0); canvas->lineTo(float(x),frame.height); canvas->stroke(); }
    for (int y=0;y<frame.height;y+=20) { canvas->strokeColor(220,228,230,255); canvas->strokeWidth(1); canvas->beginPath(); canvas->moveTo(0,float(y)); canvas->lineTo(frame.width,float(y)); canvas->stroke(); }
    canvas->restore();
}

// Use the transform recorded by Ink during drawing, including internal slots and scroll offsets.
static bool previewBounds(DesignNode* node, Rect& bounds) {
    if (!node || !node->preview || !node->preview->mounted || !node->preview->visible) return false;
    bounds = node->preview->get_abs_rect();
    for (auto* p = node->preview->parent.get(); p; p = p->parent.get()) {
        if (dynamic_cast<SceneView*>(p)) return bounds.w > 0 && bounds.h > 0;
        auto* view = dynamic_cast<View*>(p);
        if (!view) continue;
        if (!view->visible) return false;
        if (!view->needClip && !dynamic_cast<ScrollArea*>(view)) continue;
        auto clip = view->get_abs_rect();
        float right = std::min(clip.right(), bounds.right());
        float bottom = std::min(clip.bottom(), bounds.bottom());
        bounds.x = std::max(clip.x, bounds.x);
        bounds.y = std::max(clip.y, bounds.y);
        bounds.w = right - bounds.x;
        bounds.h = bottom - bounds.y;
    }
    return false;
}

static DesignNode* hitNode(DesignNode* node, float x, float y) {
    for (int i = node->children->size() - 1; i >= 0; --i)
        if (auto* child = hitNode(node->children->get(i), x, y)) return child;
    Rect bounds;
    return previewBounds(node, bounds) && bounds.containsPosition(x, y) ? node : nullptr;
}

void SceneView::draw_children(Canvas* canvas) {
    View::draw_children(canvas);
    auto* designer = getAncestorByClass<Designer>();
    Rect bounds;
    if (!designer || !previewBounds(designer->selected.get(), bounds)) return;
    auto start = worldToLocal(bounds.x, bounds.y);
    auto end = worldToLocal(bounds.right(), bounds.bottom());
    canvas->beginPath();
    canvas->strokeColorByInt32(0xff0a8b75);
    canvas->strokeWidth(2);
    canvas->rect(start.x, start.y, end.x - start.x, end.y - start.y);
    canvas->stroke();
}

void SceneView::onEvent(Event* event) {
    auto mouse=dynamic_cast<MouseEvent*>(event);
    if (!mouse || mouse->isCapture) return;
    const bool context = mouse->button == 2 && mouse->isClick();
    if (!context && !(mouse->button == 0 && mouse->isMouseDown)) return;
    auto* designer = getAncestorByClass<Designer>();
    if (!designer) return;
    auto* node = hitNode(designer->root.get(), mouse->clientX, mouse->clientY);
    if (context) {
        if (node) designer->showNodeMenu(mouse, node);
        return;
    }
    designer->select(node ? node : designer->root.get());
    if (node) drag->onMouseDown(mouse);
    mouse->stopPropagation();
}

void Designer::configureButton(Button& button, const std::string& text, Action action, int glyph, bool primary) {
    button.setLabel(glyph < 0 ? text : "");
    button.height = 30;
    button.fontSize = 13;
    button.padding.setAxis(0, 10);
    button.normalBg = primary ? 0xff0a806c : 0xffe7eff0;
    button.hoverBg = primary ? 0xff086b5b : 0xffd8e6e7;
    button.labelColor = primary ? 0xffffffff : 0xff21383c;
    button.onClick = CLOSURE([self=pinRef(this), action](MouseEvent* mouse) {
        if (mouse->button == 0) self->toolbarAction(action);
    });
    if (glyph >= 0) {
        button.width = 34;
        button.padding.setAll(3);
        button.setIcon(icons->get(glyph).get());
    }
}

void Designer::buildDock(DockLayout& dock) {
    auto top=mkDockItemSplitter(dock.root.get(),"top",true);
    auto left=mkDockItem(top.get(),"hierarchy"); left->width=230;
    auto middle=mkDockItem(top.get(),"scene"); middle->weight=1;
    auto right=mkDockItem(top.get(),"properties"); right->width=290;
    auto bottom=mkDockItem(dock.root.get(),"project"); bottom->width=190;
    dock.root->isHorizontal=false; dock.root->width=0;
    dock.tabHeadBg=0xffe6eeee;
    dock.cbRenderItemContentView=CLOSURE([self=pinRef(this)](DockItem* item,ViewBase& parent){return self->dockContent(item,parent);});
    dock.cbRenderItemHeadView=CLOSURE([self=pinRef(this)](DockItem* item,ViewBase& parent,int index){self->dockHead(item,parent,index);});
}

ViewBase* Designer::dockContent(DockItem* item, ViewBase& parent) {
    auto& o = parent;
    ViewBase* view = nullptr;
    if (item->id == "scene") {
        RN(SceneView, item->id) {
            view = &o;
            o.backgroundColor = 0xffeef2f3;
            o.hitTestType = "nochildren";
            o.needClip = true;
            RN(LayoutLinearCell) { o.grow = 1; } REND;
            renderPreview(o, *root);
            if (o.created) o.drag->onDrag = CLOSURE([self=pinRef(this)](Drag* drag) {
                if (!self->selected->positioned()) {
                    if (drag->isDragStart) drag->data = self->selected;
                    if (drag->isDragEnd && drag->data) {
                        if (drag->data.get() == self->selected.get()) self->reorderSelected(drag->currentClientPos);
                        drag->data = nullptr;
                    }
                    return;
                }
                if (drag->isDragStart) {
                    auto delta = drag->currentClientPos.sub(drag->downClientPos);
                    self->moveSelected(delta.x, delta.y);
                } else if (drag->isDragging) {
                    self->moveSelected(drag->deltaPos.x, drag->deltaPos.y);
                }
            });
        } REND;
    } else if (item->id == "hierarchy") {
        RN(LayoutLinear, item->id) {
            view = &o;
            o.column().aiMaxOrStretch();
            o.backgroundColor = 0xfff8fbfb;
            o.padding.setAll(7);
            RN(LayoutLinearCell) { o.grow = 1; } REND;
            RN(ScrollArea, "tree") {
                o.column().aiMaxOrStretch();
                o.useMaxWidthConstraint = true;
                RN(LayoutLinearCell) { o.grow = 1; } REND;
                renderHierarchy(o, *root, 0);
            } REND;
        } REND;
    } else {
        RN(ScrollArea, item->id) {
            view = &o;
            o.column().aiStretch();
            o.useMaxWidthConstraint = true;
            o.backgroundColor = 0xfff8fbfb;
            o.padding.setAll(7);
            RN(LayoutLinearCell) { o.grow = 1; } REND;
            if (item->id == "properties") renderProperties(o);
            else if (item->id == "project") renderProject(o);
        } REND;
    }
    return view;
}

void Designer::dockHead(DockItem* item, ViewBase& parent, int index) {
    auto& o = parent;
    bool active = item->parent->tabActiveIndex == index;
    if (auto* head = dynamic_cast<View*>(&o)) {
        head->height = 30;
        head->backgroundColor = active ? 0xfff8fbfb : 0;
    }
    auto title=item->id=="hierarchy"?"层级":item->id=="scene"?"场景":item->id=="properties"?"属性":"项目";
    RN(TextView, "title-" + item->id) {
        o.setText(title);
        o.fontSize = 13;
        o.color = active ? 0xff087966 : 0xff40585c;
        o.padding.setAxis(0,12);
    } REND;
}

void Designer::renderHierarchy(LayoutLinear& o, DesignNode& node, int depth) {
    RN(Button, std::format("node:{}", node.id)) {
        o.height = 30;
        o.jcs();
        o.needClip = true;
        o.hitTestType = "nochildren";
        o.padding.setAxis(0, 8);
        o.padding.left += std::min(depth, 8) * 14;
        o.fontSize = 13;
        o.setLabel(node.name + "  [" + node.type + "]");
        o.labelColor = &node == selected.get() ? 0xff087966 : 0xff243a3d;
        o.normalBg = &node == selected.get() ? 0xffd8f0ea : 0;
        o.hoverBg = &node == selected.get() ? o.normalBg : 0xffe4efef;
        o.onClick = CLOSURE([self=pinRef(this), target=pinRef(&node)](MouseEvent* mouse) {
            if (mouse->button == 0) self->select(target.get());
            else if (mouse->button == 2) self->showNodeMenu(mouse, target.get());
        });
    } REND;
    for (int i = 0; i < node.children->size(); ++i)
        renderHierarchy(o, *node.children->get(i), depth + 1);
}

void Designer::renderProperties(LayoutLinear& o) {
    if (!selected) return;
    static constexpr const char* labels[] = {"Name", "Type", "X", "Y", "Width", "Height", "Text",
        "Direction", "Align items", "Justify", "Columns", "Col gap", "Row gap", "Align X (0–1)", "Align Y (0–1)"};
    static_assert(std::size(labels) == FieldCount);
    const bool wrap = selected->type == "RowWrap", grid = selected->type == "LayoutGrid";
    for (int field = 0; field < FieldCount; ++field) {
        if ((field == X || field == Y) && !selected->positioned()) continue;
        if ((field == Direction || field == Justify) && !selected->linear()) continue;
        if (field == Align && !selected->linear() && !wrap) continue;
        if (field == Columns && !grid) continue;
        if ((field == ColGap || field == RowGap) && !grid && !wrap) continue;
        if ((field == AlignX || field == AlignY) && selected->type != "LayoutAlign") continue;
        RN(LayoutLinear, std::format("field:{}", field)) {
            o.height = 38;
            o.alignItems = "center";
            RN(TextView, "label") {
                o.width = 84;
                o.fontSize = 12;
                o.color = 0xff5f7478;
                o.setText(labels[field]);
            } REND;
            if (field == Direction || field == Align || field == Justify) {
                RN(Select, "choice") {
                    RN(LayoutLinearCell) { o.grow = 1; } REND;
                    o.height = 30;
                    if (field == Direction) o.options = {"row", "column", "row-reverse", "column-reverse"};
                    else if (field == Justify) o.options = {"start", "center", "end", "space-between", "space-around", "space-evenly"};
                    else {
                        o.options = {"start", "center", "end"};
                        if (!wrap) o.options.insert(o.options.end(), {"stretch", "maxOrStretch"});
                    }
                    o.value = int(std::ranges::find(o.options, draft[field]) - o.options.begin());
                    o.onChanged = CLOSURE([self=pinRef(this), field](int, std::string value) {
                        self->draft[field] = value;
                    });
                } REND;
            } else RN(EditText, "input") {
                RN(LayoutLinearCell) { o.grow = 1; } REND;
                o.height = 30;
                o.font_size = 13;
                o.padding.setAxis(0, 8);
                o.border.setAll(1, 0xffccd8da);
                o.radius.setAll(4);
                o.setValue_notInFocus(draft[field]);
                o.onValueChanged = CLOSURE([self=pinRef(this), field](EditText* input) {
                    self->draft[field] = input->value;
                });
            } REND;
        } REND;
    }
    RN(Button, "apply") {
        o.setLabel("应用");
        o.height = 32;
        o.normalBg = 0xff0a806c;
        o.hoverBg = 0xff086b5b;
        o.labelColor = 0xffffffff;
        o.onClick = CLOSURE([self=pinRef(this)](MouseEvent*) { self->updateProperties(); });
    } REND;
}

void Designer::showMenu(MenuNativeItem* items, float x, float y) {
    auto popup = MenuNative::mk(items);
    popup->windowId = getWindow()->id;
    if (presentMenu) presentMenu(popup.get(), int(x), int(y));
    else popup->showAt(int(x), int(y));
}

void Designer::appendAction(MenuNativeItem* items, const char* label, Action action) {
    mkMenuNativeItem(items, label, CLOSURE([self=pinRef(this), action](MenuNativeItem*) {
        self->toolbarAction(action);
    }));
}

void Designer::showNodeMenu(MouseEvent* mouse, DesignNode* node) {
    mouse->stopPropagation();
    if (selected.get() != node) select(node);
    auto items = mkMenuNativeItem(nullptr, "");
    auto add = mkMenuNativeItem(items.get(), "添加子节点");
    for (auto [type, render] : previewTypes()) {
        mkMenuNativeItem(add.get(), viewLabel(type), CLOSURE([self=pinRef(this), type](MenuNativeItem*) {
            self->showTypes = false;
            self->addNode(type);
        }));
    }
    if (node->parent) appendAction(items.get(), "删除节点", Action::Remove);
    showMenu(items.get(), mouse->clientX, mouse->clientY);
}

void Designer::openEntry(const Entry& entry) {
    if (entry.directory) enterDirectory(entry.path);
    else if (entry.path.extension() == ".prefab") openPrefab(entry.path);
}

void Designer::showProjectMenu(MouseEvent* mouse, Entry entry) {
    mouse->stopPropagation();
    auto items = mkMenuNativeItem(nullptr, "");
    if (entry.directory || entry.path.extension() == ".prefab") {
        mkMenuNativeItem(items.get(), "打开", CLOSURE([self=pinRef(this), entry](MenuNativeItem*) {
            self->openEntry(entry);
        }));
    }
    if (currentDirectory != projectRoot) appendAction(items.get(), "返回上级", Action::Up);
    appendAction(items.get(), "新建目录", Action::Folder);
    appendAction(items.get(), "新建 Prefab", Action::Prefab);
    if (!entry.path.empty()) {
        mkMenuNativeItem(items.get(), "复制路径", CLOSURE([path=entry.path](MenuNativeItem*) {
            Clipboard_setText(Utf8Util::toutf8(path.wstring()).c_str());
        }));
        mkMenuNativeItem(items.get(), "删除…", CLOSURE([self=pinRef(this), path=entry.path](MenuNativeItem*) {
            self->deleteProjectItem(path);
        }));
    }
    showMenu(items.get(), mouse->clientX, mouse->clientY);
}

void Designer::renderProject(LayoutLinear& o) {
    o.cbOnEvent = CLOSURE([self=pinRef(this)](Event* event) {
        auto* mouse = dynamic_cast<MouseEvent*>(event);
        if (mouse && mouse->button == 2 && mouse->isClickInBubble()) self->showProjectMenu(mouse);
    });
    RN(TextView, "path") {
        o.setText(Utf8Util::toutf8(currentDirectory.wstring()));
        o.fontSize = 11;
        o.color = 0xff607579;
        o.setWrap(true);
        o.setMaxLine(2);
        o.height = 34;
    } REND;
    std::vector<Entry> entries;
    std::error_code ec;
    for (auto& entry : fs::directory_iterator(currentDirectory, ec))
        entries.push_back({entry.path(), entry.is_directory()});
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.directory != b.directory ? a.directory > b.directory : a.path.filename() < b.path.filename();
    });
    RN(RowWrap, "project-cards") {
      o.colGap = o.rowGap = 8;
      for (const auto& entry : entries) {
        RN(LayoutLinear, "entry:" + Utf8Util::toutf8(entry.path.wstring())) {
            o.column().aic();
            o.width = 112;
            o.height = 92;
            o.padding.setAll(7);
            o.hitTestType = "nochildren";
            o.cursor = entry.directory || entry.path.extension() == ".prefab" ? "pointer" : "unset";
            o.backgroundColor = o.hover ? 0xffe4efef : 0xffffffff;
            o.cbOnHoverChanged = CLOSURE([card=pinRef(&o)]() {
                card->backgroundColor = card->hover ? 0xffe4efef : 0xffffffff;
                card->invalidDraw();
            });
            o.border.setAll(1, 0xffcddcdd);
            o.radius.setAll(5);
            o.cbOnEvent = CLOSURE([self=pinRef(this), entry](Event* event) {
                auto* mouse = dynamic_cast<MouseEvent*>(event);
                if (!mouse || !mouse->isClickInBubble()) return;
                if (mouse->button == 2) self->showProjectMenu(mouse, entry);
                else if (mouse->button == 0) self->openEntry(entry);
            });
            RN(ImageView, "icon") {
                constexpr int folder = 19, prefab = 11, file = 27;
                o._img = icons->get(entry.directory ? folder : entry.path.extension() == ".prefab" ? prefab : file);
                o.setImageMode(ImageMode_Contain);
                o.width = o.height = 36;
                o.margin.bottom = 5;
            } REND;
            RN(TextView, "filename") {
                o.setText(Utf8Util::toutf8(entry.path.filename().wstring()));
                o.setTextAlign("center");
                o.setFontSize(12);
                o.color = 0xff243a3d;
                o.setWrap(true);
                o.setMaxLine(2);
                o.overflowEllipsis = true;
                o.needClip = true;
            } REND;
        } REND;
      }
    } REND;
}

void Designer::renderMenuBar(LayoutLinear& o) {
    struct Command { const char* label; Action action; };
    struct MenuGroup { const char* label; std::vector<Command> commands; };
    static const MenuGroup menus[] = {
        {"文件", {{"打开项目…", Action::ChooseProject}, {"新建 Prefab", Action::Prefab}, {"保存", Action::Save}}},
        {"编辑", {{"添加子节点…", Action::ChooseType}, {"删除所选节点", Action::Remove}}},
        {"窗口", {{"最大化", Action::Maximize}, {"还原窗口", Action::Restore}}},
        {"关于", {{"关于 Ink UI 设计器", Action::About}}}
    };
    RN(LayoutLinear, "menu-bar") {
        o.height = 28;
        o.backgroundColor = 0xfff4f7f7;
        for (const auto& group : menus) {
            RN(Button, group.label) {
                o.height = 28;
                o.setLabel(group.label);
                o.setLabelColor(0xff21383c);
                o.normalBg = 0;
                o.hoverBg = 0xffdce9e8;
                o.activeBg = 0xffc5dcd8;
                o.padding.setAxis(0, 12);
                o.onClick = CLOSURE([self=pinRef(this), anchor=pinRef(&o), menu=&group](MouseEvent* e) {
                    if (e->button != 0) return;
                    auto items = mkMenuNativeItem(nullptr, "");
                    for (const auto& cmd : menu->commands) self->appendAction(items.get(), cmd.label, cmd.action);
                    auto rect = anchor->getViewRect_baseClient();
                    self->showMenu(items.get(), rect.x, rect.bottom());
                });
            } REND;
        }
    } REND;
}

void Designer::renderTypePicker(LayoutLinear& o) {
    RN(RowWrap, "view-types") {
        o.colGap = o.rowGap = 4;
        for (auto [type, render] : previewTypes()) {
            RN(Button, std::string("type:") + type) {
                o.setLabel(viewLabel(type));
                o.height = 28;
                o.padding.setAxis(0, 8);
                o.onClick = CLOSURE([self=pinRef(this), type](MouseEvent* e) {
                    if (e->button != 0) return;
                    self->showTypes = false;
                    self->addNode(type);
                });
            } REND;
        }
    } REND;
}

void Designer::react() {
    startInnerReact();
    auto& o = *this;
    o.column().aiMaxOrStretch();
    o.backgroundColor=0xfff4f7f7;

    renderMenuBar(o);
    RN(LayoutLinear, "toolbar") {
        o.height = 46;
        o.padding.setAxis(0, 10);
        o.backgroundColor = 0xff20383c;
        RN(Button, "project-folder") { configureButton(o, "打开项目", Action::ChooseProject, 19); o.margin.right = 6; } REND;
        RN(Button, "save") { configureButton(o, "保存", Action::Save, 29, true); o.margin.right = 20; } REND;
        RN(Button, "add-button") { configureButton(o, "添加按钮", Action::AddButton, 8); o.margin.right = 5; } REND;
        RN(Button, "add-text") { configureButton(o, "添加文本", Action::AddText, 14); o.margin.right = 5; } REND;
        RN(Button, "add-panel") { configureButton(o, "添加面板", Action::AddPanel, 11); o.margin.right = 20; } REND;
        RN(Button, "choose-type") { configureButton(o, "选择控件类型", Action::ChooseType, 10); o.margin.right = 5; } REND;
        RN(Button, "remove") {
            configureButton(o, "删除节点", Action::Remove, 9);
            o.labelColor = 0xff9c3934;
            o.hoverBg = 0xffffe0dc;
        } REND;
        RN(TextView, "document") {
            RN(LayoutLinearCell) { o.grow = 1; } REND;
            auto name = openedPrefab.empty() ? std::string("未命名 Prefab") : Utf8Util::toutf8(openedPrefab.filename().wstring());
            o.setText(name + (dirty ? "  • 未保存" : ""));
            o.setTextAlign("right");
            o.padding.setAxis(0, 10);
            o.color = 0xffe8f4f2;
            o.fontSize = 13;
            o.needClip = true;
        } REND;
    } REND;

    if (showTypes) renderTypePicker(o);
    RN(DockLayout,"dock") {
        auto& dockView = o;
        if (dockView.root->children->size() == 0) buildDock(dockView);
        RN(LayoutLinearCell) { o.grow = 1; } REND;
    } REND;
    RN(TextView, "status") {
        o.setText(status);
        o.height = 26;
        o.padding.setAxis(4, 12);
        o.fontSize = 12;
        o.color = 0xff40585c;
        o.backgroundColor = 0xffe6eeee;
        o.needClip = true;
    } REND;
    endInnerReact();
    invalidLayout();
}

void Designer::syncDraft() {
    if (!selected) return;
    draft[Name] = selected->name;
    draft[Type] = selected->type;
    draft[X] = std::format("{:.0f}", selected->x);
    draft[Y] = std::format("{:.0f}", selected->y);
    draft[Width] = std::format("{:.0f}", selected->width);
    draft[Height] = std::format("{:.0f}", selected->height);
    draft[Text] = selected->text;
    draft[Direction] = selected->direction;
    draft[Align] = selected->alignItems;
    draft[Justify] = selected->justifyContent;
    draft[Columns] = std::to_string(selected->colCount);
    draft[ColGap] = std::format("{}", selected->colGap);
    draft[RowGap] = std::format("{}", selected->rowGap);
    draft[AlignX] = std::format("{}", selected->alignX);
    draft[AlignY] = std::format("{}", selected->alignY);
}

void Designer::select(DesignNode* node) {
    if (!node) return;
    selected = pinRef(node);
    syncDraft();
    invalidReact();
}

void Designer::reorderSelected(Vec2 pos) {
    if (!selected->parent || !selected->parent->flow()) return;
    auto& siblings = selected->parent->children;
    int from = siblings->indexOf(selected.get());
    if (from < 0) return;
    for (int i = 0; i < siblings->size(); ++i) {
        Rect bounds;
        if (i == from || !previewBounds(siblings->get(i), bounds) || !bounds.containsPosition(pos.x, pos.y)) continue;
        siblings->remove_at(from);
        siblings->insert_at(i, selected.get());
        dirty = true;
        setStatus("已调整同级顺序：" + selected->name);
        return;
    }
}

void Designer::moveSelected(float dx,float dy) {
    if (!selected) return;
    selected->x = std::max(0.f, selected->x + dx);
    selected->y = std::max(0.f, selected->y + dy);
    dirty = true;
    draft[X] = std::format("{:.0f}", selected->x);
    draft[Y] = std::format("{:.0f}", selected->y);
    invalidReact();
}

void Designer::addNode(const std::string& type) {
    auto* parent = selected ? selected.get() : root.get();
    auto node = gc::make<DesignNode>();
    node->id = nextId++;
    node->setType(type);
    node->setDefaultSize();
    node->name = type + std::to_string(node->id);
    const int offset = parent->children->size() % 6;
    node->x = 16 + offset * 18;
    node->y = 12 + offset * 32;
    node->parent = pinRef(parent);
    parent->children->push(node);
    dirty = true;
    select(node.get());
    setStatus("已添加子节点：" + parent->name + " / " + node->name);
}
void Designer::removeSelected() {
    if (!selected || !selected->parent) {
        setStatus("根节点不能删除");
        return;
    }
    auto parent = selected->parent.load();
    auto index = parent->children->indexOf(selected.get());
    if (index < 0) return;
    auto name = selected->name;
    parent->children->remove_at(index);
    selected->parent = nullptr;
    dirty = true;
    select(parent.get());
    setStatus("已删除节点：" + name);
}

void Designer::updateProperties() {
    if (!selected) return;
    auto number=[](const std::string& s, float fallback) {
        float v{};
        auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
        return ec == std::errc{} && end == s.data() + s.size() && std::isfinite(v) ? v : fallback;
    };
    if (draft[Type] != selected->type) {
        auto types = previewTypes();
        if (std::ranges::find(types, draft[Type], &PreviewType::name) == types.end()) {
            setStatus("未知控件类型：" + draft[Type]);
            return;
        }
        selected->setType(draft[Type]);
    } else {
        selected->direction = draft[Direction];
        selected->alignItems = draft[Align];
        selected->justifyContent = draft[Justify];
        selected->colCount = int(std::clamp(number(draft[Columns], selected->colCount), 1.f, 1024.f));
        selected->colGap = std::max(0.f, number(draft[ColGap], selected->colGap));
        selected->rowGap = std::max(0.f, number(draft[RowGap], selected->rowGap));
        selected->alignX = std::clamp(number(draft[AlignX], selected->alignX), 0.f, 1.f);
        selected->alignY = std::clamp(number(draft[AlignY], selected->alignY), 0.f, 1.f);
    }
    selected->name = draft[Name];
    if (selected->positioned()) {
        selected->x = number(draft[X], selected->x);
        selected->y = number(draft[Y], selected->y);
    }
    selected->width = std::max(10.f, number(draft[Width], selected->width));
    selected->height = std::max(10.f, number(draft[Height], selected->height));
    selected->text = draft[Text];
    dirty = true;
    syncDraft();
    setStatus("属性已应用");
}

void Designer::setStatus(const std::string& value) {
    status = value;
    invalidReact();
}

void Designer::savePrefab() {
    if (openedPrefab.empty()) { createPrefab(); return; }
    using namespace winrt::Windows::Data::Json;
    JsonObject document;
    document.SetNamedValue(L"format", JsonValue::CreateStringValue(L"InkPrefab"));
    document.SetNamedValue(L"version", JsonValue::CreateNumberValue(2));
    document.SetNamedValue(L"root", nodeToJson(*root));
    std::ofstream out(openedPrefab,std::ios::binary);
    out << winrt::to_string(document.Stringify());
    out.close();
    if (!out) {
        setStatus("保存失败：" + Utf8Util::toutf8(openedPrefab.wstring()));
        return;
    }
    dirty=false;
    setStatus("已保存：" + Utf8Util::toutf8(openedPrefab.filename().wstring()));
}

bool Designer::parsePrefab(const fs::path& path) {
    using namespace winrt::Windows::Data::Json;
    try {
        std::ifstream in(path,std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());
        auto document=JsonObject::Parse(winrt::to_hstring(content));
        if (document.GetNamedString(L"format",L"") != L"InkPrefab") return false;
        auto version = document.GetNamedNumber(L"version", 1);
        if (version != 1 && version != 2) return false;
        auto fresh=nodeFromJson(document.GetNamedObject(L"root"),nullptr,version == 1);
        if (!fresh) return false;
        root=fresh; selected=pinRef(root.get()); nextId=1;
        std::vector<DesignNode*> all; flatten(root.get(),all);
        for (auto* node : all) nextId=std::max(nextId,node->id+1);
        openedPrefab=path; dirty=false; select(root.get()); return true;
    } catch (...) {
        return false;
    }
}

void Designer::openPrefab(const fs::path& path) { if(parsePrefab(path)){currentDirectory=path.parent_path();setStatus("已打开 "+Utf8Util::toutf8(path.filename().wstring()));}else setStatus("Prefab 格式无效"); }
void Designer::createPrefab() { fs::create_directories(currentDirectory);auto path=currentDirectory/"NewPrefab.prefab";int n=1;while(fs::exists(path))path=currentDirectory/("NewPrefab"+std::to_string(n++)+".prefab");openedPrefab=path;savePrefab(); }
void Designer::createFolder() {auto path=currentDirectory/"NewFolder";int n=1;while(fs::exists(path))path=currentDirectory/("NewFolder"+std::to_string(n++));fs::create_directories(path);invalidReact();}
void Designer::deleteProjectItem(const fs::path& path) {
    auto prompt = L"确定永久删除以下项目及其所有内容？\n" + path.wstring();
    if (MessageBoxW(reinterpret_cast<HWND>(getWindow()->id), prompt.c_str(), L"删除确认",
                    MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
    std::error_code ec;
    fs::remove_all(path, ec);
    if (ec) { setStatus("删除失败：" + Utf8Util::toutf8(path.wstring())); return; }
    auto relative = openedPrefab.lexically_relative(path);
    if (!relative.empty() && *relative.begin() != "..") {
        openedPrefab.clear();
        dirty = true;
    }
    setStatus("已删除：" + Utf8Util::toutf8(path.filename().wstring()));
}
void Designer::enterDirectory(const fs::path& path) {currentDirectory=path;invalidReact();}
void Designer::refreshProject() {invalidReact();}
void Designer::chooseProject() {Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog))))return;dialog->SetOptions(FOS_PICKFOLDERS|FOS_PATHMUSTEXIST|FOS_FORCEFILESYSTEM);if(FAILED(dialog->Show(reinterpret_cast<HWND>(getWindow()->id))))return;Microsoft::WRL::ComPtr<IShellItem> item;PWSTR value{};if(SUCCEEDED(dialog->GetResult(&item))&&SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&value))){projectRoot=value;currentDirectory=projectRoot;CoTaskMemFree(value);invalidReact();}}

void Designer::toolbarAction(Action action) {
    switch (action) {
    case Action::Save: savePrefab(); break;
    case Action::AddButton: addNode("Button"); break;
    case Action::AddText: addNode("TextView"); break;
    case Action::AddPanel: addNode("Panel"); break;
    case Action::ChooseType: showTypes = !showTypes; invalidReact(); break;
    case Action::Maximize: getWindow()->maximize(); break;
    case Action::Restore: getWindow()->normal(); break;
    case Action::About:
        MessageBoxW(reinterpret_cast<HWND>(getWindow()->id), L"Ink UI 设计器\n创建和编辑 Ink Prefab。", L"关于", MB_OK | MB_ICONINFORMATION);
        break;
    case Action::Remove: removeSelected(); break;
    case Action::ChooseProject: chooseProject(); break;
    case Action::Up:
        if (currentDirectory != projectRoot) enterDirectory(currentDirectory.parent_path());
        break;
    case Action::Folder: createFolder(); break;
    case Action::Prefab: createPrefab(); break;
    }
}

Ref<Window> createDesignerWindow(const fs::path& rootPath, DesignerMenuPresenter presentMenu) {
    auto window = gc::make<Window>();
    auto designer = gc::make<Designer>();
    designer->presentMenu = presentMenu;
    designer->projectRoot = rootPath;
    designer->currentDirectory = rootPath;
    fs::create_directories(rootPath);
    window->setRootView(designer.get());
    window->setTitle("Ink UI Designer");
    window->showFps = false;
    window->setSize(1280,820);
    designer->icons->canvas = window->canvas;
    designer->react();
    return window;
}

