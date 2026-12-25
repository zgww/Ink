#include "Async.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Data.Pdf.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>

namespace studio {
namespace {
using namespace winrt::Windows::Data::Pdf;
using namespace winrt::Windows::Graphics::Imaging;
struct Page {
    uint32_t number = 0, total = 0, w = 0, h = 0;
    winrt::com_array<uint8_t> pixels;
};
Page render(const Path& path, uint32_t page) {
    using namespace winrt::Windows::Storage;
    winrt::init_apartment();
    struct Apartment {
        ~Apartment() { winrt::uninit_apartment(); }
    } apartment;
    auto file = StorageFile::GetFileFromPathAsync(path.native()).get();
    auto doc = PdfDocument::LoadFromFileAsync(file).get();
    require(page < doc.PageCount(), "页码超出文档范围");
    auto source = doc.GetPage(page);
    auto size = source.Size();
    require(size.Width > 0 && size.Height > 0, "页面尺寸无效");
    PdfPageRenderOptions opts;
    float scale = 2600.f / std::max(size.Width, size.Height);
    opts.DestinationWidth(std::max(1u, unsigned(size.Width * scale)));
    opts.DestinationHeight(std::max(1u, unsigned(size.Height * scale)));
    Streams::InMemoryRandomAccessStream stream;
    source.RenderToStreamAsync(stream, opts).get();
    source.Close();
    stream.Seek(0);
    auto decoder = BitmapDecoder::CreateAsync(stream).get();
    auto rgba = decoder
                    .GetPixelDataAsync(BitmapPixelFormat::Rgba8, BitmapAlphaMode::Straight, BitmapTransform{},
                                       ExifOrientationMode::IgnoreExifOrientation,
                                       ColorManagementMode::DoNotColorManage)
                    .get();
    return {page, doc.PageCount(), decoder.PixelWidth(), decoder.PixelHeight(), rgba.DetachPixelData()};
}
struct Reader final : Async<Page> {
    Page page;
    Ref<Image> image{this};
    EditText* jump;
    float zoom = 1, dx = 0, dy = 0, lx = 0, ly = 0;
    bool dragging = false, fitWidth = false;
    Reader() : Async("Ink PDF Reader", red) {
        tool("打开 PDF", [this] { browse(); }, true);
        tool("上一页", [this] { turn(-1); });
        tool("下一页", [this] { turn(1); });
        tool("跳转", [this] { go(); });
        tool("缩小", [this] { change(1 / 1.2f); });
        tool("放大", [this] { change(1.2f); });
        tool("适合整页", [this] { reset(false); });
        tool("适合宽度", [this] { reset(true); });
        jump = input("页码");
        notice("Ctrl+O 打开 PDF    ·    PageUp / PageDown 翻页    ·    Ctrl+滚轮 缩放");
    }
    void reset(bool wide) {
        fitWidth = wide;
        dx = dy = 0;
        zoom = 1;
    }
    void change(float by) {
        float old = zoom;
        zoom = std::clamp(zoom * by, .3f, 6.f);
        dx *= zoom / old;
        dy *= zoom / old;
    }
    void go() {
        int n = 0;
        for (char ch : jump->value) {
            require(ch >= '0' && ch <= '9' && n < 10000000, "请输入页码");
            n = n * 10 + ch - '0';
        }
        require(n > 0 && n <= int(page.total), "页码超出范围");
        load(file, n - 1);
    }
    void turn(int d) {
        if (int(page.number) + d >= 0 && int(page.number) + d < int(page.total)) load(file, page.number + d);
    }
    void browse() override {
        auto p = choose(L"pdf");
        if (!p.empty()) open(p);
    }
    void open(const Path& p) override { load(p, 0); }
    void load(Path path, unsigned n) {
        submit([path, n] { return render(path, n); },
               [this, path](Page result) {
                   if (file != path) reset(false);
                   file = path;
                   page = std::move(result);
                   image = nullptr;
                   dx = dy = 0;
                   set(jump, std::to_string(page.number + 1));
                   notice("拖动页面平移    ·    Ctrl+滚轮 缩放    ·    PageUp / PageDown 翻页");
               });
        notice("正在渲染  ·  " + nameOf(path));
    }
    void arrange() override { place(jump, W - 188, 68, 76, 35); }
    bool key(int k, bool ctrl, bool) override {
        if (k == VK_RETURN)
            go();
        else if (k == VK_PRIOR || k == VK_LEFT)
            turn(-1);
        else if (k == VK_NEXT || k == VK_RIGHT)
            turn(1);
        else if (k == VK_HOME && page.total)
            load(file, 0);
        else if (k == VK_END && page.total)
            load(file, page.total - 1);
        else if (ctrl && k == '0')
            reset(false);
        else
            return false;
        return true;
    }
    void endDrag() override { dragging = false; }
    void mouse(MouseEvent& e, float x, float y) override {
        if (auto w = dynamic_cast<WheelEvent*>(&e)) {
            if (w->ctrl)
                change(w->deltaY > 0 ? 1.15f : 1 / 1.15f);
            else if (!fitWidth && zoom <= 1)
                turn(w->deltaY > 0 ? -1 : 1);
            else
                dy += w->deltaY * .8f;
        } else if (e.isMouseDown) {
            dragging = true;
            lx = x;
            ly = y;
        } else if (e.isMouseUp)
            dragging = false;
        else if (dragging) {
            dx += x - lx;
            dy += y - ly;
            lx = x;
            ly = y;
        }
    }
    void paint(Canvas* c) override {
        label(c, 20, 85, page.total ? nameOf(file) : "本地 PDF 文档", ink, 15, W - 230);
        label(c, W - 99, 85, format("/ {} 页", page.total), muted);
        box(c, 0, 111, W, H - 111, 0xffdbe3ee);
        if (!page.total) {
            box(c, W / 2 - 165, H / 2 - 64, 330, 226, paper, 10);
            box(c, W / 2 - 33, H / 2 - 20, 66, 55, red, 8);
            label(c, W / 2 - 21, H / 2 + 7, "PDF", paper, 20);
            label(c, W / 2 - 100, H / 2 + 74,
                  task.valid() ? "正在读取并渲染页面…" : "点击「打开 PDF」选择文件", ink, 16);
            label(c, W / 2 - 67, H / 2 + 113, "快捷键   Ctrl + O", muted, 14);
            return;
        }
        if (!image) image = c->createImageRGBA(page.w, page.h, page.pixels.data());
        if (!image) {
            label(c, 20, 140, "页面绘制失败", red);
            return;
        }
        float area = H - 111, s = (W - 56) / page.w;
        if (!fitWidth) s = std::min(s, (area - 36) / page.h);
        float w = s * zoom * page.w, h = s * zoom * page.h;
        float mx = std::max(0.f, (w - W) / 2 + 26), my = std::max(0.f, h - area + 36);
        dx = std::clamp(dx, -mx, mx);
        dy = std::clamp(dy, -my, 0.f);
        float x = (W - w) / 2 + dx, y = 111 + std::max(18.f, (area - h) / 2) + dy;
        c->save();
        c->intersectScissor(0, 111, W, area);
        box(c, x + 3, y + 4, w, h, 0x24000000);
        // Keep the bitmap brush at the origin; move and scale the page as a unit.
        c->translate(x, y);
        c->scale(w / image->width(), h / image->height());
        c->drawImage(image.get(), 0, 0, 1);
        c->restore();
        info = format("第 {} / {} 页    ·    {} {}%", page.number + 1, page.total, fitWidth ? "适宽" : "整页",
                      int(100 * zoom));
    }
};
} // namespace
Ref<Workspace> pdf() {
    return gc::make<Reader>();
}
} // namespace studio
