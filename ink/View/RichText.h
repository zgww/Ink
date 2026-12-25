#pragma once
#include "TextArea.h"

class RichText : public TextArea {
  public:
    struct Style {
        bool bold = false, italic = false, underline = false, strike = false;
        unsigned color = 0; // Zero inherits the editor foreground.
        float size = 0;
        bool operator==(const Style&) const = default;
    };
    enum class Format { Bold, Italic, Underline, Strike, Color, Larger, Smaller, Clear };
    RichText();
    void setValue(std::string text) override;
    void set_value(std::string text, bool user) override;
    // Positions count Unicode code points, like EditText::selection.
    bool setStyle(int start, int count, Style style);
    Style styleAt(int position) const;
    void apply(Format action);
    void setToolbarVisible(bool visible);
    Ref<Closure<void(Format)>> onFormat{this};
    const char* getClassName() const override { return "RichText"; }

  private:
    std::vector<Style> styles;
    Style pending;
    int pendingAt = -1;
    bool toolbar = true;
    Style typingStyle();
    void styleText(Canvas*, IDWriteTextLayout*, const std::string&) override;
    void drawMargin(Canvas*, IDWriteTextLayout*, float, float) override;
    void onEvent(Event*) override;
};
