#include "TreePanel.h"
#include "Core/Canvas.h"
#include "Core/Focus.h"
#include "View/ScrollArea.h"
#include <shlwapi.h>
#include <algorithm>

namespace tools {
namespace {
constexpr int ink = 0xff1d3034, muted = 0xff607276, accent = 0xff087966;
}

bool TreePanel::match(TreeEntry& node, const std::wstring& term) {
    bool found = StrStrIW(wide(node.label).c_str(), term.c_str()) != nullptr;
    if (found && !node.children.empty()) matchedGroups.insert(&node);
    if (!found && !node.detail.empty()) found = StrStrIW(wide(node.detail).c_str(), term.c_str()) != nullptr;
    for (auto& child : node.children) found |= match(child, term);
    if (found) matches.insert(&node);
    return found;
}

bool TreePanel::expanded(TreeEntry& node) const {
    if (query.empty()) return node.open;
    return (matches.contains(&node) || node.open) != toggled.contains(&node);
}

void TreePanel::flatten(TreeEntry& node, int depth, bool showAll) {
    if (!query.empty() && !showAll && !matches.contains(&node)) return;
    rows.push_back({&node, depth});
    if (!expanded(node)) return;
    showAll = showAll || matchedGroups.contains(&node);
    for (auto& child : node.children) flatten(child, depth + 1, showAll);
}

void TreePanel::rebuild() {
    rows.clear();
    if (hasTree()) flatten(root, 0);
    height = rowHeight * float(std::max<size_t>(1, rows.size())) + 12;
    minWidth = 0;
    invalidLayout();
}

void TreePanel::setTree(Inspection tree) {
    root = std::move(tree.root);
    error = std::move(tree.error);
    query.clear();
    filter("");
}

void TreePanel::filter(const std::string& text) {
    query = text;
    selected = nullptr;
    matches.clear();
    matchedGroups.clear();
    toggled.clear();
    if (!query.empty()) match(root, wide(query));
    rebuild();
}

std::string TreePanel::selection() const {
    if (!selected) return {};
    return selected->value.empty() ? selected->label : selected->value;
}

int TreePanel::reveal(const std::string& value) {
    std::function<bool(TreeEntry&)> find=[&](TreeEntry& node) {
        if (node.value==value) { selected=&node; return true; }
        for (auto& child:node.children) if (find(child)) { node.open=true; return true; }
        return false;
    };
    if (hasTree() && find(root)) {
        rebuild();
        for (int i=0;i<int(rows.size());++i) if (rows[i].first==selected) {
            invalidDraw();
            return int(i*rowHeight);
        }
    }
    return 0;
}

void TreePanel::revealLocated() {
    for (size_t i=0;i<rows.size();++i) {
        auto [node,depth]=rows[i];
        if (!node->located) continue;
        selected=node;
        if (auto area=getAncestorByClass<ScrollArea>()) {
            area->scroll_model.scroll_top=std::max(0.f,float(i)*rowHeight-60);
            area->scroll_model.scroll_left=std::max(0.f,depth*20.f-120);
        }
        invalidLayout();
        return;
    }
}

void TreePanel::draw_self(Canvas* canvas) {
    View::draw_self(canvas);
    if (!canvas) return;
    canvas->fontFace("sans");
    canvas->fontSize(14);
    canvas->textAlign(CANVAS_ALIGN_LEFT | CANVAS_ALIGN_MIDDLE);
    if (rows.empty()) {
        canvas->fillColorByInt32(muted);
        canvas->text(12, rowHeight / 2, "暂无匹配项");
        return;
    }
    auto area = getAncestorByClass<ScrollArea>();
    float top = area ? area->scroll_model.scroll_top : 0.f;
    float bottom = top + (area ? area->frame.height : frame.height);
    float widest = minWidth;
    for (size_t i = size_t(top / rowHeight); i < rows.size() && i * rowHeight < bottom; ++i) {
        auto [node, depth] = rows[i];
        float x = 15 + depth * 20.f, y = (i + .5f) * rowHeight;
        if (node == selected || i % 2) {
            canvas->beginPath();
            canvas->fillColorByInt32(node == selected ? 0xffdcf2ed : 0xfff8fafa);
            canvas->rect(0, y - rowHeight / 2, frame.width, rowHeight);
            canvas->fill();
        }
        if (!node->children.empty()) {
            canvas->beginPath();
            canvas->strokeColorByInt32(accent);
            canvas->strokeWidth(1.6f);
            if (expanded(*node)) {
                canvas->moveTo(x-4,y-2); canvas->lineTo(x,y+2); canvas->lineTo(x+4,y-2);
            } else {
                canvas->moveTo(x-2,y-4); canvas->lineTo(x+2,y); canvas->lineTo(x-2,y+4);
            }
            canvas->stroke();
        }
        canvas->fillColorByInt32(node == selected || !depth ? accent : ink);
        canvas->text(x + 14, y, node->label.c_str());
        float end = x + 14 + canvas->textBounds(0,0,node->label.c_str(),nullptr,nullptr);
        if (!node->detail.empty()) {
            float column = std::max(294.f, end + 16);
            canvas->fillColorByInt32(muted);
            canvas->text(column, y, node->detail.c_str());
            end = column + canvas->textBounds(0,0,node->detail.c_str(),nullptr,nullptr);
        }
        widest = std::max(widest, end + 24);
    }
    if (widest > minWidth) { minWidth = widest; invalidLayout(); }
}

void TreePanel::onEvent(Event* event) {
    View::onEvent(event);
    auto mouse = dynamic_cast<MouseEvent*>(event);
    if (!mouse || !mouse->isClickInBubble() || mouse->button != 0) return;
    auto local = worldToLocal(mouse->clientX, mouse->clientY);
    auto index = int(local.y / rowHeight);
    if (index < 0 || index >= int(rows.size())) return;
    insFocus()->blur();
    auto [node, depth] = rows[index];
    selected = node;
    float dx = local.x - (15 + depth * 20.f);
    if (!node->children.empty() && (std::abs(dx) <= 12 || mouse->isDblClick)) {
        if (query.empty()) node->open = !node->open;
        else if (!toggled.erase(node)) toggled.insert(node);
        rebuild();
    }
    invalidDraw();
    if (onSelected) onSelected->invoke();
}
}
