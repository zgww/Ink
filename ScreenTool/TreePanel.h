#pragma once
#include "Inspect.h"
#include "Core/View.h"
#include "Core/MouseEvent.h"
#include <unordered_set>

namespace tools {
class TreePanel final : public View {
    TreeEntry root;
    TreeEntry* selected = nullptr;
    std::unordered_set<TreeEntry*> matches, matchedGroups, toggled;
    std::vector<std::pair<TreeEntry*, int>> rows;
    static constexpr float rowHeight = 30;
    bool match(TreeEntry& node, const std::wstring& term);
    bool expanded(TreeEntry& node) const;
    void flatten(TreeEntry& node, int depth, bool showAll = false);
    void rebuild();
public:
    std::string error, query;
    Ref<Closure<void()>> onSelected{this};
    int reveal(const std::string& value);
    void revealLocated();
    void setTree(Inspection tree);
    void filter(const std::string& text);
    bool hasTree() const { return !root.label.empty(); }
    const std::string& rootLabel() const { return root.label; }
    std::string selection() const;
    const snip::Pixels* previewImage() const { return selected ? selected->thumbnail.get() : nullptr; }
    void draw_self(Canvas* canvas) override;
    void onEvent(Event* event) override;
    const char* getClassName() const override { return "TreePanel"; }
};
}
