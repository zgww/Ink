#include "Ocr.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

namespace tools {
Recognition recognize(const snip::Pixels& image) {
    using namespace winrt;
    using namespace Windows::Graphics::Imaging;
    using Windows::Media::Ocr::OcrEngine;
    try {
        init_apartment(apartment_type::multi_threaded);
        struct Apartment { ~Apartment() { uninit_apartment(); } } apartment;
        auto engine = OcrEngine::TryCreateFromUserProfileLanguages();
        if (!engine) return {{}, "未找到 Windows OCR 语言包，请在语言设置中安装文字识别组件"};
        if (image.data.empty()) return {{}, "截图为空"};
        auto limit = OcrEngine::MaxImageDimension();
        float scale = std::min(1.f, float(limit) / std::max(image.width, image.height));
        int w = std::max(1, int(image.width * scale)), h = std::max(1, int(image.height * scale));
        Windows::Storage::Streams::Buffer buffer(w * h * 4);
        buffer.Length(buffer.Capacity());
        auto dst = reinterpret_cast<uint32_t*>(buffer.data());
        if (scale == 1) memcpy(dst, image.data.data(), buffer.Length());
        else for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
            dst[y*w+x] = image.data[size_t(y * image.height / h) * image.width + x * image.width / w];
        auto bitmap = SoftwareBitmap::CreateCopyFromBuffer(buffer, BitmapPixelFormat::Bgra8, w, h, BitmapAlphaMode::Ignore);
        auto result = engine.RecognizeAsync(bitmap).get();
        std::string text;
        for (const auto& line : result.Lines()) {
            if (!text.empty()) text += "\r\n";
            text += to_string(line.Text());
        }
        return {text, text.empty() ? "未识别到文字" : ""};
    } catch (const hresult_error& e) {
        return {{}, "OCR 失败：" + winrt::to_string(e.message())};
    }
}
}
