#include "Terminal.h"
#include "Core/Canvas.h"
#include "Core/Clipboard.h"
#include "Core/KeyEvent.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <winrt/base.h>
#include <format>

namespace cmd {
namespace {
constexpr int bg = 0xff101620, fg = 0xffdce6f2, accent = 0xff6ee4c5;
constexpr float left=15, top=12, footer=30;
constexpr int palette[] = {0x17202b,0xeb656d,0x68cd96,0xe8bc6a,0x709ef2,0xc897ef,0x47bbcb,0xdce6f2,
                           0x74849a,0xff8e94,0x92eeb4,0xffdf93,0x94bdff,0xe3b5ff,0x82e9ec,0xffffff};

void box(Canvas* c,float x,float y,float w,float h,int color) {
    c->beginPath(); c->rect(x,y,w,h); c->fillColorByInt32(color); c->fill();
}
void append(std::wstring& text,const VTermScreenCell& cell) {
    if (cell.chars[0]==UINT32_MAX) return;
    if (!cell.chars[0] || cell.attrs.conceal) { text+=L' '; return; }
    for (auto cp:cell.chars) {
        if (!cp) break;
        if (cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff)) cp=0xfffd;
        if (cp<=0xffff) text+=wchar_t(cp);
        else {
            cp-=0x10000;
            text+=wchar_t(0xd800+(cp>>10)); text+=wchar_t(0xdc00+(cp&1023));
        }
    }
}
int color(VTermScreen* screen,VTermColor value) {
    if (VTERM_COLOR_IS_DEFAULT_FG(&value)) return fg;
    if (VTERM_COLOR_IS_DEFAULT_BG(&value)) return bg;
    vterm_screen_convert_color_to_rgb(screen,&value);
    return int(0xff000000u | (value.rgb.red<<16) | (value.rgb.green<<8) | value.rgb.blue);
}
VTermKey special(int vk) {
    switch (vk) {
    case VK_RETURN: return VTERM_KEY_ENTER;
    case VK_TAB: return VTERM_KEY_TAB;
    case VK_BACK: return VTERM_KEY_BACKSPACE;
    case VK_ESCAPE: return VTERM_KEY_ESCAPE;
    case VK_LEFT: return VTERM_KEY_LEFT;
    case VK_RIGHT: return VTERM_KEY_RIGHT;
    case VK_UP: return VTERM_KEY_UP;
    case VK_DOWN: return VTERM_KEY_DOWN;
    case VK_HOME: return VTERM_KEY_HOME;
    case VK_END: return VTERM_KEY_END;
    case VK_INSERT: return VTERM_KEY_INS;
    case VK_DELETE: return VTERM_KEY_DEL;
    case VK_PRIOR: return VTERM_KEY_PAGEUP;
    case VK_NEXT: return VTERM_KEY_PAGEDOWN;
    }
    if (vk>=VK_F1 && vk<=VK_F12) return VTermKey(VTERM_KEY_FUNCTION(vk-VK_F1+1));
    return VTERM_KEY_NONE;
}
}

Terminal::Terminal() {
    backgroundColor=bg; needClip=true; cursor="text";
}
Terminal::~Terminal() { if (vt) vterm_free(vt); }

void Terminal::start() {
    if (vt) vterm_free(vt);
    history.clear(); scroll=0; edge=anchor=-1; caret=true; alternate=false;
    vt=vterm_new(rows,cols);
    vterm_set_utf8(vt,1);
    screen=vterm_obtain_screen(vt);
    vterm_screen_enable_altscreen(screen,1);
    static const VTermScreenCallbacks callbacks=[] {
        VTermScreenCallbacks cb{};
        cb.settermprop=[](VTermProp prop,VTermValue* val,void* data) {
            auto& t=*static_cast<Terminal*>(data);
            if (prop==VTERM_PROP_CURSORVISIBLE) t.caret=val->boolean!=0;
            if (prop==VTERM_PROP_ALTSCREEN) { t.alternate=val->boolean!=0; t.scroll=0; }
            return 1;
        };
        cb.sb_pushline=[](int count,const VTermScreenCell* cells,void* data) {
            auto& t=*static_cast<Terminal*>(data);
            t.history.emplace_back(cells,cells+count);
            if (t.history.size()>3000) t.history.pop_front();
            if (t.scroll) t.scroll=std::min(t.scroll+1,int(t.history.size()));
            else t.edge=t.anchor=-1;
            return 1;
        };
        cb.sb_popline=[](int count,VTermScreenCell* cells,void* data) {
            auto& t=*static_cast<Terminal*>(data);
            if (t.history.empty()) return 0;
            auto& line=t.history.back();
            VTermScreenCell blank{}; blank.width=1;
            blank.fg.type=VTERM_COLOR_DEFAULT_FG; blank.bg.type=VTERM_COLOR_DEFAULT_BG;
            std::fill_n(cells,count,blank);
            std::copy_n(line.begin(),std::min(count,int(line.size())),cells);
            t.history.pop_back();
            return 1;
        };
        cb.sb_clear=[](void* data) {
            auto& t=*static_cast<Terminal*>(data);
            t.history.clear(); t.scroll=0; t.edge=t.anchor=-1;
            return 1;
        };
        return cb;
    }();
    vterm_screen_set_callbacks(screen,&callbacks,this);
    vterm_screen_reset(screen,1);
    auto state=vterm_obtain_state(vt);
    for (int i=0;i<16;++i) {
        VTermColor col{};
        vterm_color_rgb(&col,uint8_t(palette[i]>>16),uint8_t(palette[i]>>8),uint8_t(palette[i]));
        vterm_state_set_palette_color(state,i,&col);
    }
    vterm_state_set_bold_highbright(state,1);
    vterm_output_set_callback(vt,[](const char* s,size_t len,void* data){
        static_cast<Terminal*>(data)->send({s,len});
    },this);
    status=session.start(cols,rows);
    active=status.empty();
    if (active) timer=mkTimerInterval(CLOSURE([self=pinRef(this)]{ self->tick(); }),16);
    invalidDraw();
}

void Terminal::shutdown() {
    if (timer) timer->cancel();
    timer=nullptr;
    active=false;
    feed(session.close());
}
void Terminal::feed(std::string_view bytes) {
    if (!vt || bytes.empty()) return;
    vterm_input_write(vt,bytes.data(),bytes.size());
    vterm_screen_flush_damage(screen);
    invalidDraw();
}
void Terminal::tick() {
    if (!active) return;
    feed(session.take());
    DWORD code{};
    if (session.exited(code)) {
        shutdown();
        status=std::format("CMD 已退出（{}）  ·  按 Enter 重新启动",code);
        invalidDraw();
    }
}
void Terminal::fit(Canvas* canvas) {
    canvas->fontFace("Consolas"); canvas->fontSize(float(font));
    canvas->textAlign(CANVAS_ALIGN_LEFT|CANVAS_ALIGN_MIDDLE);
    cw=std::max(1.f,canvas->textBounds(0,0,"0000000000",nullptr,nullptr)/10);
    ch=std::ceil(font*1.34f);
    int w=std::clamp(int((frame.width-left*2)/cw),10,600);
    int h=std::clamp(int((frame.height-top*2-footer)/ch),3,300);
    if (w==cols && h==rows) return;
    rows=h; cols=w; edge=anchor=-1; scroll=0;
    if (!vt) start();
    else { vterm_set_size(vt,rows,cols); session.resize(cols,rows); }
}

VTermScreenCell Terminal::cell(int r,int col) const {
    VTermScreenCell result{};
    if (r>=0) vterm_screen_get_cell(screen,{r,col},&result);
    else {
        auto& line=history[history.size()+r];
        if (col<int(line.size())) return line[col];
        result.width=1; result.bg.type=VTERM_COLOR_DEFAULT_BG;
    }
    return result;
}
std::string Terminal::extract(int first,int last) const {
    std::wstring out;
    for (int pos=first;pos<last;++pos) {
        if (pos>first && pos%cols==0) {
            while (!out.empty() && out.back()==L' ') out.pop_back();
            out+=L"\r\n";
        }
        append(out,cell(pos/cols-scroll,pos%cols));
    }
    while (!out.empty() && (out.back()==L' ' || out.back()==L'\r' || out.back()==L'\n')) out.pop_back();
    return winrt::to_string(out);
}
std::string Terminal::text() const { return extract(0,rows*cols); }
void Terminal::copy() {
    if (anchor==edge) return;
    auto value=extract(std::min(anchor,edge),std::max(anchor,edge));
    if (!value.empty()) Clipboard_setText(value.c_str());
    anchor=edge=-1; invalidDraw();
}
void Terminal::paste() {
    if (!active) return;
    auto data=Clipboard_getText();
    if (data.size()>65536) { status="粘贴内容超过 64 KB"; invalidDraw(); return; }
    if (data.find_first_of("\r\n")!=data.npos && MessageBoxW(HWND(getWindow()->id),
        L"粘贴内容含换行，可能直接执行命令。确定继续？",L"Ink CMD",MB_OKCANCEL|MB_DEFBUTTON2|MB_ICONWARNING)!=IDOK) return;
    std::string clean;
    for (size_t i=0;i<data.size();++i) {
        unsigned char c=data[i];
        if (c=='\r' || c=='\n') {
            if (c=='\r' && i+1<data.size() && data[i+1]=='\n') ++i;
            clean+='\r';
        } else if (c>=32 && c!=127) clean+=char(c);
        else if (c=='\t') clean+=' ';
    }
    vterm_keyboard_start_paste(vt); send(clean); vterm_keyboard_end_paste(vt);
}
void Terminal::send(std::string_view bytes) {
    if (!active) return;
    scroll=0; edge=anchor=-1;
    status=session.send(bytes) ? "" : "输入队列已满，请稍后重试";
    invalidDraw();
}
void Terminal::moveScroll(int lines) {
    scroll=alternate ? 0 : std::clamp(scroll+lines,0,int(history.size()));
    anchor=edge=-1; selecting=false; invalidDraw();
}
void Terminal::selectAt(float x,float y,bool begin) {
    int r=std::clamp(int((y-top)/ch),0,rows-1);
    int c=std::clamp(int((x-left)/cw+0.5f),0,cols);
    if (c<cols && cell(r-scroll,c).chars[0]==UINT32_MAX) --c;
    edge=r*cols+std::max(0,c);
    if (begin) { anchor=edge; selecting=true; }
    invalidDraw();
}
void Terminal::onEvent(Event* e) {
    View::onEvent(e);
    auto m=dynamic_cast<MouseEvent*>(e);
    if (!vt || !m || m->isCapture) return;
    if (auto wheel=dynamic_cast<WheelEvent*>(m)) {
        int dir=wheel->deltaY>0 ? 1 : -1;
        if (wheel->ctrl) { font=std::clamp(font+dir,11,32); invalidDraw(); }
        else moveScroll(dir*3);
    } else if (m->isMouseDown && m->button==2) {
        if (edge!=anchor) copy(); else paste();
    } else if (m->isMouseDown && m->button==0) selectAt(m->clientX,m->clientY,true);
    else if (selecting && (m->isMouseMove || m->isMouseUp)) {
        if (anchor>=0) selectAt(m->clientX,m->clientY,false);
        if (m->isMouseUp) selecting=false;
    }
}

void Terminal::key(KeyEvent& key) {
    int vk=key.char_code;
    if (key.ctrl && !key.alt) {
        if (key.shift && vk=='N') {
            auto window=createWindow(); window->moveToCenter(); window->show(); return;
        }
        if (vk=='C' && (key.shift || edge!=anchor)) { copy(); return; }
        if (vk=='V') { paste(); return; }
        if (vk==VK_OEM_PLUS || vk==VK_ADD || vk==VK_OEM_MINUS || vk==VK_SUBTRACT || vk=='0') {
            font=vk=='0' ? 17 : std::clamp(font+((vk==VK_OEM_PLUS || vk==VK_ADD)?1:-1),11,32);
            invalidDraw(); return;
        }
        if (vk>='A' && vk<='Z') { send(std::string(1,char(vk-'A'+1))); return; }
    }
    if (key.shift && (vk==VK_PRIOR || vk==VK_NEXT)) { moveScroll(vk==VK_PRIOR ? rows-1 : 1-rows); return; }
    if (key.shift && vk==VK_INSERT) { paste(); return; }
    if (!active) { if (vk==VK_RETURN) start(); return; }
    auto k=special(vk);
    if (k!=VTERM_KEY_NONE) vterm_keyboard_key(vt,k,VTermModifier((key.shift?VTERM_MOD_SHIFT:0)|
        (key.ctrl?VTERM_MOD_CTRL:0)|(key.alt?VTERM_MOD_ALT:0)));
}
void Terminal::windowEvent(Event* e) {
    if (auto f=dynamic_cast<WindowFocusEvent*>(e)) {
        focused=f->isFocus;
        if (!focused) { composition.clear(); selecting=false; }
        invalidDraw(); return;
    }
    if (!vt) return;
    if (auto input=dynamic_cast<TextInputEvent*>(e)) { composition.clear(); send(input->text); }
    if (auto ime=dynamic_cast<TextEditingEvent*>(e)) { composition=ime->text; invalidDraw(); }
    if (auto k=dynamic_cast<KeyEvent*>(e); k && k->isKeyDown && composition.empty()) key(*k);
}

void Terminal::drawLine(Canvas* canvas,int row) {
    float y=top+ch*row;
    int first=std::min(edge,anchor), last=std::max(edge,anchor);
    int start=0, foreground=fg, background=bg;
    bool underline=false;
    std::wstring run;
    auto flush=[&](int end) {
        float x=left+start*cw;
        if (background!=bg) box(canvas,x,y,(end-start)*cw,ch,background);
        if (underline) box(canvas,x,y+ch-2,(end-start)*cw,1,foreground);
        while (!run.empty() && run.back()==L' ') run.pop_back();
        if (!run.empty()) {
            canvas->fillColorByInt32(foreground);
            canvas->text(x,y+ch/2,winrt::to_string(run).c_str());
        }
        run.clear(); start=end;
    };
    for (int col=0;col<cols;) {
        auto c=cell(row-scroll,col);
        int front=color(screen,c.fg), back=color(screen,c.bg);
        if (c.attrs.reverse) std::swap(front,back);
        int pos=row*cols+col;
        if (pos>=first && pos<last) back=0xff395779;
        int width=std::max(1,int(c.width));
        if (width>1 || front!=foreground || back!=background || (c.attrs.underline!=0)!=underline) flush(col);
        foreground=front; background=back; underline=c.attrs.underline!=0;
        append(run,c); col+=width;
        if (width>1) flush(col);
    }
    flush(cols);
}
void Terminal::draw_self(Canvas* canvas) {
    View::draw_self(canvas);
    if (frame.width<80 || frame.height<100) return;
    fit(canvas);
    for (int r=0;r<rows;++r) drawLine(canvas,r);
    if (active && caret && !scroll) {
        VTermPos pos{}; vterm_state_get_cursorpos(vterm_obtain_state(vt),&pos);
        float x=left+pos.col*cw, y=top+pos.row*ch;
        if (focused) {
            auto hwnd=HWND(getWindow()->id);
            if (auto im=ImmGetContext(hwnd)) {
                CANDIDATEFORM form{0,CFS_CANDIDATEPOS,{LONG(x),LONG(y+ch)}};
                ImmSetCandidateWindow(im,&form); ImmReleaseContext(hwnd,im);
            }
        }
        if (!composition.empty()) {
            canvas->fillColorByInt32(accent); canvas->text(x,y+ch/2,composition.c_str());
            x+=canvas->textBounds(0,0,composition.c_str(),nullptr,nullptr);
        }
        if (focused) box(canvas,x,y+2,2,ch-4,accent);
        else box(canvas,x,y+ch-3,cw,2,0xff627389);
    }
    if (scroll) {
        float track=frame.height-footer-8, thumb=std::max(14.f,track*rows/(rows+history.size()));
        box(canvas,frame.width-6,4+(track-thumb)*(1.f-float(scroll)/history.size()),3,thumb,0xff64809c);
    }
    float y=frame.height-footer;
    box(canvas,0,y,frame.width,footer,0xff1c2838);
    canvas->fontFace("sans"); canvas->fontSize(12);
    canvas->fillColorByInt32(active?accent:0xfff2be78);
    canvas->text(left,y+footer/2,active?"●  CMD":"○  CMD");
    canvas->fillColorByInt32(0xffaebdd0);
    auto msg=status;
    if (msg.empty()) {
        if (scroll) msg=std::format("向上滚动 {} 行",scroll);
        else if (edge!=anchor) msg="Ctrl+C 复制选区";
        else if (frame.width>760) msg="Ctrl+C 中断     Ctrl+V 粘贴     Ctrl+滚轮 缩放     Ctrl+Shift+N 新窗口";
        else msg="Ctrl+C 中断     Ctrl+V 粘贴";
    }
    canvas->text(93,y+footer/2,msg.c_str());
    canvas->textAlign(CANVAS_ALIGN_RIGHT|CANVAS_ALIGN_MIDDLE);
    canvas->text(frame.width-left,y+footer/2,std::format("{} × {}    ·    {} px",cols,rows,font).c_str());
}

namespace {
LRESULT CALLBACK hook(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data) {
    auto& terminal=*reinterpret_cast<Terminal*>(data);
    if (msg==WM_GETMINMAXINFO) { reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={540,280}; return 0; }
    if (msg==WM_DESTROY) {
        terminal.shutdown();
        RemoveWindowSubclass(h,hook,id);
    }
    return DefSubclassProc(h,msg,w,l);
}
}
Ref<Window> createWindow() {
    auto window=gc::make<Window>();
    auto terminal=gc::make<Terminal>();
    window->setRootView(terminal.get()); window->showFps=false;
    window->setTitle("Ink CMD  ·  命令提示符");
    window->setSize(1040,660);
    auto h=HWND(window->id);
    BOOL dark=TRUE;
    DwmSetWindowAttribute(h,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    if (!SetWindowSubclass(h,hook,1,DWORD_PTR(terminal.get()))) throw std::runtime_error("窗口初始化失败");
    window->cbOnEvent=CLOSURE([terminal](Event* e){ terminal->windowEvent(e); });
    return window;
}
}
