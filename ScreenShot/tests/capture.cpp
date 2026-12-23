#include "../SnipView.h"
#include "Core/App.h"
#include "Core/KeyEvent.h"
#include "Core/Window.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <iostream>

using Microsoft::WRL::ComPtr;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

static void checkPng() {
    snip::Pixels source{3, 2, {0xff0055ff, 0xffff0000, 0xff00ff00, 0xff804122, 0xff0000ff, 0xffffffff}};
    CHECK(source.crop({-5, -5, 0, 0}).data.empty());
    auto result = source.crop({1, -1, 5, 2});
    CHECK(result.width == 2 && result.height == 2);
    auto path = L"截屏测试.png";
    CHECK(result.save(path));
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    CHECK(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))));
    CHECK(SUCCEEDED(factory->CreateDecoderFromFilename(path, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)));
    CHECK(SUCCEEDED(decoder->GetFrame(0, &frame)));
    uint32_t pixels[4]{};
    CHECK(SUCCEEDED(frame->CopyPixels(nullptr, 8, sizeof(pixels), reinterpret_cast<BYTE*>(pixels))));
    CHECK(pixels[0] == 0xffff0000 && pixels[1] == 0xff00ff00 && pixels[2] == 0xff0000ff && pixels[3] == 0xffffffff);
    frame.Reset();
    decoder.Reset();
    CHECK(DeleteFileW(path));
}

static void selection() {
    auto view = gc::make<snip::SnipView>(snip::Pixels{800, 600, std::vector<uint32_t>(800 * 600, 0xff102030)});
    auto drag = [&](POINT start, POINT end, RECT expected) {
        view->pointerEvent(WM_LBUTTONDOWN, start);
        view->pointerEvent(WM_MOUSEMOVE, end);
        view->pointerEvent(WM_LBUTTONUP, end);
        auto actual = view->selection();
        CHECK(EqualRect(&expected, &actual));
    };
    drag({399,299}, {100,100}, {100,100,400,300});
    drag({100,100}, {80,90}, {80,90,400,300});
    drag({300,200}, {910,720}, {480,390,800,600});
    auto key = gc::make<KeyEvent>();
    key->isKeyDown = true;
    key->char_code = VK_LEFT;
    view->key(key.get());
    CHECK(view->selection().left == 479);
    key->ctrl = true;
    key->char_code = 'A';
    view->key(key.get());
    auto r = view->selection();
    CHECK(r.left == 0 && r.top == 0 && r.right == 800 && r.bottom == 600);
    view->pointerEvent(WM_RBUTTONUP, {0,0});
    r = view->selection();
    CHECK(IsRectEmpty(&r));
}

static void toolSelection() {
    for (auto mode : {snip::Mode::color, snip::Mode::ocr, snip::Mode::region}) {
        snip::Pixels source{800,600,std::vector<uint32_t>(800*600, 0xff112233)};
        source.origin={-800,-100};
        source.data[200*800+100] = 0xffabcdef;
        auto view = gc::make<snip::SnipView>(std::move(source), mode);
        auto window = gc::make<Window>();
        window->setRootView(view.get());
        view->pointerEvent(WM_LBUTTONDOWN, {100,200});
        if (mode == snip::Mode::color) {
            view->pointerEvent(WM_LBUTTONUP, {100,200});
            auto pixel = view->takeResult();
            CHECK(pixel.width == 1 && pixel.height == 1 && pixel.data.at(0) == 0xffabcdef);
        } else {
            view->pointerEvent(WM_LBUTTONUP, {239,259});
            auto key = gc::make<KeyEvent>();
            key->isKeyDown = true;
            key->char_code = VK_RETURN;
            view->key(key.get());
            auto crop = view->takeResult();
            if (mode==snip::Mode::region) CHECK(crop.origin.x==-700 && crop.origin.y==100);
            CHECK(crop.width == 140 && crop.height == 60 && crop.data.at(0) == 0xffabcdef);
            CHECK(crop.data.back() == 0xff112233);
        }
    }
}

static void ocrPen() {
    auto view = gc::make<snip::SnipView>(snip::Pixels{800,600,std::vector<uint32_t>(800*600, 0xffffffff)}, snip::Mode::ocr);
    auto window = gc::make<Window>();
    window->setRootView(view.get());
    view->pointerEvent(WM_LBUTTONDOWN, {100,100});
    view->pointerEvent(WM_LBUTTONUP, {239,159});
    auto selected = view->selection();
    CHECK(selected.right == 240 && selected.bottom == 160);
    auto bar = view->toolbarBoundsForTest();
    // OCR toolbar: pen follows the text and image copy buttons.
    POINT penButton{bar.left + 26 + 6 * 40, bar.top + 24};
    view->pointerEvent(WM_LBUTTONDOWN, penButton);
    view->pointerEvent(WM_LBUTTONUP, penButton);
    view->pointerEvent(WM_LBUTTONDOWN, {120,120});
    view->pointerEvent(WM_MOUSEMOVE, {126,120});
    view->pointerEvent(WM_LBUTTONUP, {126,120});
    selected = view->selection();
    CHECK(view->selection().right == 240 && view->selection().bottom == 160);
    auto key = gc::make<KeyEvent>();
    key->isKeyDown = true;
    key->char_code = VK_RETURN;
    view->key(key.get());
    auto result = view->takeResult();
    CHECK(result.width == 140 && result.height == 60);
    CHECK(result.data[size_t(20) * result.width + 20] == 0xff202020);
}

static void ocrRectangleColor() {
    auto view = gc::make<snip::SnipView>(snip::Pixels{800,600,std::vector<uint32_t>(800*600, 0xffffffff)}, snip::Mode::ocr);
    auto window = gc::make<Window>();
    window->setRootView(view.get());
    view->pointerEvent(WM_LBUTTONDOWN, {100,100});
    view->pointerEvent(WM_LBUTTONUP, {239,159});
    auto bar = view->toolbarBoundsForTest();
    auto clickTool = [&](int slot) {
        POINT p{bar.left + 26 + slot * 40, bar.top + 24};
        view->pointerEvent(WM_LBUTTONDOWN, p);
        view->pointerEvent(WM_LBUTTONUP, p);
    };
    clickTool(11); // red
    clickTool(8); // rectangle
    view->pointerEvent(WM_LBUTTONDOWN, {110,110});
    view->pointerEvent(WM_MOUSEMOVE, {130,130});
    view->pointerEvent(WM_LBUTTONUP, {130,130});
    auto key = gc::make<KeyEvent>();
    key->isKeyDown = true;
    key->char_code = VK_RETURN;
    view->key(key.get());
    auto result = view->takeResult();
    CHECK(result.data[size_t(10) * result.width + 10] == 0xffe53935);
}

int main() {
    try {
        App_use();
        checkPng();
        selection();
        toolSelection();
        ocrPen();
        ocrRectangleColor();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
