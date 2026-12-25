#include "Collector.h"
#include "Core/Focus.h"
#include "View/Button.h"
#include "View/EditText.h"
#include "View/TextView.h"
#include "View/ScrollArea.h"
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <winrt/base.h>
#include <format>

namespace collector {
namespace fs = std::filesystem;
namespace {
constexpr int navy=0xff182c42, muted=0xff63758a, white=0xffffffff, teal=0xff087c69;
constexpr int line=0xffdde5eb, fog=0xfff3f6f9, mint=0xffe1f5ef, red=0xffba3b47;
constexpr int pageSize = 50;
HWND handle(Workspace& w) { return HWND(w.getWindow()->id); }
fs::path choose(HWND parent, bool save, bool csv=false) {
    wchar_t file[32768]{};
    OPENFILENAMEW d{sizeof(d)};
    d.hwndOwner=parent;
    d.lpstrFile=file; d.nMaxFile=DWORD(std::size(file));
    d.lpstrDefExt=csv ? L"csv" : L"json";
    d.lpstrFilter=csv ? L"CSV (*.csv)\0*.csv\0" : L"JSON (*.json)\0*.json\0";
    d.Flags=OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    return (save ? GetSaveFileNameW(&d) : GetOpenFileNameW(&d)) ? fs::path(file) : fs::path{};
}
LRESULT CALLBACK hook(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    auto& app=*reinterpret_cast<Workspace*>(data);
    if (msg==WM_GETMINMAXINFO) { reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={1060,700}; return 0; }
    if (msg==WM_LBUTTONDOWN && GetFocus()!=h) SetFocus(h);
    if (msg==WM_KEYDOWN && w==VK_RETURN) {
        auto* input=dynamic_cast<EditText*>(insFocus()->getFocusNode());
        if (input && input->gocKey=="address" && !input->text_editing) {
            insFocus()->blur(); app.command("go"); return 0;
        }
    }
    if (msg==WM_CLOSE && !app.confirmClose()) return 0;
    if (msg==WM_DESTROY) { app.cleanup(); RemoveWindowSubclass(h,hook,id); }
    return DefSubclassProc(h,msg,w,l);
}
}

Workspace::Workspace() { initInnerReact(); }
void Workspace::init(Window* window) {
    browser.init(HWND(window->id),{
        [this]{ ready=true; go(exampleUrl,"detect"); },
        [this](auto& url){ return starting(url); },
        [this](auto& url){ loaded(url); },
        [this](auto& json){ if (!picking.empty()) { auto mode=picking; picking.clear(); result(mode,json); } },
        [this](auto& reason){ finish(reason,true); }
    });
}
void Workspace::cleanup() {
    ++epoch;
    if (timer) timer->cancel();
    browser.close();
}
void Workspace::status(std::string text,bool error) {
    message=std::move(text); failed=error; invalidReact();
}
void Workspace::resetData() { rows.clear(); offset=pages=0; }
void Workspace::edit() {
    dirty=true; resetData(); ++epoch; pending=false;
    status("规则已修改，点击「预览」查看结果");
}
void Workspace::finish(std::string text,bool error) {
    ++epoch;
    if (timer) timer->cancel();
    loading=running=pending=false;
    afterLoad.clear(); expected.clear(); picking.clear();
    status(std::move(text),error);
}
void Workspace::schedule(int ms,std::function<void()> action) {
    if (timer) timer->cancel();
    timer=mkTimerTimeout(CLOSURE([self=pinRef(this), version=epoch, action=std::move(action)]{
        if (self->epoch==version) action();
    }),ms);
}
void Workspace::go(const std::string& url,const std::string& then) {
    if (origin(url).empty()) { finish("请输入完整的 HTTP 或 HTTPS 网址",true); return; }
    ++epoch; expected=url; afterLoad=then; loading=true;
    schedule(30000,[this]{ browser.stop(); finish("加载超时，已停止",true); });
    status(running ? std::format("正在加载第 {} 页…",pages+1) : "正在加载网页…");
    browser.navigate(url);
}
bool Workspace::starting(const std::string& url) {
    if (running && (expected.empty() || origin(url)!=origin(task.url))) {
        finish("遇到意外跳转，采集已停止",true); return false;
    }
    if (expected.empty() && pages==0) {
        resetData();
        afterLoad = !task.fields.empty() && origin(url)==origin(task.url) ? "read" : "";
    }
    ++epoch; picking.clear(); pending=false; loading=true;
    schedule(30000,[this]{ browser.stop(); finish("加载超时，已停止",true); });
    status(running ? std::format("正在加载第 {} 页…",pages+1) : "正在加载网页…");
    return true;
}
void Workspace::loaded(const std::string& url) {
    if (!loading) return;
    if (timer) timer->cancel();
    loading=false;
    if (origin(url).empty() || (running && origin(url)!=origin(task.url))) { finish("无法采集此页面",true); return; }
    current=address=url;
    expected.clear();
    auto mode=std::exchange(afterLoad,{});
    if (mode.empty()) { status(pages ? "网页已切换，保留上次采集的结果" : "网页已就绪，可识别列表或点选字段"); return; }
    if (running && !visited.insert(url).second) { finish("已到达重复页面，停止翻页"); return; }
    pending=true;
    status("等待页面内容就绪…");
    schedule(origin(url)==exampleUrl ? 80 : 1000,[this,mode]{ request(mode); });
}
void Workspace::request(std::string mode) {
    if (mode=="read") {
        if (auto e=task.error(); !e.empty()) { finish(e,true); return; }
    }
    if (mode=="pick" || mode=="next") {
        picking=mode;
        status(mode=="pick" ? "在网页中点击一个字段，系统将匹配同类行" : "在网页中点击下一页链接");
    } else {
        pending=true;
        status(mode=="detect" ? "正在识别列表…" : "正在读取网页…");
    }
    auto version=++epoch;
    if (pending) schedule(15000,[this]{ finish("读取超时，请检查网页或调整规则",true); });
    browser.run(task.json(mode),[this,mode,version](std::string json){
        if (version!=epoch) return;
        if (mode=="pick" || mode=="next") {
            if (json!="{}") finish("无法开启点选，请重新加载网页",true);
        } else result(mode,json);
    });
}
void Workspace::result(const std::string& mode,const std::string& json) {
    pending=false;
    try {
        if (mode=="read") { consume(parsePage(json,task.fields.size())); return; }
        task.apply(mode,json);
        if (mode=="detect" || (mode=="pick" && task.fields.size()==1)) task.url=current;
        resetData();
        if (mode=="detect") task.limit=current==exampleUrl ? 2 : 1;
        dirty = mode!="detect" || current!=exampleUrl;
        if (mode=="next") { task.limit=std::max(2,task.limit); status("翻页链接已设置"); return; }
        request("read");
    } catch (const std::runtime_error& e) { finish(e.what(),true); }
      catch (...) { finish("未能读取网页结果，请检查规则后重试",true); }
}
void Workspace::consume(Page page) {
    if (page.rows.empty()) { finish("没有匹配的数据，请检查选择器或等待网页加载后重试",true); return; }
    if (!running) {
        rows=std::move(page.rows); offset=pages=0;
        finish(std::format("预览匹配 {} 行 · {} 个字段",rows.size(),task.fields.size())); return;
    }
    ++pages;
    rows.insert(rows.end(),std::make_move_iterator(page.rows.begin()),std::make_move_iterator(page.rows.end()));
    if (pages>=task.limit || page.next.empty()) {
        finish(std::format("采集完成 · {} 页 / {} 行",pages,rows.size())); return;
    }
    if (current==exampleUrl && page.next=="https://example.invalid/2") page.next="ink:demo/2";
    if (origin(page.next)!=origin(task.url)) { finish("已保留结果，下一页不属于当前站点",true); return; }
    if (visited.contains(page.next)) { finish("下一页已采集，停止翻页"); return; }
    status(std::format("已采集 {} 页 / {} 行，准备翻页…",pages,rows.size()));
    schedule(1200,[this,url=page.next]{ go(url,"read"); });
}

bool Workspace::save(bool as) {
    try {
        auto data=task.json();
        Task::parse(data);
        auto file=as || taskFile.empty() ? choose(handle(*this),true) : taskFile;
        if (file.empty()) return false;
        writeFile(file,data); taskFile=file; dirty=false; status("已保存任务 · " + winrt::to_string(file.wstring()));
        return true;
    } catch (...) { status("任务保存失败，请检查规则长度和目录权限",true); return false; }
}
bool Workspace::confirmClose() {
    if (!dirty) return true;
    int choice=MessageBoxW(handle(*this),L"保存采集规则的修改？数据需另行导出。",L"Ink 采集器",MB_YESNOCANCEL|MB_ICONQUESTION);
    return choice==IDNO || (choice==IDYES && save(false));
}

void Workspace::command(const std::string& id) {
    if (id=="stop") {
        if (!picking.empty()) browser.run(task.json("cancel"),[](auto){});
        if (loading) browser.stop();
        finish("已停止，已读取的数据仍可导出"); return;
    }
    if (!ready || running || loading || pending || !picking.empty()) return;
    if (id=="save" || id=="as") { save(id=="as"); return; }
    if (id=="demo" || id=="go" || id=="open") {
        Task next;
        fs::path file;
        if (id=="go") {
            next.url=address;
            if (origin(next.url).empty()) { status("请输入完整的 HTTP 或 HTTPS 网址",true); return; }
            if (next.url==task.url) { go(next.url,task.fields.empty()?"":"read"); return; }
        }
        if (!confirmClose()) return;
        if (id=="open") {
            file=choose(handle(*this),false);
            if (file.empty()) return;
            try { next=loadTask(file); } catch (...) { status("打开失败，请选择有效的采集任务 JSON",true); return; }
        }
        task=std::move(next); taskFile=file; address=task.url; dirty=false; resetData();
        go(task.url,id=="demo" ? "detect" : task.fields.empty()?"":"read"); return;
    }
    if (id=="csv" || id=="json") {
        if (rows.empty()) return;
        auto file=choose(handle(*this),true,id=="csv");
        if (file.empty()) return;
        try {
            writeFile(file,id=="csv" ? csv(task,rows) : jsonRows(task,rows));
            status(std::format("已导出 {} 行 · {}",rows.size(),winrt::to_string(file.wstring())));
        } catch (...) { status("导出失败，请检查文件权限",true); }
        return;
    }
    if (id=="prev" || id=="more") {
        auto last=std::max(0,int(rows.size())-1)/pageSize*pageSize;
        offset=std::clamp(offset+(id=="prev" ? -pageSize : pageSize),0,last); invalidReact(); return;
    }
    if (id=="start") {
        if (auto e=task.error(); !e.empty()) { status(e,true); return; }
        resetData(); visited.clear(); running=true; go(task.url,"read"); return;
    }
    if (current.empty()) return;
    if (id=="detect" || id=="pick" || id=="next" || id=="read") {
        if (id=="read") resetData();
        request(id); return;
    }
    if (id=="clear") { task.row.clear(); task.fields.clear(); task.next.clear(); task.limit=1; task.url=current; }
    else if (id=="add" && task.fields.size()<12) task.fields.push_back({std::format("字段 {}",task.fields.size()+1),":scope"});
    else if (id=="plus") task.limit=std::min(30,task.limit+1);
    else if (id=="minus") task.limit=std::max(1,task.limit-1);
    else if (id.starts_with("del:") || id.starts_with("attr:")) {
        auto i=std::stoul(id.substr(id.find(':')+1));
        if (i>=task.fields.size()) return;
        if (id.starts_with("del:")) task.fields.erase(task.fields.begin()+i);
        else { auto& a=task.fields[i].attr; a=a=="text"?"href":a=="href"?"src":"text"; }
    } else return;
    edit();
}

namespace {
void label(LayoutLinear& o,const std::string& key,const std::string& text,int size=14,int color=navy,
           int height=0,bool grow=false) {
    RN(TextView,key) {
        if (grow) { RN(LayoutLinearCell) { o.grow=1; } REND; }
        o.setText(text); o.setFontSize(float(size)); o.color=color;
        if (height) o.height=float(height);
        o.setMaxLine(1); o.overflowEllipsis=true; o.needClip=true;
    } REND;
}
}

void Workspace::button(LayoutLinear& o,std::string id,std::string text,int width,bool enabled,int style) {
    RN(Button,id) {
        o.width=float(width); o.height=32; o.margin.left=6; o.radius.setAll(6);
        o.padding.setAxis(0,4); o.fontSize=13; o.label=std::move(text);
        o.hitTestType="nochildren"; o.cursor=enabled?"pointer":"normal";
        o.normalBg=style==2 ? 0xff2d435a : !enabled ? fog : style==1 ? teal : style==3 ? 0xffffe9ec : mint;
        o.hoverBg=!enabled ? o.normalBg : style==2 ? 0xff415972 : style==1 ? 0xff086556 : style==3 ? 0xffffd8df : 0xffc8efe5;
        o.labelColor=!enabled ? 0xff9caab7 : style==1 || style==2 ? white : style==3 ? red : teal;
        o.onClick=CLOSURE([self=pinRef(this),id,enabled](MouseEvent* e){ if (enabled && e->button==0) self->command(id); });
    } REND;
}

void Workspace::input(LayoutLinear& o,std::string id,const std::string& value,const std::string& hint) {
    bool lock = running || loading || pending || !picking.empty();
    if (lock) {
        label(o,id+"-locked",value.empty()?hint:value,13,muted,32,o.direction=="row"); return;
    }
    bool stretch=o.direction=="row";
    RN(EditText,id) {
        if (stretch) { RN(LayoutLinearCell) { o.grow=1; } REND; }
        o.height=32; o.padding.setAxis(0,9); o.radius.setAll(5); o.border.setAll(1,0xffd4dee6);
        o.backgroundColor=white; o.font_size=13; o.color=navy;
        o.placeholder=hint; o.setValue(value);
        o.onValueChanged=CLOSURE([self=pinRef(this),id](EditText* e){
            if (self->running || self->loading || self->pending || !self->picking.empty()) return;
            if (id=="address") { self->address=e->value; return; }
            auto& t=self->task;
            if (id=="row") t.row=e->value;
            else if (id=="link") t.next=e->value;
            else {
                auto i=std::stoul(id.substr(id.find(':')+1));
                if (i>=t.fields.size()) return;
                (id.starts_with("name:") ? t.fields[i].name : t.fields[i].css)=e->value;
            }
            self->edit();
        });
    } REND;
}

void Workspace::rules(LayoutLinear& o) {
    bool edit=ready && !loading && !pending && !running && picking.empty();
    RN(ScrollArea,"rules") {
        o.width=354; o.column().aiStretch(); o.padding.setAxis(12,18); o.backgroundColor=white;
        o.useMaxWidthConstraint=true;
        RN(LayoutLinear,"rules-head") {
            o.height=42;
            label(o,"title","采集规则",18,navy,0,true);
            button(o,"clear","清空规则",78,edit);
        } REND;
        label(o,"start-url","起始页   " + task.url,12,muted,26);
        label(o,"row-title","01    列表行  ·  CSS 选择器",14,navy,34);
        input(o,"row",task.row,"例如 .product-list > article");
        RN(LayoutLinear,"fields-head") {
            o.height=54;
            label(o,"title",std::format("02    提取字段   {}",task.fields.size()),14,navy,0,true);
            button(o,"add","+ 手动添加",90,edit && task.fields.size()<12);
        } REND;
        if (task.fields.empty()) label(o,"tip","点击「识别列表」或在网页中点选字段。",13,muted,38);
        for (int i=0;i<int(task.fields.size());++i) {
            const auto& f=task.fields[i];
            auto key=std::to_string(i);
            RN(LayoutLinear,"field:"+key) {
                o.column().aiStretch(); o.padding.setAll(9); o.margin.bottom=8;
                o.backgroundColor=fog; o.radius.setAll(7);
                RN(LayoutLinear,"line") {
                    o.margin.bottom=6;
                    input(o,"name:"+key,f.name,"字段名");
                    button(o,"attr:"+key,f.attr=="text"?"文本":f.attr=="href"?"链接":"图片",56,edit);
                    button(o,"del:"+key,"删除",48,edit,3);
                } REND;
                input(o,"css:"+key,f.css,"行内选择器，整行用 :scope");
            } REND;
        }
        RN(LayoutLinear,"pagination") {
            o.height=44;
            label(o,"title","03    翻页设置",14,navy,0,true);
            button(o,"next","点选下一页",96,edit);
        } REND;
        input(o,"link",task.next,"下一页链接的 CSS 选择器（可选）");
        RN(LayoutLinear,"limit") {
            o.height=50;
            label(o,"count","最多采集页数",13,muted,0,true);
            button(o,"minus","−",34,edit && task.limit>1);
            label(o,"number",std::format("    {}  ",task.limit));
            button(o,"plus","+",34,edit && task.limit<30);
        } REND;
        label(o,"hint","仅跟随同源链接，找不到下一页时结束。",12,muted,25);
    } REND;
}

void Workspace::table(LayoutLinear& o) {
    bool idle=!loading && !pending && !running && picking.empty();
    int n=int(rows.size());
    RN(LayoutLinear,"table") {
        o.height=244; o.column().aiStretch(); o.backgroundColor=white;
        o.padding.setAxis(0,14); o.margin.top=2;
        RN(LayoutLinear,"toolbar") {
            o.height=50;
            auto title=pages ? std::format("采集结果   {} 行  /  {} 页",n,pages) : std::format("数据预览   {} 行",n);
            label(o,"count",title,16,navy,0,true);
            if (n>pageSize) {
                label(o,"range",std::format("{}–{}",offset+1,std::min(n,offset+pageSize)),12,muted);
                button(o,"prev","上一组",58,idle && offset>0);
                button(o,"more","下一组",58,idle && offset+pageSize<n);
            }
            button(o,"csv","导出 CSV",86,idle && n>0);
            button(o,"json","导出 JSON",92,idle && n>0);
        } REND;
        RN(ScrollArea,"grid") {
            RN(LayoutLinearCell) { o.grow=1; } REND;
            o.column().ais(); o.scrollDirection="both";
            const int count=int(task.fields.size());
            float col=count ? std::max(174.f,(frame.width-458)/count) : 0;
            if (!n) label(o,"empty","识别列表后可在这里检查数据，开始采集将从起始页重新读取。",13,muted,40);
            if (n) for (int i=offset-1;i<std::min(offset+pageSize,n);++i) {
                bool header=i<offset;
                RN(LayoutLinear,"record:"+std::to_string(i)) {
                    o.height=32; o.backgroundColor=header ? 0xffe7f1f1 : i%2 ? fog : white;
                    for (int j=-1;j<count;++j) {
                        RN(TextView,"cell:"+std::to_string(j)) {
                            o.width=j<0 ? 52 : col; o.padding.setAxis(0,10);
                            o.color=header ? teal : j<0 ? muted : navy; o.fontSize=13;
                            o.setText(j<0 ? (header?"#":std::to_string(i+1)) : header ? task.fields[j].name : rows[i][j]);
                            o.needClip=true; o.setMaxLine(1); o.overflowEllipsis=true;
                        } REND;
                    }
                } REND;
            }
        } REND;
    } REND;
}

void Workspace::react() {
    startInnerReact();
    auto& o=*this;
    o.column().aiStretch(); o.backgroundColor=line;
    bool busy=running || loading || pending || !picking.empty();
    bool idle=ready && !busy, page=idle && !current.empty();
    RN(LayoutLinear,"top") {
        o.height=58; o.padding.setAxis(0,18); o.backgroundColor=navy;
        label(o,"brand","Ink 采集器     ",20,white);
        button(o,"demo","示例",56,idle,2);
        button(o,"open","打开任务",80,idle,2);
        button(o,"save","保存任务",80,idle,2);
        button(o,"as","另存为",66,idle,2);
        auto name=taskFile.empty() ? (task.url==exampleUrl ? "书店示例" : "未命名任务") : winrt::to_string(taskFile.filename().wstring());
        label(o,"filename","     "+name+(dirty ? "  • 未保存" : ""),13,0xffcbd9e6,0,true);
        button(o,"read","预览",68,page && !task.fields.empty(),2);
        button(o,"start","开始采集",98,idle && !task.fields.empty(),1);
        button(o,"stop",picking.empty()?"停止":"取消点选",84,busy,busy?3:2);
    } REND;
    RN(LayoutLinear,"body") {
        RN(LayoutLinearCell) { o.grow=1; } REND;
        o.aiStretch();
        RN(LayoutLinear,"main") {
            RN(LayoutLinearCell) { o.grow=1; } REND;
            o.column().aiStretch(); o.margin.right=2;
            RN(LayoutLinear,"nav") {
                o.height=56; o.padding.setAxis(0,14); o.backgroundColor=white;
                input(o,"address",address,"输入 https:// 开头的网址");
                button(o,"go","访问",60,idle,1);
                button(o,"detect","识别列表",84,page);
                button(o,"pick","点选字段",84,page);
            } REND;
            RN(LayoutLinear,"viewport") {
                RN(LayoutLinearCell) { o.grow=1; } REND;
                viewport=pinRef(&o); o.jcc(); o.backgroundColor=fog;
                label(o,"placeholder",ready?"等待网页加载…":message,15,muted);
            } REND;
            table(o);
        } REND;
        rules(o);
    } REND;
    RN(LayoutLinear,"status") {
        o.height=34; o.padding.setAxis(0,16); o.backgroundColor=0xffe7eef3;
        label(o,"message",message,13,failed?red:teal,0,true);
        label(o,"notice","仅采集获授权的公开内容",12,muted);
    } REND;
    endInnerReact(); invalidLayout();
}
void Workspace::draw(Canvas* canvas) {
    LayoutLinear::draw(canvas);
    if (viewport) {
        auto r=viewport->get_abs_rect();
        browser.bounds(int(r.x),int(r.y),int(r.w),int(r.h));
    }
}
Ref<Window> createWindow() {
    auto win=gc::make<Window>();
    auto app=gc::make<Workspace>();
    win->setRootView(app.get()); win->showFps=false;
    win->setTitle("Ink 采集器  ·  网页数据工作台");
    auto h=HWND(win->id);
    SetWindowLongPtrW(h,GWL_STYLE,GetWindowLongPtrW(h,GWL_STYLE)|WS_CLIPCHILDREN);
    RECT work{}; SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    win->setSize(float(std::min(1340L,work.right-work.left)),float(std::min(880L,work.bottom-work.top)));
    if (!SetWindowSubclass(h,hook,1,DWORD_PTR(app.get()))) throw std::runtime_error("窗口初始化失败");
    app->react(); app->init(win.get());
    return win;
}
}
