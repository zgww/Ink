#pragma once

#include "Core/View.h"
#include <span>

class DesignNode final : public GuiObject {
public:
    int id = 0;
    std::string type = "View";
    std::string name = "Node";
    float x = 80, y = 70, width = 180, height = 80;
    std::string text;
    std::string direction = "row", alignItems = "center", justifyContent = "start";
    int colCount = 3;
    float colGap = 4, rowGap = 4;
    float alignX = 0, alignY = 0;
    Ref<RefList<DesignNode>> children{this, gc::make<RefList<DesignNode>>()};
    Ref<DesignNode> parent{this};
    Ref<ViewBase> preview{this};

    bool linear() const { return type == "LayoutLinear" || type == "Panel" || type == "ScrollArea"; }
    bool flow() const { return linear() || type == "LayoutGrid" || type == "RowWrap" || type == "TreeSelfCtrlView" || type == "DockLayout"; }
    bool positioned() const { return !parent || (!parent->flow() && parent->type != "LayoutAlign"); }
    void setType(const std::string& value);
    void setDefaultSize();
};

struct PreviewType {
    const char* name;
    ViewBase* (*render)(ViewBase&, DesignNode&);
};

std::span<const PreviewType> previewTypes();
ViewBase* renderPreview(ViewBase& parent, DesignNode& node);
