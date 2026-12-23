#include "Player.h"
#include <windows.h>
#include <xaudio2.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <deque>
#include <stdexcept>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
}

namespace media {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

namespace {
void check(int result) {
    if (result >= 0) return;
    char reason[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(result, reason, sizeof(reason));
    throw std::runtime_error(reason);
}

struct Decoder {
    int index = -1;
    AVStream* stream = nullptr;
    AVCodecContext* codec = nullptr;
    ~Decoder() { avcodec_free_context(&codec); }

    void open(AVFormatContext* input, AVMediaType type) {
        const AVCodec* impl = nullptr;
        index = av_find_best_stream(input, type, -1, -1, &impl, 0);
        if (index < 0) return;
        stream = input->streams[index];
        if (stream->disposition & AV_DISPOSITION_ATTACHED_PIC) {
            index = -1;
            return;
        }
        codec = avcodec_alloc_context3(impl);
        if (!codec) throw std::bad_alloc();
        check(avcodec_parameters_to_context(codec, stream->codecpar));
        codec->pkt_timebase = stream->time_base;
        check(avcodec_open2(codec, impl, nullptr));
    }
};

struct Input {
    AVFormatContext* file = avformat_alloc_context();
    AVFrame* frame = av_frame_alloc();
    AVPacket* packet = av_packet_alloc();
    SwsContext* scaler = nullptr;
    SwrContext* resampler = nullptr;
    Decoder video, audio;
    ~Input() {
        av_packet_free(&packet);
        av_frame_free(&frame);
        avformat_close_input(&file);
        sws_freeContext(scaler);
        swr_free(&resampler);
    }

    std::shared_ptr<Picture> convert(double pts) {
        auto p = std::make_shared<Picture>();
        int w = p->width = frame->width, h = p->height = frame->height;
        if (w <= 0 || h <= 0 || w > 16384 || h > 16384) throw std::runtime_error("无效的视频尺寸");
        p->pts = pts;
        auto ratio = av_guess_sample_aspect_ratio(file, video.stream, frame);
        p->aspect = double(w) / h * (ratio.num > 0 && ratio.den > 0 ? av_q2d(ratio) : 1.0);
        p->bgra.resize(size_t(w) * h * 4 + AV_INPUT_BUFFER_PADDING_SIZE);
        scaler = sws_getCachedContext(scaler, w, h, AVPixelFormat(frame->format),
            w, h, AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!scaler) throw std::runtime_error("无法转换视频帧");
        uint8_t* dst[] = {p->bgra.data(), nullptr, nullptr, nullptr};
        int stride[] = {w * 4, 0, 0, 0};
        check(sws_scale(scaler, frame->data, frame->linesize, 0, h, dst, stride));
        return p;
    }

    std::vector<float> pcm() {
        if (!resampler) {
            AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
            check(swr_alloc_set_opts2(&resampler, &stereo, AV_SAMPLE_FMT_FLT, 48000,
                &frame->ch_layout, AVSampleFormat(frame->format), frame->sample_rate, 0, nullptr));
            check(swr_init(resampler));
        }
        int n = swr_get_out_samples(resampler, frame->nb_samples);
        check(n);
        std::vector<float> samples(n * 2);
        auto out = reinterpret_cast<uint8_t*>(samples.data());
        int count = swr_convert(resampler, &out, n, frame->extended_data, frame->nb_samples);
        check(count);
        samples.resize(count * 2);
        return samples;
    }
};

class Speaker {
    Microsoft::WRL::ComPtr<IXAudio2> engine;
    IXAudio2MasteringVoice* master = nullptr;
    IXAudio2SourceVoice* source = nullptr;
    bool running = false;
    float gain = -1;
    std::deque<std::vector<float>> buffers;
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
public:
    ~Speaker() {
        if (source) source->DestroyVoice();
        if (master) master->DestroyVoice();
        engine.Reset();
        if (SUCCEEDED(com)) CoUninitialize();
    }
    bool start() {
        if (FAILED(XAudio2Create(&engine)) || FAILED(engine->CreateMasteringVoice(&master))) return false;
        return reset();
    }
    bool reset() {
        if (source) source->DestroyVoice();
        source = nullptr;
        running = false;
        gain = -1;
        buffers.clear();
        WAVEFORMATEX fmt{WAVE_FORMAT_IEEE_FLOAT, 2, 48000, 48000 * 8, 8, 32, 0};
        return master && SUCCEEDED(engine->CreateSourceVoice(&source, &fmt));
    }
    void play(bool run) {
        if (!source || run == running) return;
        running = run;
        if (run) source->Start(); else source->Stop();
    }
    void volume(float level) {
        if (source && level != gain) {
            gain = level;
            source->SetVolume(gain);
        }
    }
    XAUDIO2_VOICE_STATE state() {
        XAUDIO2_VOICE_STATE s{};
        if (source) source->GetState(&s);
        while (buffers.size() > s.BuffersQueued) buffers.pop_front();
        return s;
    }
    void submit(std::vector<float> samples) {
        if (!source || samples.empty()) return;
        auto& data = buffers.emplace_back(std::move(samples));
        XAUDIO2_BUFFER b{};
        b.AudioBytes = UINT32(data.size() * sizeof(float));
        b.pAudioData = reinterpret_cast<const BYTE*>(data.data());
        if (FAILED(source->SubmitSourceBuffer(&b))) throw std::runtime_error("音频输出失败");
    }
};
}

Player::~Player() { close(); }

void Player::close() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
    std::lock_guard lock(mutex_);
    status_ = {};
}

void Player::open(std::string path) {
    close();
    stop_ = false;
    seek_ = -1;
    paused_ = false;
    {
        std::lock_guard lock(mutex_);
        status_.phase = Phase::opening;
    }
    worker_ = std::thread([this, path = std::move(path)] {
        try { run(path); }
        catch (const std::exception& e) {
            std::lock_guard lock(mutex_);
            status_.phase = Phase::failed;
            status_.error = e.what();
        }
    });
}

Status Player::status() const {
    std::lock_guard lock(mutex_);
    return status_;
}

void Player::volume(float gain) { volume_ = std::clamp(gain, 0.f, 1.f); }

void Player::toggle() {
    std::lock_guard lock(mutex_);
    if (status_.phase == Phase::ended) {
        paused_ = false;
        seek_ = 0;
    } else if (status_.phase == Phase::playing || status_.phase == Phase::paused) {
        paused_ = !paused_;
    }
}

void Player::seek(double seconds) {
    std::lock_guard lock(mutex_);
    if (status_.duration > 0)
        seek_ = std::clamp(seconds, 0.0, std::max(0.0, status_.duration - 0.05));
}

void Player::run(const std::string& path) {
    Input in;
    if (!in.file || !in.frame || !in.packet) throw std::bad_alloc();
    in.file->interrupt_callback = {[](void* p) -> int {
        return static_cast<Player*>(p)->stop_.load();
    }, this};
    AVDictionary* options = nullptr;
    av_dict_set(&options, "protocol_whitelist", "file", 0);
    int result = avformat_open_input(&in.file, path.c_str(), nullptr, &options);
    av_dict_free(&options);
    check(result);
    check(avformat_find_stream_info(in.file, nullptr));
    in.video.open(in.file, AVMEDIA_TYPE_VIDEO);
    in.audio.open(in.file, AVMEDIA_TYPE_AUDIO);
    if (!in.video.codec && !in.audio.codec) throw std::runtime_error("没有可播放的音视频轨道");

    Speaker speaker;
    bool output = in.audio.codec && speaker.start();
    double start = in.file->start_time == AV_NOPTS_VALUE ? 0 : double(in.file->start_time) / AV_TIME_BASE;
    double duration = std::max(0.0, double(in.file->duration) / AV_TIME_BASE);
    double now = 0, target = 0, audioEnd = 0, videoEnd = 0, audioBase = 0;
    bool eof = false, playing = false, priming = true;
    std::deque<std::shared_ptr<Picture>> pictures;
    std::shared_ptr<Picture> current;
    auto tick = Clock::now();
    auto publish = [&](Phase phase) {
        std::lock_guard lock(mutex_);
        status_.phase = phase;
        status_.video = in.video.codec != nullptr;
        status_.audio = in.audio.codec != nullptr;
        status_.output = output;
        status_.position = now;
        status_.duration = duration;
        status_.picture = current;
    };

    auto decode = [&](Decoder& decoder, AVPacket* packet) {
        if (!decoder.codec) return;
        check(avcodec_send_packet(decoder.codec, packet));
        while (!stop_ && seek_ < 0) {
            auto f = in.frame;
            int rc = avcodec_receive_frame(decoder.codec, f);
            if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF) break;
            check(rc);
            bool video = &decoder == &in.video;
            auto tb = av_q2d(decoder.stream->time_base);
            double pts = f->best_effort_timestamp == AV_NOPTS_VALUE ? (video ? videoEnd : audioEnd)
                : f->best_effort_timestamp * tb - start;
            if (video) {
                videoEnd = pts + (f->duration > 0 ? f->duration * tb : 1.0 / 30);
                if (videoEnd <= target && pts < target) continue;
                if (videoEnd < now - 0.1 && current) continue;
                pictures.push_back(in.convert(pts));
            } else {
                audioEnd = pts + double(f->nb_samples) / f->sample_rate;
                if (!output || audioEnd <= target) continue;
                auto samples = in.pcm();
                auto skip = std::clamp<int64_t>(int64_t((target - pts) * 48000), 0, samples.size() / 2);
                if (skip) samples.erase(samples.begin(), samples.begin() + skip * 2);
                auto s = speaker.state();
                if (!s.BuffersQueued) audioBase = std::max(target, pts) - double(s.SamplesPlayed) / 48000;
                speaker.submit(std::move(samples));
            }
        }
    };

    while (!stop_) {
        double requested = seek_.exchange(-1);
        if (requested >= 0) {
            check(av_seek_frame(in.file, -1, int64_t((requested + start) * AV_TIME_BASE), AVSEEK_FLAG_BACKWARD));
            if (in.video.codec) avcodec_flush_buffers(in.video.codec);
            if (in.audio.codec) avcodec_flush_buffers(in.audio.codec);
            swr_free(&in.resampler);
            if (output) output = speaker.reset();
            pictures.clear();
            current.reset();
            target = now = audioEnd = videoEnd = requested;
            priming = true;
            playing = eof = false;
        }

        auto time = Clock::now();
        auto audio = speaker.state();
        if (playing) {
            if (audio.BuffersQueued && audioBase <= now + 0.01)
                now = std::max(now, audioBase + double(audio.SamplesPlayed) / 48000);
            else
                now += std::chrono::duration<double>(time - tick).count();
        }
        tick = time;
        while (!pictures.empty() && (pictures.front()->pts <= now + 0.005 || !current)) {
            current = pictures.front();
            pictures.pop_front();
        }
        bool full = pictures.size() >= 6 || audio.BuffersQueued >= 28 ||
                    (!output && audioEnd > now + 0.5);
        if (priming && (eof || full || ((current || !in.video.codec) &&
                (!in.audio.codec || audioEnd > target + 0.08)))) priming = false;
        double end = std::max(videoEnd, audioEnd);
        bool ended = eof && pictures.empty() && !audio.BuffersQueued && now >= end;
        bool run = !priming && !paused_ && !ended;
        speaker.volume(volume_);
        speaker.play(run && audioBase <= now + 0.01);
        playing = run;
        if (ended) {
            if (duration <= 0) duration = end;
            now = duration;
        }
        if (!priming) publish(ended ? Phase::ended : run ? Phase::playing : Phase::paused);

        if (eof || full || (!priming && !run)) {
            std::this_thread::sleep_for(run ? 3ms : 12ms);
            continue;
        }
        int rc = av_read_frame(in.file, in.packet);
        if (rc == AVERROR_EOF) {
            decode(in.video, nullptr);
            decode(in.audio, nullptr);
            eof = true;
        } else {
            check(rc);
            if (in.packet->stream_index == in.video.index) decode(in.video, in.packet);
            if (in.packet->stream_index == in.audio.index) decode(in.audio, in.packet);
            av_packet_unref(in.packet);
        }
    }
}
} // namespace media
