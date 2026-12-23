#include "Capture.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>

using Microsoft::WRL::ComPtr;
namespace snip {
static BITMAPINFOHEADER header(int w, int h) {
    BITMAPINFOHEADER info{};
    info.biSize = sizeof(info);
    info.biWidth = w;
    info.biHeight = h;
    info.biPlanes = 1;
    info.biBitCount = 32;
    info.biCompression = BI_RGB;
    return info;
}

Pixels Pixels::grab(RECT desktop) {
    int w = desktop.right - desktop.left, h = desktop.bottom - desktop.top;
    Pixels result;
    if (w <= 0 || h <= 0) return result;
    HDC screen = GetDC(nullptr);
    if (!screen) return result;
    HDC memory = CreateCompatibleDC(screen);
    BITMAPINFO info{header(w, -h)};
    void* bits = nullptr;
    auto bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (memory && bitmap) {
        auto previous = SelectObject(memory, bitmap);
        if (previous && BitBlt(memory, 0, 0, w, h, screen, desktop.left, desktop.top, SRCCOPY | CAPTUREBLT)) {
            GdiFlush();
            result.width = w;
            result.height = h;
            result.origin = {desktop.left,desktop.top};
            auto first = static_cast<uint32_t*>(bits);
            result.data.assign(first, first + size_t(w) * h);
            for (auto& pixel : result.data) pixel |= 0xff000000;
        }
        SelectObject(memory, previous);
    }
    if (bitmap) DeleteObject(bitmap);
    if (memory) DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return result;
}

Pixels Pixels::crop(RECT r) const {
    RECT bounds{0, 0, width, height};
    if (!IntersectRect(&r, &r, &bounds)) return {};
    Pixels out;
    out.width = r.right - r.left;
    out.height = r.bottom - r.top;
    out.origin = {origin.x+r.left,origin.y+r.top};
    out.data.reserve(size_t(out.width) * out.height);
    for (int y = r.top; y < r.bottom; ++y) {
        auto src = data.data() + size_t(y) * width + r.left;
        out.data.insert(out.data.end(), src, src + out.width);
    }
    return out;
}

bool Pixels::copy(HWND owner) const {
    if (data.empty()) return false;
    auto block = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + data.size() * 4);
    if (!block) return false;
    bool ok = false;
    if (auto info = static_cast<BITMAPINFOHEADER*>(GlobalLock(block))) {
        *info = header(width, height);
        auto dst = reinterpret_cast<uint32_t*>(info + 1);
        for (int y = height - 1; y >= 0; --y)
            dst = std::copy_n(data.data() + size_t(y) * width, width, dst);
        GlobalUnlock(block);
        if (OpenClipboard(owner)) {
            ok = EmptyClipboard() && SetClipboardData(CF_DIB, block);
            CloseClipboard();
        }
    }
    if (!ok) GlobalFree(block);
    return ok;
}

bool Pixels::save(const wchar_t* path) const {
    if (data.empty() || data.size() > UINT_MAX / 4) return false;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    auto format = GUID_WICPixelFormat32bppBGRA;
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromFilename(path, GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(width, height)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
        format == GUID_WICPixelFormat32bppBGRA &&
        SUCCEEDED(frame->WritePixels(height, width * 4, UINT(data.size() * 4),
            reinterpret_cast<BYTE*>(const_cast<uint32_t*>(data.data())))) &&
        SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}
}
