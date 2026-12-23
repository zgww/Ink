// ============================================================================
// VideoEncoder.cpp — FFmpeg H.264 编码
// ============================================================================
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <cstdio>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

#include "VideoEncoder.h"

bool VideoEncoder::init(int iw, int ih, int fps, int bitrateKbps) {
    close();
    w = iw; h = ih;

    for (auto candidate : {"h264_nvenc", "h264_mf", "libopenh264", "libx264"}) {
        auto* codec = avcodec_find_encoder_by_name(candidate);
        if (!codec) continue;
        enc = avcodec_alloc_context3(codec);
        if (!enc) return false;
        name = candidate;
        enc->width = w;
        enc->height = h;
        enc->time_base = {1, fps};
        enc->framerate = {fps, 1};
        enc->pix_fmt = name == "libopenh264" || name == "libx264" ? AV_PIX_FMT_YUV420P : AV_PIX_FMT_NV12;
        enc->bit_rate = bitrateKbps * 1000;
        enc->gop_size = fps * 2;
        enc->max_b_frames = 0;
        enc->thread_count = 1;
        enc->flags |= AV_CODEC_FLAG_LOW_DELAY;
        if (name == "h264_nvenc") {
            av_opt_set(enc->priv_data, "preset", "p1", 0);
            av_opt_set(enc->priv_data, "tune", "ll", 0);
            av_opt_set(enc->priv_data, "zerolatency", "1", 0);
        } else if (name == "libx264") {
            av_opt_set(enc->priv_data, "preset", "veryfast", 0);
            av_opt_set(enc->priv_data, "tune", "zerolatency", 0);
        }
        if (avcodec_open2(enc, codec, nullptr) == 0) break;
        avcodec_free_context(&enc);
    }
    if (!enc) { close(); return false; }

    frame = av_frame_alloc();
    if (!frame) { close(); return false; }
    frame->format = enc->pix_fmt;
    frame->width = w;
    frame->height = h;
    if (av_frame_get_buffer(frame, 32) < 0) { close(); return false; }

    sws = sws_getContext(w, h, AV_PIX_FMT_BGRA, w, h, enc->pix_fmt,
                         SWS_BILINEAR | SWS_ACCURATE_RND, nullptr, nullptr, nullptr);
    if (!sws) { printf("[enc] sws_getContext failed\n"); close(); return false; }

    printf("[enc] encoder %s %dx%d @%dfps ready\n", name.c_str(), w, h, fps);
    return true;
}

bool VideoEncoder::drainPackets(std::vector<std::vector<uint8_t>>& out) {
    AVPacket* pkt = av_packet_alloc();
    if (!pkt) return false;
    bool ok = true;
    for (;;) {
        int ret = avcodec_receive_packet(enc, pkt);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) break;
        if (ret < 0) { ok = false; break; }
        out.emplace_back(pkt->data, pkt->data + pkt->size);
        av_packet_unref(pkt);
    }
    av_packet_free(&pkt);
    return ok;
}

bool VideoEncoder::encodeBGRA(const uint8_t* bgra, int64_t pts,
                              std::vector<std::vector<uint8_t>>& out) {
    if (!enc || !frame || !sws) return false;
    if (av_frame_make_writable(frame) < 0) return false;
    const uint8_t* src[4] = { bgra };
    int srcStride[4] = { w * 4 };
    if (sws_scale(sws, src, srcStride, 0, h, frame->data, frame->linesize) != h) return false;
    frame->pts = pts;

    int ret = avcodec_send_frame(enc, frame);
    if (ret < 0) return false;
    return drainPackets(out);
}

void VideoEncoder::flush(std::vector<std::vector<uint8_t>>& out) {
    if (!enc) return;
    avcodec_send_frame(enc, nullptr);
    drainPackets(out);
}

void VideoEncoder::close() {
    if (sws) { sws_freeContext(sws); sws = nullptr; }
    if (frame) { av_frame_free(&frame); }
    if (enc) { avcodec_free_context(&enc); }
    name.clear();
}
