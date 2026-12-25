#include "Terminal.h"
#include "Core/App.h"
#include "Core/KeyEvent.h"
#include <iostream>

namespace {
void exercise(Window* window) {
    auto& term=dynamic_cast<cmd::Terminal&>(*window->rootView.get());
    auto hwnd=HWND(window->id);
    window->layout(); window->draw();
    auto wait=[&](auto ready,const char* label) {
        auto deadline=GetTickCount64()+4500;
        while (!ready()) {
            if (GetTickCount64()>deadline) {
                std::cerr<<label<<": "<<term.status<<"\n"<<term.text()<<std::endl;
                throw std::runtime_error("Terminal timeout");
            }
            MSG msg;
            while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
                TranslateMessage(&msg); DispatchMessageW(&msg);
            }
            App_use()->processMessageList();
            MsgWaitForMultipleObjects(0,nullptr,FALSE,10,QS_ALLINPUT);
        }
    };
    auto expect=[&](const char* text) {
        wait([&]{
            auto visible=term.text();
            // CMD leaves a blank line before the next prompt on some builds.
            for (auto i=visible.find("\r\n\r\n");i!=visible.npos;i=visible.find("\r\n\r\n",i))
                visible.erase(i,2);
            return visible.find(text)!=std::string::npos;
        },text);
    };
    auto type=[&](std::wstring_view s) {
        for (wchar_t c:s) SendMessageW(hwnd,WM_CHAR,c,1);
    };
    auto key=[&](int vk) { SendMessageW(hwnd,WM_KEYDOWN,vk,1); };
    auto line=[&](std::wstring_view s) { type(s); key(VK_RETURN); };
    expect("INK>");
    line(L"set INK_VALUE=中文");
    line(L"echo result:%INK_VALUE%");
    expect("\r\nresult:中文\r\nINK>");
    key(VK_UP);
    expect("result:中文\r\nINK>echo result:%INK_VALUE%");
    key(VK_ESCAPE);
    wait([&]{return term.text().ends_with("INK>");},"Clear command");
    type(L"echo acx"); key(VK_BACK); key(VK_LEFT); type(L"b"); key(VK_RETURN);
    expect("\r\nabc\r\nINK>");
    line(L"set /p INK_INPUT=Waiting:");
    expect("\r\nWaiting:");
    auto interrupt=gc::make<KeyEvent>();
    interrupt->setIsKeyDown(true); interrupt->ctrl=true; interrupt->char_code='C';
    window->emit(interrupt.get());
    wait([&]{return term.text().ends_with("INK>");},"Ctrl+C");
    int oldCols=term.cols,oldRows=term.rows;
    window->setSize(810,460); window->layout(); window->draw();
    if (term.cols>=oldCols || term.rows>=oldRows) throw std::runtime_error("Resize");
    line(L"for /L %i in (1,1,60) do @echo row-%i");
    expect("row-60\r\nINK>");
    auto page=gc::make<KeyEvent>();
    page->setIsKeyDown(true); page->shift=true; page->char_code=VK_PRIOR;
    window->emit(page.get());
    if (term.text().find("row-60")!=std::string::npos || term.text().find("row-")==std::string::npos)
        throw std::runtime_error("Scrollback");
    line(L"echo final-line&exit 23");
    wait([&]{return !term.active;},"Exit");
    if (term.status.find("23")==std::string::npos || !term.text().ends_with("final-line"))
        throw std::runtime_error(term.status+"\n"+term.text());
    key(VK_RETURN);
    expect("INK>");
    line(L"if not defined INK_VALUE echo fresh-session");
    expect("\r\nfresh-session\r\nINK>");
    window->draw();
}
}

int main() {
    SetEnvironmentVariableW(L"PROMPT",L"INK$G");
    SetEnvironmentVariableW(L"INK_VALUE",nullptr);
    auto window=cmd::createWindow();
    try { exercise(window.get()); }
    catch (const std::exception& e) {
        std::cerr<<e.what()<<std::endl;
        window->close(); return 1;
    }
    window->close();
    return 0;
}
