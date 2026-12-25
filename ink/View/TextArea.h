#pragma once
#include "EditText.h"
#include <dwrite.h>
#include <wrl/client.h>

class TextArea : public EditText {
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layoutText;
    std::string displayed, face;
    std::vector<UINT32> offsets;
    float wrapWidth = 0, scroll = 0, extent = 0;
    int size = 0;
    bool reveal = true;
    void prepare(Canvas* canvas, float width);
    int hit(float x, float y) const;
    void place(int pos, bool extend);
    void mouse(MouseEvent* event);
    void key(KeyEvent* event);
protected:
    UINT32 offset(int rune) const;
    void invalidateTextLayout() { layoutText.Reset(); invalidDraw(); }
    virtual void styleText(Canvas*, IDWriteTextLayout*, const std::string&) {}
    virtual void drawMargin(Canvas*, IDWriteTextLayout*, float, float) {}
public:
    void revealSelection() { reveal = true; invalidDraw(); }
    TextArea();
    void draw_self(Canvas* canvas) override;
    void onEvent(Event* event) override;
    void onListenerEvent(Event* event) override;
    const char* getClassName() const override { return "TextArea"; }
};
