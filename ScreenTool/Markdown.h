#pragma once
#include "Core/View.h"
#include <dwrite.h>
#include <wrl/client.h>

namespace tools {
class MarkdownPreview final : public View {
    Microsoft::WRL::ComPtr<IDWriteTextLayout> formatted;
    std::string source, plain;
    float scroll=0, extent=0, wrapWidth=0;
    void prepare(Canvas* canvas,float width);
public:
    void setSource(const std::string& text,bool reset=false);
    const std::string& text() const { return plain; }
    void draw_self(Canvas* canvas) override;
    void onEvent(Event* event) override;
    const char* getClassName() const override { return "MarkdownPreview"; }
};
}
