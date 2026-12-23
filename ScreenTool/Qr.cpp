#include "Qr.h"
#include "third_party/qrcodegen/qrcodegen.hpp"
#include "third_party/quirc/quirc.h"
#include <algorithm>
#include <memory>

namespace tools {
snip::Pixels makeQr(const std::string& text) try {
    if (text.empty() || text.size() > 7089) return {};
    using namespace qrcodegen;
    auto segments = QrSegment::makeSegments(text.c_str());
    if (std::any_of(text.begin(),text.end(),[](unsigned char c){ return c >= 128; }))
        segments.insert(segments.begin(),QrSegment::makeEci(26));
    auto qr = QrCode::encodeSegments(segments,QrCode::Ecc::MEDIUM);
    int modules = qr.getSize() + 8, scale = std::max(4,640/modules), side = modules * scale;
    snip::Pixels pixels{side,side};
    pixels.data.resize(side * side);
    for (int y=0;y<side;++y) for (int x=0;x<side;++x)
        pixels.data[y*side+x] = qr.getModule(x/scale-4,y/scale-4) ? 0xff000000 : 0xffffffff;
    return pixels;
} catch (const std::exception&) { return {}; }

std::string readQr(const snip::Pixels& image) {
    if (image.width <= 0 || image.height <= 0 || image.data.size() != size_t(image.width)*image.height ||
        image.data.size() > 64000000) return {};
    std::unique_ptr<quirc,decltype(&quirc_destroy)> scanner(quirc_new(),quirc_destroy);
    if (!scanner || quirc_resize(scanner.get(),image.width,image.height)) return {};
    auto dest = quirc_begin(scanner.get(),nullptr,nullptr);
    for (auto p : image.data) *dest++ = uint8_t((((p>>16)&255)*77+((p>>8)&255)*150+(p&255)*29)>>8);
    quirc_end(scanner.get());
    std::string result;
    for (int i=0;i<quirc_count(scanner.get());++i) {
        quirc_code code{};
        quirc_data data{};
        quirc_extract(scanner.get(),i,&code);
        if (quirc_decode(&code,&data)) {
            quirc_flip(&code);
            if (quirc_decode(&code,&data)) continue;
        }
        auto text = reinterpret_cast<char*>(data.payload);
        if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,data.payload_len,nullptr,0)) continue;
        if (!result.empty()) result += '\n';
        result.append(text,data.payload_len);
    }
    return result;
}
}
