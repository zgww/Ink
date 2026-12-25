#pragma once
#include "VirtualList.h"
#include "EditText.h"

class DataGrid : public VirtualList {
  public:
    using Row = std::vector<std::string>;
    DataGrid();
    void setData(Row titles, std::vector<Row> values);
    const std::vector<Row>& data() const { return rows; }
    int column() const { return col; }
    void sortBy(int column, bool descending);
    void beginEdit();
    void finishEdit(bool commit);
    bool editable = true, sortable = true;
    Ref<Closure<void(int, int, std::string)>> onEdited{this};
    Ref<Closure<void(int, bool)>> onSorted{this};
    const char* getClassName() const override { return "DataGrid"; }

  protected:
    int firstEditable = 0;

  private:
    using VirtualList::setSource;
    Row columns;
    std::vector<Row> rows;
    int col = 0, sortColumn = -1, editRow = -1, editCol = -1;
    bool reverse = false;
    Ref<EditText> field{this};
    void closeEditor(bool save);
    void layoutContent(Frame*) override;
    bool key(int) override;
    bool wheel(float) override;
    void clickHeader(float) override;
    void clickRow(int, float) override;
    void drawHeader(Canvas*, float) override;
    void drawRow(Canvas*, int, float, float) override;
    float cellWidth();
    int columnAt(float);
    void onEvent(Event*) override;
};
class PropertyGrid : public DataGrid {
  public:
    PropertyGrid() {
        firstEditable = 1;
        sortable = false;
    }
    void setProperties(std::vector<Row> values) { setData({"属性", "值"}, std::move(values)); }
    const char* getClassName() const override { return "PropertyGrid"; }
};
