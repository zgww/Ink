#include "RemoteVideoView.h"
#include "Core/Canvas.h"
#include "Core/Focus.h"
#include <condition_variable>
#include <deque>
#include <thread>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libswscale/swscale.h>
}

struct RemoteVideoView::Decoder {
    struct Picture {
        int width = 0, height = 0;
        std::vector<uint8_t> pixels;
    };
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<std::vector<uint8_t>> packets;
    size_t queuedBytes = 0;
    Picture latest;
    bool stopping = false, failed = false;
    AVCodecContext* ctx = nullptr;
    AVPacket* packet = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    AVFrame* cpu = av_frame_alloc();
    SwsContext* convert = nullptr;
    std::thread worker{[this] { run(); }};

    ~Decoder() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        ready.notify_one();
        worker.join();
        av_packet_free(&packet);
        av_frame_free(&frame);
        av_frame_free(&cpu);
        avcodec_free_context(&ctx);
        sws_freeContext(convert);
    }

    bool open(bool hardware) {
        avcodec_free_context(&ctx);
        auto codec = avcodec_find_decoder(AV_CODEC_ID_H264);
        if (!codec || !(ctx = avcodec_alloc_context3(codec))) return false;
        ctx->thread_count = 1;
        ctx->max_pixels = 8192 * 4320;
        if (hardware) {
            if (av_hwdevice_ctx_create(&ctx->hw_device_ctx, AV_HWDEVICE_TYPE_D3D11VA,
                                       nullptr, nullptr, 0) < 0) return false;
            ctx->get_format = [](AVCodecContext*, const AVPixelFormat* formats) {
                for (auto p = formats; *p != AV_PIX_FMT_NONE; ++p)
                    if (*p == AV_PIX_FMT_D3D11) return *p;
                return AV_PIX_FMT_NONE;
            };
        }
        return avcodec_open2(ctx, codec, nullptr) >= 0;
    }

    bool decode() {
        if (avcodec_send_packet(ctx, packet) < 0) return false;
        for (;;) {
            int ret = avcodec_receive_frame(ctx, frame);
            if (ret == AVERROR(EAGAIN)) return true;
            if (ret < 0) return false;
            auto src = frame;
            if (frame->format == AV_PIX_FMT_D3D11) {
                av_frame_unref(cpu);
                if (av_hwframe_transfer_data(cpu, frame, 0) < 0) return false;
                src = cpu;
            }
            int w = frame->width, h = frame->height;
            convert = sws_getCachedContext(convert, w, h, AVPixelFormat(src->format), w, h,
                AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
            if (!convert) return false;
            Picture result{w, h};
            result.pixels.resize(size_t(w) * h * 4);
            uint8_t* dst[4] = {result.pixels.data()};
            int stride[4] = {w * 4};
            if (sws_scale(convert, src->data, src->linesize, 0, h, dst, stride) != h) return false;
            std::lock_guard lock(mutex);
            latest = std::move(result);
        }
    }

    void run() {
        bool hardware = open(true);
        if (packet && frame && cpu && (hardware || open(false))) {
            for (;;) {
                std::vector<uint8_t> data;
                {
                    std::unique_lock lock(mutex);
                    ready.wait(lock, [&] { return stopping || !packets.empty(); });
                    if (stopping) return;
                    data = std::move(packets.front());
                    packets.pop_front();
                    queuedBytes -= data.size();
                }
                // Strip the protocol timestamp; av_new_packet supplies FFmpeg's required padding.
                av_packet_unref(packet);
                if (av_new_packet(packet, int(data.size() - 8)) < 0) break;
                memcpy(packet->data, data.data() + 8, packet->size);
                if (!decode()) {
                    if (!hardware || !open(false) || !decode()) break;
                    hardware = false;
                }
            }
        }
        std::lock_guard lock(mutex);
        failed = true;
    }
};

RemoteVideoView::RemoteVideoView() = default;
RemoteVideoView::~RemoteVideoView() = default;

void RemoteVideoView::startStream() {
    stopStream();
    decoder = std::make_unique<Decoder>();
}

void RemoteVideoView::stopStream() {
    insFocus()->blurNode(this);
    decoder.reset();
    events.clear();
    bitmap.reset();
}

bool RemoteVideoView::feedPacket(std::vector<uint8_t> data) {
    if (!decoder || data.size() <= 8) return false;
    std::lock_guard lock(decoder->mutex);
    if (decoder->packets.size() >= 60 || decoder->queuedBytes + data.size() > 32 * 1024 * 1024) return false;
    decoder->queuedBytes += data.size();
    decoder->packets.push_back(std::move(data));
    decoder->ready.notify_one();
    return true;
}

bool RemoteVideoView::tickFrame() {
    if (!decoder) return false;
    std::lock_guard lock(decoder->mutex);
    if (!decoder->latest.pixels.empty()) invalidDraw();
    return !decoder->failed;
}

Rect RemoteVideoView::pictureRect(Rect bounds) const {
    if (!bitmap || bounds.w <= 0 || bounds.h <= 0) return {};
    float scale = std::min(bounds.w / bitmap->width(), bounds.h / bitmap->height());
    float w = bitmap->width() * scale, h = bitmap->height() * scale;
    return {bounds.x + (bounds.w - w) / 2, bounds.y + (bounds.h - h) / 2, w, h};
}

void RemoteVideoView::draw_self(Canvas* canvas) {
    View::draw_self(canvas);
    if (!decoder) return;
    Decoder::Picture frame;
    {
        std::lock_guard lock(decoder->mutex);
        frame = std::move(decoder->latest);
    }
    if (!frame.pixels.empty())
        canvas->updateVideoFrame(bitmap, frame.width, frame.height, frame.pixels.data());
    auto r = pictureRect(getViewRect());
    if (!r.isEmpty()) canvas->drawImageAtRect(bitmap.get(), 0, 0, float(bitmap->width()),
        float(bitmap->height()), r.x, r.y, r.w, r.h, 1);
}
