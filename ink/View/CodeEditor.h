#pragma once
#include "TextArea.h"
#include <set>

class CodeEditor : public TextArea {
    std::vector<unsigned> starts;
    void styleText(Canvas*, IDWriteTextLayout*, const std::string&) override;
    void drawMargin(Canvas*, IDWriteTextLayout*, float, float) override;

  public:
    CodeEditor();
    static const std::set<std::wstring>& keywords();
    static bool identifier(wchar_t ch) { return iswalnum(ch) || ch == '_'; }
    const char* getClassName() const override { return "CodeEditor"; }
};
