#include "Preview.h"
#include "Dialog/Toast.h"
#include "Layout/LayoutAlign.h"
#include "Layout/LayoutGrid.h"
#include "Layout/RowWrap.h"
#include "View/Button.h"
#include "View/Checkbox.h"
#include "View/ColorPalete.h"
#include "View/ColorPicker.h"
#include "View/DockLayout.h"
#include "View/ImageView.h"
#include "View/Menu.h"
#include "View/Panel.h"
#include "View/ProgressView.h"
#include "View/ScrollArea.h"
#include "View/Select.h"
#include "View/Slider.h"
#include "View/SplitterView.h"
#include "View/Switch.h"
#include "View/TableView.h"
#include "View/TextArea.h"
#include "View/TreeView.h"
#include <algorithm>
#include <format>
#include <type_traits>

void DesignNode::setType(const std::string& value) {
    if (value == type) return;
    type = value;
    direction = type == "Panel" || type == "ScrollArea" ? "column" : "row";
    alignItems = type == "Panel" ? "stretch" : type == "ScrollArea" ? "start" : "center";
    justifyContent = "start";
    colGap = rowGap = type == "RowWrap" ? 0.f : 4.f;
    colCount = 3;
    alignX = alignY = 0;
}

void DesignNode::setDefaultSize() {
    if (type == "Switch") { width = 30; height = 20; }
    else if (type == "Checkbox") { width = height = 16; }
    else if (type == "ColorPicker") { width = height = 24; }
    else if (type == "ColorView") { width = 260; height = 240; }
    else if (type == "Slider" || type == "ProgressView") height = 16;
    else if (type == "Button" || type == "TextView" || type == "EditText" || type == "Select" || type == "TreeSelfCtrlView") {
        width = 120; height = 34;
    } else if (flow() || type == "LayoutAlign" || type == "View") {
        width = 380; height = 160;
    }
}

namespace {

void renderChildren(ViewBase& parent, DesignNode& node) {
    for (int i = 0; i < node.children->size(); ++i)
        renderPreview(parent, *node.children->get(i));
}

// Each direct prefab child owns a pane. DockLayout creates its own tab and splitter views.
void configureDock(DockLayout& dock, DesignNode& node) {
    auto& panes = dock.root->children;
    while (panes->size() > node.children->size()) panes->get(panes->size()-1)->removeSelf();
    while (panes->size() < node.children->size()) {
        const int i = panes->size();
        auto tab = mkDockItemTab(dock.root.get(), std::to_string(i));
        mkDockItem(tab.get(), std::to_string(i))->intId = i;
    }
    dock.cbRenderItemHeadView = CLOSURE([model=pinRef(&node)](DockItem* item, ViewBase& o, int) {
        RN(TextView, "caption") { o.setText(model->children->get(item->intId)->name); } REND;
    });
    dock.cbRenderItemContentView = CLOSURE([model=pinRef(&node)](DockItem* item, ViewBase& parent) {
        return renderPreview(parent, *model->children->get(item->intId));
    });
}

template<class T>
void configure(T& view, DesignNode& node) {
    view.name = node.name;
    view.frame.reset();
    if (node.positioned()) view.frame.setPosition(node.x, node.y);
    if constexpr (std::is_base_of_v<View, T>) {
        view.width = node.width;
        view.height = node.height;
    } else {
        view.frame.setSize(node.width, node.height);
    }
    const auto& caption = node.text.empty() ? node.name : node.text;
    if constexpr (std::is_same_v<T, Panel> || std::is_same_v<T, ScrollArea> || std::is_same_v<T, LayoutLinear>) {
        view.direction = node.direction;
        view.alignItems = node.alignItems;
        view.justifyContent = node.justifyContent;
    }
    if constexpr (std::is_same_v<T, LayoutGrid> || std::is_same_v<T, RowWrap>) {
        view.colGap = node.colGap;
        view.rowGap = node.rowGap;
        if constexpr (std::is_same_v<T, LayoutGrid>) view.colCount = node.colCount;
        else view.alignItems = node.alignItems;
    }
    if constexpr (std::is_same_v<T, LayoutAlign>) {
        view.anchor = view.align = mkVec2(node.alignX, node.alignY);
    } else if constexpr (std::is_same_v<T, Panel>) {
        view.setTitle(caption);
        view.backgroundColor = 0xffffffff;
    } else if constexpr (std::is_same_v<T, ScrollArea>) {
        view.useMaxWidthConstraint = true;
    } else if constexpr (std::is_same_v<T, Button>) {
        view.setLabel(caption);
    } else if constexpr (std::is_same_v<T, TextView>) {
        view.setText(caption);
    } else if constexpr (std::is_base_of_v<EditText, T>) {
        view.setValue(node.text);
    } else if constexpr (std::is_same_v<T, Select>) {
        view.options = {caption};
        view.value = 0;
    } else if constexpr (std::is_same_v<T, Toast>) {
        view.visible = true;
        view.message = caption;
    } else if constexpr (std::is_same_v<T, TreeSelfCtrlView>) {
        view.hasKids = node.children->size() > 0;
        auto& o = view;
        RN(TextView, "caption") { o.setText(caption); } REND;
    } else if constexpr (std::is_same_v<T, TableView>) {
        if (view.created) {
            view.initInnerReact();
            view.addColumn(120, caption);
        }
        view.columns.at(0)->label = caption;
    } else if constexpr (std::is_same_v<T, DockLayout>) {
        configureDock(view, node);
    }
}

template<class T>
ViewBase* renderTyped(ViewBase& o, DesignNode& node) {
    RN(T, std::format("preview:{}:{}", node.id, node.type)) {
        node.preview = pinRef(&o);
        configure(o, node);
        if constexpr (std::is_same_v<T, View> || std::is_same_v<T, ViewBase> || std::is_same_v<T, Menu> ||
                      std::is_same_v<T, LayoutAlign> || std::is_same_v<T, LayoutGrid> || std::is_same_v<T, RowWrap> ||
                      std::is_same_v<T, LayoutLinear> || std::is_same_v<T, Panel> || std::is_same_v<T, ScrollArea> ||
                      std::is_same_v<T, TreeSelfCtrlView>) {
            renderChildren(o, node);
        }
    } REND;
    // TableView computes a content height in react(). The prefab specifies a fixed size.
    if constexpr (std::is_same_v<T, TableView>) static_cast<T*>(node.preview.get())->height = node.height;
    return node.preview.get();
}

// Controls such as Button and Switch own their internal child lists. Keep user-added
// children in a separate layer so they never replace the control's label or thumb.
class PreviewOverlay final : public View {
    void layoutContent(Frame* ctx) override {
        for (int i = 0; i < getChildrenCount(); ++i) {
            auto* child = getChildAsView(i);
            if (!child) continue;
            auto& f = child->frame;
            if (i == 0) {
                f.setPosition(0, 0);
                f.setTight(ctx->width, ctx->height);
            } else {
                f.setMinConstraints(0, 0);
                f.setMaxConstraints(infinity, infinity);
            }
            child->layout(&f);
        }
    }
};

} // namespace

std::span<const PreviewType> previewTypes() {
#define INK_PREVIEW(T) {#T, renderTyped<T>}
    static constexpr PreviewType types[] = {
        INK_PREVIEW(View), INK_PREVIEW(ViewBase), INK_PREVIEW(LayoutLinear), INK_PREVIEW(LayoutGrid),
        INK_PREVIEW(RowWrap), INK_PREVIEW(LayoutAlign), INK_PREVIEW(Panel), INK_PREVIEW(DockLayout),
        INK_PREVIEW(ScrollArea), INK_PREVIEW(Button), INK_PREVIEW(TextView), INK_PREVIEW(ImageView),
        INK_PREVIEW(Switch), INK_PREVIEW(Checkbox), INK_PREVIEW(Select), INK_PREVIEW(EditText),
        INK_PREVIEW(TextArea), INK_PREVIEW(Slider), INK_PREVIEW(ProgressView), INK_PREVIEW(TreeSelfCtrlView),
        INK_PREVIEW(TableView), INK_PREVIEW(SplitterView), INK_PREVIEW(ScrollBar), INK_PREVIEW(DockSplitterView),
        INK_PREVIEW(ColorPicker), INK_PREVIEW(ColorPalete), INK_PREVIEW(ColorView), INK_PREVIEW(Menu), INK_PREVIEW(Toast)
    };
#undef INK_PREVIEW
    return types;
}

ViewBase* renderPreview(ViewBase& o, DesignNode& node) {
    auto types = previewTypes();
    auto entry = std::ranges::find(types, node.type, &PreviewType::name);
    if (entry == types.end()) return renderTyped<View>(o, node);
    if (node.children->size() == 0 || node.flow() || node.type == "LayoutAlign" ||
        node.type == "View" || node.type == "ViewBase" || node.type == "Menu")
        return entry->render(o, node);

    ViewBase* host = nullptr;
    RN(PreviewOverlay, std::format("overlay:{}", node.id)) {
        host = &o;
        configure(o, node);
        entry->render(o, node);
        renderChildren(o, node);
    } REND;
    return host;
}
