#include "DataGrid.h"
#include <windows.h>
using namespace inkui;

DataGrid::DataGrid() {
    header = rowHeight;
    width = 500;
    field = gc::make<EditText>();
    field->visible = false;
    field->font_size = 14;
    field->padding.setAll(6);
    field->backgroundColor = white;
    field->placeholder = "";
    field->border.setAll(1, accent);
    field->cbOnEvent = CLOSURE([self = pinRef(this)](Event* e) {
        if (auto f = dynamic_cast<FocusEvent*>(e); f && f->isBlur) self->closeEditor(true);
        if (auto k = dynamic_cast<KeyEvent*>(e); k && k->isKeyDown && !self->field->text_editing) {
            if (k->char_code == VK_RETURN || k->char_code == VK_ESCAPE) {
                self->finishEdit(k->char_code == VK_RETURN);
                k->stopImmediatePropagation();
            }
        }
    });
    appendChild(field.get());
}
void DataGrid::setData(Row titles, std::vector<Row> values) {
    finishEdit(false);
    insFocus()->blurNode(field.get());
    columns = std::move(titles);
    rows = std::move(values);
    if (columns.empty()) rows.clear();
    for (auto& row : rows)
        row.resize(columns.size());
    col = 0;
    sortColumn = -1;
    resetRows(int(rows.size()));
}
float DataGrid::cellWidth() {
    return std::max(1.f, (cw() - 8) / std::max(1, int(columns.size())));
}
int DataGrid::columnAt(float x) {
    return std::min(int(x / cellWidth()), int(columns.size()) - 1);
}
void DataGrid::layoutContent(Frame*) {
    clampScroll();
    if (editRow >= 0)
        place(field.get(), editCol * cellWidth(), header + (editRow - first) * rowHeight, cellWidth(),
              rowHeight);
}
void DataGrid::sortBy(int i, bool descending) {
    if (!sortable || i < 0 || i >= int(columns.size())) return;
    finishEdit(true);
    if (i >= int(columns.size())) return;
    std::stable_sort(rows.begin(), rows.end(),
                     [=](const Row& a, const Row& b) { return descending ? a[i] > b[i] : a[i] < b[i]; });
    reverse = descending;
    sortColumn = i;
    col = i;
    resetRows(int(rows.size()));
    if (onSorted) onSorted->invoke(i, descending);
}
void DataGrid::beginEdit() {
    if (!editable || current < 0 || col < firstEditable || editRow >= 0) return;
    select(current);
    editRow = current;
    editCol = col;
    field->visible = true;
    field->draw_offset = 0;
    field->setValue(rows[current][col]);
    field->selection.set_collapse_pos(0);
    field->selection.set_end(INT_MAX);
    insFocus()->focus(field.get());
    invalidLayout();
}
void DataGrid::finishEdit(bool save) {
    closeEditor(save);
    if (insFocus()->isFocus(field.get())) insFocus()->focus(this);
}
void DataGrid::closeEditor(bool save) {
    if (editRow < 0) return;
    int i = editRow, j = editCol;
    editRow = editCol = -1;
    field->visible = false;
    invalidLayout();
    if (!save || rows[i][j] == field->value) return;
    rows[i][j] = field->value;
    if (sortColumn == j) sortColumn = -1;
    if (onEdited) onEdited->invoke(i, j, field->value);
}
bool DataGrid::wheel(float d) {
    if (editRow >= 0) insFocus()->focus(this);
    return VirtualList::wheel(d);
}
void DataGrid::clickHeader(float x) {
    int i = columnAt(x);
    sortBy(i, i == sortColumn && !reverse);
}
void DataGrid::clickRow(int, float x) {
    col = columnAt(x);
}
void DataGrid::onEvent(Event* e) {
    VirtualList::onEvent(e);
    if (auto m = dynamic_cast<MouseEvent*>(e);
        m && m->target == this && m->isDblClickInBubble() && !m->button) {
        auto p = local(m->clientX, m->clientY);
        if (p.y >= header && p.x < cw() - 8 && first + int((p.y - header) / rowHeight) == current)
            beginEdit();
    }
}
bool DataGrid::key(int k) {
    if (current >= 0) {
        if (k == VK_F2 || k == VK_RETURN) {
            beginEdit();
            return true;
        }
        if (k == VK_LEFT || k == VK_RIGHT) {
            col = std::clamp(col + (k == VK_LEFT ? -1 : 1), 0, int(columns.size()) - 1);
            invalidDraw();
            return true;
        }
    }
    return VirtualList::key(k);
}
void DataGrid::drawHeader(Canvas* c, float w) {
    box(c, 0, 0, w, header, surface, 5);
    float step = cellWidth();
    for (int j = 0; j < int(columns.size()); ++j)
        label(c, j * step + 10, 16, step - 15,
              columns[j] + (j == sortColumn ? (reverse ? "  ↓" : "  ↑") : ""), muted, 13);
}
void DataGrid::drawRow(Canvas* c, int i, float y, float w) {
    float step = cellWidth();
    box(c, 0, y + 31, w, 1, edge);
    for (int j = 0; j < int(columns.size()); ++j) {
        if (i == current && j == col) box(c, j * step, y + 29, step, 2, accent);
        label(c, j * step + 10, y + 16, step - 15, rows[i][j], j < firstEditable ? muted : text);
    }
}
