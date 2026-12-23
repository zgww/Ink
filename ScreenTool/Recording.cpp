#include "Recording.h"
#include "Capture.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <format>
#include <thread>

namespace tools {
namespace {
using Microsoft::WRL::ComPtr;
constexpr int fps = 20;
void check(HRESULT hr) { if (FAILED(hr)) throw hr; }

void writeMovie(RECT area, const std::filesystem::path& path, const std::atomic_bool& stop) {
    // Pad odd dimensions inside the encoder buffer, without sampling outside the selection.
    int w = (area.right-area.left+1)&~1, h = (area.bottom-area.top+1)&~1;
    if (w < 32 || h < 32 || w > 4096 || h > 4096) throw E_INVALIDARG;
    ComPtr<IMFSinkWriter> writer;
    check(MFCreateSinkWriterFromURL(path.c_str(),nullptr,nullptr,&writer));
    auto media = [&](GUID format) {
        ComPtr<IMFMediaType> type;
        check(MFCreateMediaType(&type));
        check(type->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video));
        check(type->SetGUID(MF_MT_SUBTYPE,format));
        check(type->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive));
        check(MFSetAttributeSize(type.Get(),MF_MT_FRAME_SIZE,w,h));
        check(MFSetAttributeRatio(type.Get(),MF_MT_FRAME_RATE,fps,1));
        check(MFSetAttributeRatio(type.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1));
        return type;
    };
    DWORD stream{};
    auto output = media(MFVideoFormat_H264);
    check(output->SetUINT32(MF_MT_AVG_BITRATE,std::clamp(w*h*4,1000000,32000000)));
    check(writer->AddStream(output.Get(),&stream));
    auto input = media(MFVideoFormat_RGB32);
    check(input->SetUINT32(MF_MT_DEFAULT_STRIDE,UINT32(-w*4)));
    check(writer->SetInputMediaType(stream,input.Get(),nullptr));
    check(writer->BeginWriting());
    using clock = std::chrono::steady_clock;
    auto start = clock::now();
    LONGLONG time = 0;
    do {
        auto pixels = snip::Pixels::grab(area);
        if (pixels.data.empty()) throw E_FAIL;
        ComPtr<IMFMediaBuffer> buffer;
        const DWORD size = w*h*4;
        check(MFCreateMemoryBuffer(size,&buffer));
        BYTE* dest{};
        check(buffer->Lock(&dest,nullptr,nullptr));
        for (int y=0;y<h;++y) {
            auto row = pixels.data.data()+std::min(y,pixels.height-1)*pixels.width;
            auto dst = reinterpret_cast<uint32_t*>(dest)+(h-y-1)*w;
            std::copy_n(row,pixels.width,dst);
            if (w>pixels.width) dst[w-1]=dst[w-2];
        }
        check(buffer->Unlock());
        check(buffer->SetCurrentLength(size));
        ComPtr<IMFSample> sample;
        check(MFCreateSample(&sample));
        check(sample->AddBuffer(buffer.Get()));
        check(sample->SetSampleTime(time));
        check(sample->SetSampleDuration(10000000/fps));
        check(writer->WriteSample(stream,sample.Get()));
        time = std::max<LONGLONG>(time+10000000/fps,std::chrono::duration_cast<std::chrono::nanoseconds>(clock::now()-start).count()/100);
        std::this_thread::sleep_until(start+std::chrono::nanoseconds(time*100));
    } while (!stop);
    check(writer->Finalize());
}
}

void Recording::start(RECT area, const std::filesystem::path& output) {
    if (active()) return;
    path = output;
    stopping = false;
    job = std::async(std::launch::async,[this,area]() -> std::string {
        auto temp = path;
        temp += std::format(L".{}.{}.mp4",GetCurrentProcessId(),GetTickCount64());
        try {
            check(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
            struct Com { ~Com(){CoUninitialize();} } com;
            check(MFStartup(MF_VERSION));
            struct Media { ~Media(){MFShutdown();} } media;
            writeMovie(area,temp,stopping);
            if (!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
                throw HRESULT_FROM_WIN32(GetLastError());
            return {};
        } catch (HRESULT hr) {
            DeleteFileW(temp.c_str());
            return std::format("MP4 录制失败 (0x{:08X})",DWORD(hr));
        } catch (...) {
            DeleteFileW(temp.c_str());
            return "录制失败";
        }
    });
}
}
