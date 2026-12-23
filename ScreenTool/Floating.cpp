#include "Hub.h"
#include "Core/Canvas.h"
#include <commdlg.h>
#include <dwmapi.h>
#include <algorithm>
#include <format>

namespace tools {
namespace {
void highlight(HWND& border, RECT r) {
    if (!border) {
        border = CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,
            L"STATIC",L"",WS_POPUP|SS_BLACKRECT,0,0,1,1,nullptr,nullptr,nullptr,nullptr);
        if (!border) return;
        SetLayeredWindowAttributes(border,0,220,LWA_ALPHA);
    }
    int w=r.right-r.left, h=r.bottom-r.top;
    if (w<=0 || h<=0) { ShowWindow(border,SW_HIDE); return; }
    auto outer=CreateRectRgn(0,0,w,h), inner=CreateRectRgn(3,3,w-3,h-3);
    if (w>6 && h>6) CombineRgn(outer,outer,inner,RGN_DIFF);
    DeleteObject(inner);
    if (!SetWindowRgn(border,outer,FALSE)) DeleteObject(outer);
    SetWindowPos(border,HWND_TOPMOST,r.left,r.top,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    HDC dc=GetDC(border);
    auto brush=CreateSolidBrush(RGB(0,204,150));
    RECT rect{0,0,w,h};
    FillRect(dc,&rect,brush);
    DeleteObject(brush);
    ReleaseDC(border,dc);
}

class RegionView final : public View {
    Ref<Image> bitmap{this};
public:
    RECT area{};
    void update() {
        auto pixels=snip::Pixels::grab(area);
        if (pixels.data.empty()) return;
        getWindow()->canvas->updateVideoFrame(bitmap,pixels.width,pixels.height,
            reinterpret_cast<const unsigned char*>(pixels.data.data()));
        invalidDraw();
    }
    void draw_self(Canvas* canvas) override {
        View::draw_self(canvas);
        if (!bitmap) return;
        float w=float(bitmap->width()),h=float(bitmap->height());
        float scale=std::min(frame.width/w,frame.height/h);
        canvas->drawImageAtRect(bitmap.get(),0,0,w,h,(frame.width-w*scale)/2,(frame.height-h*scale)/2,w*scale,h*scale,1);
    }
};
}

void Hub::cancelProbe() {
    probing=false;
    samplePending=false;
    if (outline) DestroyWindow(std::exchange(outline,nullptr));
    if (GetCapture()==hwnd) ReleaseCapture();
    SetCursor(LoadCursorW(nullptr,IDC_ARROW));
}

void Hub::sampleProbe() {
    using namespace std::chrono_literals;
    if (probeBounds.valid()) {
        if (probeBounds.wait_for(0ms)!=std::future_status::ready) return;
        auto bounds=probeBounds.get();
        // UIA can lag behind mouse messages. Show each completed result immediately,
        // then replace it with the newest pending point below.
        if (probing && page==Page::automation && !IsRectEmpty(&bounds))
            highlight(outline,bounds);
    }
    // Keep at most one provider call in flight. Mouse moves replace the pending point.
    if (samplePending && probing && page==Page::automation) {
        samplePending=false;
        probeBounds=std::async(std::launch::async,automationBounds,probeCursor);
    }
}

void Hub::updateProbe(POINT p, bool finish) {
    SetCursor(LoadCursorW(nullptr,IDC_CROSS));
    ClientToScreen(hwnd,&p);
    auto w=WindowFromPoint(p);
    RECT r{};
    if (!finish) {
        if (page==Page::automation) {
            // UI Automation supplies the control rectangle asynchronously. Do not
            // paint the containing HWND here or it will visibly fight the UIA result.
            probeCursor=p;
            samplePending=true;
            if (!probeBounds.valid()) sampleProbe();
        } else if (w && GetWindowRect(w,&r)) {
            highlight(outline,r);
        } else if (outline) {
            ShowWindow(outline,SW_HIDE);
        }
        return;
    }
    cancelProbe();
    DWORD pid{};
    if ((page!=Page::probe && page!=Page::automation) || !w || !GetWindowThreadProcessId(w,&pid)) return;
    currentWindow()->point=p;
    currentWindow()->target={int64_t(w),{},false,int(pid)};
    insFocus()->blur();
    setField("");
    action(Action::refresh);
}

void Hub::startRegion(RECT area) {
    auto restore=[&]{ShowWindow(hwnd,SW_RESTORE);SetForegroundWindow(hwnd);react();};
    int w=area.right-area.left,h=area.bottom-area.top;
    if (w<=0 || h<=0) return restore();
    bool live=page==Page::live;
    if (!live) {
        if (w<32 || h<32 || w>4096 || h>4096) {
            restore();
            return notify("录制区域宽高需在 32 至 4096 像素之间");
        }
        wchar_t file[32768]=L"屏幕录制.mp4";
        OPENFILENAMEW dialog{sizeof(dialog)};
        dialog.hwndOwner=hwnd; dialog.lpstrFilter=L"MP4 视频\0*.mp4\0";
        dialog.lpstrDefExt=L"mp4"; dialog.lpstrFile=file; dialog.nMaxFile=std::size(file);
        dialog.Flags=OFN_OVERWRITEPROMPT|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST;
        if (!GetSaveFileNameW(&dialog)) return restore();
        movie.path=file;
        movieMessage.clear();
    }
    auto win=gc::make<Window>();
    win->showFps=false;
    win->devicePixelRatio=1;
    auto window=HWND(win->id);
    auto self=pinRef(this);
    MONITORINFO info{sizeof(info)};
    GetMonitorInfoW(MonitorFromRect(&area,MONITOR_DEFAULTTONEAREST),&info);
    auto work=info.rcWork;
    int width=live?std::min<int>(480,work.right-work.left):210;
    int height=live?std::clamp(width*h/w+40,160,500):86;
    int x=area.left-width-16 >= work.left ? area.left-width-16 : work.right-width-16;
    int y=area.bottom+height+16 <= work.bottom ? area.bottom+8 : work.top+16;
    win->setRect(float(x),float(y),float(width),float(height));
    if (live) {
        previewWindow=window;
        win->setTitle(std::format("实时区域预览 · {} × {}",w,h).c_str());
        auto view=gc::make<RegionView>();
        view->area=area;
        view->backgroundColor=0xff141b1b;
        win->setRootView(view.get());
        auto refresh=mkTimerInterval(CLOSURE([view]{if (view->getWindow()) view->update();}),80);
        win->onClosed=CLOSURE([self,refresh](Window*){
            refresh->cancel(); self->previewWindow=nullptr;
            if (IsWindow(self->hwnd)) {ShowWindow(self->hwnd,SW_RESTORE); self->react();}
        });
    } else {
        recordWindow=window;
        win->setTitle("录制中");
        auto stop=gc::make<Button>();
        stop->setLabel("停止录制");
        stop->normalBg=0xffb83236;
        stop->hoverBg=0xffd83737;
        stop->onClick=CLOSURE([self](MouseEvent*){ self->movie.stop(); });
        win->setRootView(stop.get());
        stop->react();
        auto start=GetTickCount64();
        auto elapsed=mkTimerInterval(CLOSURE([window,start]{
            auto seconds=(GetTickCount64()-start)/1000;
            SetWindowTextW(window,std::format(L"录制中  {:02}:{:02}",seconds/60,seconds%60).c_str());
        }),1000);
        win->onClosed=CLOSURE([self,elapsed](Window*){
            elapsed->cancel(); self->recordWindow=nullptr; self->movie.stop();
        });
    }
    SetWindowDisplayAffinity(window,WDA_EXCLUDEFROMCAPTURE);
    setPinned(window,true);
    win->show();
    DwmFlush();
    if (!live) movie.start(area,movie.path);
    react();
}

void Hub::endRegion() {
    movieMessage=movie.finish();
    if (recordWindow) DestroyWindow(recordWindow);
    ShowWindow(hwnd,SW_RESTORE);
    react();
    notify(movieMessage.empty()?"已保存 MP4":movieMessage);
}
}
