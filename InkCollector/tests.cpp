#include "Collector.h"
#include "Core/App.h"
#include "View/EditText.h"
#include <windows.h>
#include <winrt/base.h>
#include <iostream>

using namespace collector;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while(0)

static void taskTests() {
    CHECK(origin("https://shop.example/items") == origin("https://shop.example/next"));
    CHECK(!origin("https://shop.example/items").empty());
    CHECK(origin("https://shop.example/items") != origin("https://shop.example:8443/next"));
    CHECK(origin("file:///c:/temp/data.html").empty());
    CHECK(origin("javascript:alert(1)").empty());
    Task t{"https://shop.example/items","li","a.next",{{"标题","h3"},{"地址","a","href"}},3};
    CHECK(t.error().empty());
    CHECK(Task::parse(t.json())==t);
    auto path=std::filesystem::temp_directory_path() / (L"采集器测试-"+std::to_wstring(GetCurrentProcessId())+L".json");
    writeFile(path,t.json());
    CHECK(loadTask(path)==t);
    std::filesystem::remove(path);
    Table rows{{"一本,书\"","=SUM(1)"}};
    CHECK(csv(t,rows)=="\xef\xbb\xbf\"标题\",\"地址\"\r\n\"一本,书\"\"\",\"'=SUM(1)\"\r\n");
    CHECK(jsonRows(t,rows).find("=SUM(1)")!=std::string::npos);
    t.fields[1].name=t.fields[0].name;
    CHECK(!t.error().empty());
    bool rejected=false;
    try { Task::parse("{}"); } catch (...) { rejected=true; }
    CHECK(rejected);
}

static View* find(Node* n,const std::string& key) {
    if (n->gocKey==key) return dynamic_cast<View*>(n);
    for (int i=0;i<n->getChildrenCount();++i) if (auto* v=find(n->getChild(i),key)) return v;
    return nullptr;
}

static void integration(Window* window,const std::string& site) {
    auto* app=dynamic_cast<Workspace*>(window->rootView.get());
    CHECK(app);
    auto frame=[&] {
        App_use()->processDirtyReacts();
        window->layout(); window->draw();
    };
    auto wait=[&](auto ready) {
        auto deadline=GetTickCount64()+14000;
        while (!ready()) {
            if (GetTickCount64()>deadline) throw std::runtime_error("Timeout: "+app->message);
            MSG msg;
            while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
                TranslateMessage(&msg); DispatchMessageW(&msg);
            }
            App_use()->processMessageList();
            App_use()->processDirtyReacts();
            MsgWaitForMultipleObjects(0,nullptr,FALSE,10,QS_ALLINPUT);
        }
        frame();
    };
    auto click=[&](const std::string& id) {
        auto* view=find(app,id);
        if (!view) throw std::runtime_error("Missing: "+id);
        auto r=view->get_abs_rect();
        int x=int(r.centerX()), y=int(r.centerY());
        if (app->hitTest(float(x),float(y))!=view) throw std::runtime_error(id+" "+r.toString());
        auto h=HWND(window->id);
        SendMessageW(h,WM_MOUSEMOVE,0,MAKELPARAM(x,y));
        SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
        SendMessageW(h,WM_LBUTTONUP,0,MAKELPARAM(x,y));
        frame();
    };
    frame();
    CHECK(find(app,"viewport")->frame.width>600);
    wait([&]{return app->ready && !app->loading && !app->pending;});
    if (app->rows.size()!=6) throw std::runtime_error("Demo: "+app->message);
    CHECK(app->task.fields.size()==3 && app->rows[0][0]=="在山海之间");
    CHECK(!app->task.next.empty() && app->task.limit==2);
    app->browser.eval(L"document.querySelector('footer a').click()",[](auto){});
    wait([&]{return app->current=="ink:demo/2" && !app->pending && !app->loading;});
    CHECK(app->rows.size()==6 && app->rows[0][0]=="海岛日历");
    click("start");
    CHECK(app->running);
    wait([&]{return !app->running;});
    CHECK(app->pages==2 && app->rows.size()==12 && app->rows.back()[0]=="木与石");
    click("start");
    wait([&]{return app->pages==1;});
    click("stop");
    CHECK(!app->running && app->rows.size()==6);
    click("clear");
    CHECK(app->task.fields.empty() && app->rows.empty());
    click("pick");
    CHECK(app->picking=="pick");
    app->browser.eval(L"document.querySelector('h3').click()",[](auto){});
    wait([&]{return app->picking.empty() && !app->pending;});
    CHECK(app->task.fields.size()==1 && app->rows.size()==6 && app->rows.back()[0]=="风的练习");
    click("pick");
    app->browser.eval(L"document.querySelector('b').click()",[](auto){});
    wait([&]{return app->picking.empty() && !app->pending;});
    CHECK(app->task.fields.size()==2 && app->rows[0][1]=="¥ 48.00");
    click("next");
    app->browser.eval(L"document.querySelector('footer a').click()",[](auto){});
    wait([&]{return app->picking.empty();});
    CHECK(!app->task.next.empty() && app->task.limit==2);
    auto* field=dynamic_cast<EditText*>(find(app,"css:0"));
    CHECK(field);
    field->set_value("[",true); frame(); click("read");
    wait([&]{return !app->pending;});
    CHECK(app->rows.empty() && app->message.find("CSS")!=std::string::npos);
    click("detect");
    wait([&]{return !app->pending;});
    CHECK(app->rows.size()==6);
    if (!site.empty()) {
        auto* address=dynamic_cast<EditText*>(find(app,"address"));
        CHECK(address);
        address->set_value(site,true); click("go");
        wait([&]{return !app->loading;});
        CHECK(app->current==site);
        click("detect");
        wait([&]{return !app->pending;});
        CHECK(app->rows.size()==2 && app->task.fields.size()==3);
        CHECK(app->task.fields[0].name=="名称" && app->rows[0][2]==site+"item/1");
        app->command("plus"); app->command("plus"); frame();
        click("start");
        wait([&]{return !app->running;});
        CHECK(app->pages==2 && app->rows.size()==4 && app->rows[3][0]=="商品 4");
        CHECK(app->message.find("不属于当前站点")!=std::string::npos);
    }
}

int main(int argc,char** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    try {
        taskTests();
        auto win=collector::createWindow();
        integration(win.get(),argc==2?argv[1]:"");
        DestroyWindow(HWND(win->id));
        return 0;
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; }
      catch (const winrt::hresult_error& e) { std::cerr<<winrt::to_string(e.message())<<'\n'; }
    return 1;
}
