#include "Hub.h"
#include "Core/App.h"
#include "Dialog/Toast.h"
#include "View/Switch.h"
#include "View/ImageView.h"
#include "View/TextView.h"
#include <iostream>
#include <fstream>
#include <shlobj.h>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

static Button* findButton(Node* parent, const std::string& name) {
    auto view = dynamic_cast<ViewBase*>(parent);
    if (view && !view->visible) return nullptr;
    if (auto b = dynamic_cast<Button*>(parent); b && b->name == name) return b;
    for (int i = 0; i < parent->getChildrenCount(); ++i)
        if (auto result = findButton(parent->getChild(i),name)) return result;
    return nullptr;
}

static ScrollArea* findOverflowScroll(Node* parent) {
    if (auto area = dynamic_cast<ScrollArea*>(parent);
        area && area->frame.width > 300 && area->contentCtx.height > area->frame.height) return area;
    for (int i=0;i<parent->getChildrenCount();++i)
        if (auto result = findOverflowScroll(parent->getChild(i))) return result;
    return nullptr;
}

static tools::TreePanel* findTree(Node* parent,std::string_view prefix) {
    if (auto tree=dynamic_cast<tools::TreePanel*>(parent); tree && tree->rootLabel().starts_with(prefix)) return tree;
    for (int i=0;i<parent->getChildrenCount();++i)
        if (auto result=findTree(parent->getChild(i),prefix)) return result;
    return nullptr;
}

static void check() {
    auto win = gc::make<Window>();
    auto hub = gc::make<tools::Hub>();
    win->devicePixelRatio = 1;
    win->showFps = false;
    win->setRootView(hub.get());
    win->cbOnEvent = CLOSURE([hub](Event* e) { hub->key(e); });
    win->setSize(960,680);
    CHECK(hub->setup(L":memory:"));
    win->setBorderless(true);
    CHECK((GetWindowLongPtrW(HWND(win->id), GWL_STYLE) & WS_CAPTION) == 0);
    auto hwnd = HWND(win->id);
    // Inspect the actual resource without loading or changing user credentials.
    auto dialog=CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(200),hwnd,
        [](HWND,UINT,WPARAM,LPARAM)->INT_PTR {return FALSE;},0);
    CHECK(dialog && (GetWindowLongPtrW(GetDlgItem(dialog,201),GWL_STYLE)&ES_PASSWORD));
    wchar_t caption[32]{};
    CHECK(GetDlgItemTextW(dialog,IDOK,caption,std::size(caption)) && std::wstring_view(caption)==L"保存并查询");
    CHECK(GetDlgItem(dialog,202) && GetDlgItem(dialog,IDCANCEL));
    DestroyWindow(dialog);
    auto render = [&] { win->layout(); win->draw(); };
    render();
    auto logo = hub->findNodeByClass<ImageView>();
    CHECK(logo && logo->_img && logo->_img->width() == 48 && logo->frame.width == 22);
    CHECK(findButton(hub.get(),"关闭") && findButton(hub.get(),"最大化"));
    auto click = [&](ViewBase* view) {
        CHECK(view);
        auto rect = view->get_abs_rect();
        CHECK(rect.w > 0 && rect.h > 0);
        CHECK(hub->hitTest(rect.centerX(),rect.centerY()) == view);
        auto pos = MAKELPARAM(int(rect.centerX()),int(rect.centerY()));
        SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,pos);
        SendMessageW(hwnd,WM_LBUTTONUP,0,pos);
        render();
    };
    auto press = [&](const std::string& name) {
        std::cout << name << std::endl;
        click(findButton(hub.get(),name));
    };
    auto field = hub->findNodeByClass<EditText>();
    click(field);
    for (auto c : std::wstring(L"中文待办")) SendMessageW(hwnd,WM_IME_CHAR,c,1);
    dispatchImeComposition("拼yin", 4, 0, win->id);
    SendMessageW(hwnd,WM_KEYDOWN,VK_BACK,1);
    SendMessageW(hwnd,WM_KEYDOWN,VK_RETURN,1);
    CHECK(field->text_editing && field->text_editing->total_rune_length() == 4);
    SendMessageW(hwnd,WM_IME_ENDCOMPOSITION,0,0);
    CHECK(field->value == "中文待办");
    press("添加");
    CHECK(field->value.empty());
    press("编辑");
    CHECK(field->value == "中文待办");
    SendMessageW(hwnd,WM_IME_CHAR,L'一',1);
    press("保存");
    press("中文待办一");
    press("进行中");
    CHECK(!findButton(hub.get(),"中文待办一"));
    press("已完成");
    CHECK(findButton(hub.get(),"中文待办一"));
    win->setSize(804,560);
    render();
    for (auto name : {"桌面便签","OCR 截图","屏幕取色","剪贴板历史"}) press(name);
    CHECK(hub->findNodeByClass<Switch>());
    click(field);
    for (auto c : std::wstring(L"搜索中文")) SendMessageW(hwnd,WM_IME_CHAR,c,1);
    CHECK(insFocus()->isFocus(field) && field->value == "搜索中文");
    press("快捷启动");
    press("二维码工具");
    click(field);
    for (char ch : std::string("Ink QR")) SendMessageW(hwnd,WM_CHAR,ch,1);
    press("生成");
    CHECK(findButton(hub.get(),"保存 PNG") && findButton(hub.get(),"复制图片"));
    press("屏幕录制");
    CHECK(findButton(hub.get(),"选择录制区域"));
    press("实时区域预览");
    CHECK(findButton(hub.get(),"选择预览区域"));
    press("选择预览区域");
    auto overlay=FindWindowW(L"inkWindow",L"截屏");
    CHECK(overlay);
    SendMessageW(overlay,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(50,180));
    SendMessageW(overlay,WM_LBUTTONUP,0,MAKELPARAM(249,279));
    SendMessageW(overlay,WM_KEYDOWN,VK_RETURN,1);
    auto preview=FindWindowW(L"inkWindow",L"实时区域预览 · 200 × 100");
    CHECK(preview && tools::topmost(preview));
    auto previewWin=App_use()->findWindowById(int64_t(preview));
    CHECK(previewWin);
    previewWin->setSize(310,260);
    insTimerMgr()->tick(100);
    insTimerMgr()->fire();
    previewWin->layoutAndDraw();
    previewWin->close();
    CHECK(IsWindowVisible(hwnd));
    render();
    press("显示器信息");
    CHECK(hub->findNodeByClass<tools::TreePanel>());
    auto dropPath=[&](const std::filesystem::path& path) {
        auto mem=GlobalAlloc(GHND,sizeof(DROPFILES)+(path.native().size()+2)*sizeof(wchar_t));
        auto data=static_cast<DROPFILES*>(GlobalLock(mem));
        CHECK(data);
        data->pFiles=sizeof(DROPFILES); data->fWide=TRUE;
        memcpy(data+1,path.c_str(),path.native().size()*sizeof(wchar_t));
        GlobalUnlock(mem);
        SendMessageW(hwnd,WM_DROPFILES,WPARAM(mem),0);
        render();
    };
    auto root=std::filesystem::temp_directory_path()/std::format(L"ScreenToolUI-{}-{}",GetCurrentProcessId(),GetTickCount64());
    CHECK(std::filesystem::create_directory(root));
    struct Cleanup { std::filesystem::path dir; ~Cleanup(){std::error_code ec; std::filesystem::remove_all(dir,ec);} } cleanup{root};
    auto photo=root/L"元数据.png";
    snip::Pixels sample{2,1,{0xff112233,0xffaabbcc}};
    CHECK(sample.save(photo.c_str()));
    press("图片元数据");
    CHECK(findButton(hub.get(),"打开图片"));
    dropPath(photo);
    auto awaitPhoto=[&] {
        auto deadline=GetTickCount64()+8000;
        while (!findButton(hub.get(),"编辑元数据") && GetTickCount64()<deadline) {
            insTimerMgr()->tick(100); insTimerMgr()->fire();
            MSG msg{};
            while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
            render();
            if (findButton(hub.get(),"保存") && win->toast) throw std::runtime_error(win->toast->message);
        }
        CHECK(findButton(hub.get(),"编辑元数据"));
    };
    awaitPhoto();
    press("编辑元数据");
    CHECK(findButton(hub.get(),"另存为"));
    auto tag=hub->findNodeByClass<TextArea>();
    click(tag);
    for (auto c:std::wstring(L"图片标题")) SendMessageW(hwnd,WM_IME_CHAR,c,1);
    press("作者");
    CHECK(tag->value.empty());
    press("标题");
    CHECK(tag->value=="图片标题");
    press("保存");
    awaitPhoto();
    CHECK(tools::readMetadata(photo).fields.at(0).text=="图片标题");
    auto photoTree=hub->findNodeByClass<tools::TreePanel>();
    CHECK(photoTree && photoTree->reveal("图片标题")>0);
    auto md=root/L"测试.md";
    std::ofstream(md,std::ios::binary)<<"\xef\xbb\xbf# 标题\n\n**正文**";
    press("Markdown 编辑");
    CHECK(findButton(hub.get(),"打开") && findButton(hub.get(),"另存为"));
    dropPath(md);
    auto source=hub->findNodeByClass<TextArea>();
    auto output=hub->findNodeByClass<tools::MarkdownPreview>();
    CHECK(source && output && source->frame.width>200 && output->frame.width>200 && output->frame.height>250);
    CHECK(output->text().starts_with("标题\n\n正文"));
    click(source);
    SendMessageW(hwnd,WM_KEYDOWN,VK_END,1);
    SendMessageW(hwnd,WM_KEYDOWN,VK_RETURN,1);
    for (char ch:std::string("- [x] **Ink**")) SendMessageW(hwnd,WM_CHAR,ch,1);
    render();
    CHECK(output->text().find("☑  Ink")!=std::string::npos);
    press("保存");
    std::ifstream saved(md,std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(saved)),{});
    CHECK(bytes=="\xef\xbb\xbf"+source->value);
    saved.close();
    press("开发");
    press("HTTP 静态服务");
    CHECK(findButton(hub.get(),"选择目录"));
    dropPath(root);
    auto port=hub->findNodeByClass<EditText>();
    CHECK(port && port->value=="8080");
    port->setValue(std::to_string(20000+GetCurrentProcessId()%20000));
    press("启动服务");
    CHECK(findButton(hub.get(),"在浏览器打开") && findButton(hub.get(),"复制地址"));
    press("停止");
    press("启动");
    press("常用");
    press("Markdown 编辑");
    CHECK(output->text().find("☑  Ink")!=std::string::npos);
    press("开发");
    auto waitSystemPage=[&](const char* name,const char* rootPrefix) {
        press(name);
        auto deadline=GetTickCount64()+12000;
        while (GetTickCount64()<deadline) {
            auto tree=hub->findNodeByClass<tools::TreePanel>();
            if (tree && tree->rootLabel().starts_with(rootPrefix)) return;
            insTimerMgr()->tick(100);
            insTimerMgr()->fire();
            MSG msg{};
            while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
            render();
        }
        throw std::runtime_error(name);
    };
    waitSystemPage("进程与线程","进程与线程");
    waitSystemPage("进程树分析器","进程树");
    auto processTree=hub->findNodeByClass<tools::TreePanel>();
    CHECK(processTree && processTree->query.empty() && processTree->reveal(std::to_string(GetCurrentProcessId()))>=0 &&
        processTree->selection()==std::to_string(GetCurrentProcessId()));
    waitSystemPage("句柄查看器","内核句柄");
    waitSystemPage("端口与连接","端口与连接");
    click(field);
    for (char c:std::string("screentool_ui_tests.exe")) SendMessageW(hwnd,WM_CHAR,c,1);
    render();
    auto connections=hub->findNodeByClass<tools::TreePanel>();
    CHECK(connections && connections->query=="screentool_ui_tests.exe");
    CHECK(connections->reveal(std::to_string(GetCurrentProcessId()))>0);
    wchar_t executable[32768]{};
    CHECK(GetModuleFileNameW(nullptr,executable,std::size(executable)));
    press("程序便携化检查器");
    dropPath(executable);
    auto portable=findTree(hub.get(),"便携化检查");
    auto portableDeadline=GetTickCount64()+12000;
    while ((!portable || !portable->rootLabel().starts_with("便携化检查")) && GetTickCount64()<portableDeadline) {
        insTimerMgr()->tick(100); insTimerMgr()->fire();
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
        render();
        portable=findTree(hub.get(),"便携化检查");
    }
    CHECK(portable && portable->hasTree() && portable->rootLabel().starts_with("便携化检查"));
    click(field);
    for (char c:std::string("DLL")) SendMessageW(hwnd,WM_CHAR,c,1);
    CHECK(portable->query=="DLL");
    press("通信工作台");
    CHECK(findButton(hub.get(),"Modbus 仿真") && findButton(hub.get(),"Modbus 助手"));
    press("Modbus 仿真");
    CHECK(findButton(hub.get(),"启动仿真") && findButton(hub.get(),"停止"));
    press("Modbus 助手");
    CHECK(findButton(hub.get(),"RTU 串口") && findButton(hub.get(),"发送读请求"));
    press("串口助手");
    CHECK(findButton(hub.get(),"打开") && findButton(hub.get(),"发送"));
    press("网络助手");
    CHECK(findButton(hub.get(),"TCP 客户端") && findButton(hub.get(),"UDP 客户端"));
    press("SSH 客户端管理器");
    CHECK(findButton(hub.get(),"保存连接") && findButton(hub.get(),"连接") &&
          findButton(hub.get(),"发送命令") && findButton(hub.get(),"上传文件"));
    press("HTTP 静态服务");
    press("停止");
    press("删除记录");
    CHECK(!findButton(hub.get(),"启动"));
    press("窗口置顶");
    press("窗口探针");
    CHECK(findButton(hub.get(),"拖动准星"));
    auto probeHost=CreateWindowExW(WS_EX_TOPMOST,L"STATIC",L"ProbeHost",WS_POPUP|WS_VISIBLE|SS_WHITERECT,
        30,30,260,80,nullptr,nullptr,nullptr,nullptr);
    CHECK(probeHost);
    auto probeTarget=CreateWindowW(L"BUTTON",L"ProbeTarget",WS_CHILD|WS_VISIBLE,0,0,120,80,probeHost,nullptr,nullptr,nullptr);
    auto other=CreateWindowW(L"BUTTON",L"ProbeTarget",WS_CHILD|WS_VISIBLE,130,0,120,80,probeHost,nullptr,nullptr,nullptr);
    CHECK(probeTarget && other);
    auto cross=findButton(hub.get(),"拖动准星")->get_abs_rect();
    SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(int(cross.centerX()),int(cross.centerY())));
    CHECK(GetCapture()==hwnd);
    POINT drop{80,70};
    ScreenToClient(hwnd,&drop);
    SendMessageW(hwnd,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(drop.x,drop.y));
    SendMessageW(hwnd,WM_LBUTTONUP,0,MAKELPARAM(drop.x,drop.y));
    render();
    auto probeTree=hub->findNodeByClass<tools::TreePanel>();
    CHECK(probeTree && GetCapture()!=hwnd);
    auto first=probeTree->localToWorld(75,15);
    auto probePos=MAKELPARAM(int(first.x),int(first.y));
    SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,probePos);
    SendMessageW(hwnd,WM_LBUTTONUP,0,probePos);
    CHECK(probeTree->selection()==std::format("0x{:08X}",uintptr_t(probeTarget)));
    auto waitControls=[&](HWND expected) {
        auto deadline=GetTickCount64()+10000;
        while (!findButton(hub.get(),"刷新窗口") && GetTickCount64()<deadline) {
            MSG msg{};
            while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
            insTimerMgr()->tick(100);
            insTimerMgr()->fire();
            MsgWaitForMultipleObjects(0,nullptr,FALSE,10,QS_ALLINPUT);
        }
        render();
        auto controls=hub->findNodeByClass<tools::TreePanel>();
        CHECK(controls && controls->selection()=="ProbeTarget");
        auto area=controls->getAncestorByClass<ScrollArea>();
        CHECK(area);
        auto pos=controls->localToWorld(100,area->scroll_model.scroll_top+105);
        auto at=MAKELPARAM(int(pos.x),int(pos.y));
        SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,at);
        SendMessageW(hwnd,WM_LBUTTONUP,0,at);
        CHECK(controls->selection()==std::format("0x{:08X}",uintptr_t(expected)));
    };
    press("查看控件");
    waitControls(probeTarget);
    press("重新选择");
    press("UI Automation");
    CHECK(findButton(hub.get(),"刷新窗口"));
    auto startProbe=[&] {
        auto button=findButton(hub.get(),"拖动准星");
        CHECK(button);
        auto r=button->get_abs_rect();
        SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(int(r.centerX()),int(r.centerY())));
        CHECK(GetCapture()==hwnd);
    };
    startProbe();
    POINT second{210,70};
    ScreenToClient(hwnd,&second);
    SendMessageW(hwnd,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(second.x,second.y));
    SendMessageW(hwnd,WM_LBUTTONUP,0,MAKELPARAM(second.x,second.y));
    waitControls(other);
    CHECK(SetWindowPos(probeHost,nullptr,160,30,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE));
    CHECK(WindowFromPoint(POINT{210,70})==probeTarget);
    press("刷新窗口");
    waitControls(other);
    startProbe();
    SendMessageW(hwnd,WM_KEYDOWN,VK_ESCAPE,1);
    CHECK(GetCapture()!=hwnd && findButton(hub.get(),"重新选择"));
    DestroyWindow(probeHost);
    press("文件占用查询");
    CHECK(findButton(hub.get(),"选择文件"));
    press("PE 资源");
    CHECK(findButton(hub.get(),"选择 EXE / DLL"));
    press("错误码查询");
    click(field);
    for (char ch : std::string("0x80070005")) SendMessageW(hwnd,WM_CHAR,ch,1);
    render();
    CHECK(hub->findNodeByClass<tools::TreePanel>() && field->value=="0x80070005");
    press("Ink 调试器");
    press("打开调试器");
    auto inspector=FindWindowW(L"inkWindow",L"Ink 调试器 · ScreenTool");
    CHECK(inspector);
    auto inspectWin=App_use()->findWindowById(int64_t(inspector));
    CHECK(inspectWin && inspectWin->rootView->findNodeByClass<tools::TreePanel>());
    inspectWin->layoutAndDraw();
    CHECK(findButton(inspectWin->rootView.get(),"选择控件"));
    auto inspectClick=[&](ViewBase* view,int x=-1,int y=-1) {
        CHECK(view);
        auto r=view->get_abs_rect();
        auto pos=MAKELPARAM(int(x<0 ? r.centerX() : r.x+x),int(y<0 ? r.centerY() : r.y+y));
        SendMessageW(inspector,WM_LBUTTONDOWN,MK_LBUTTON,pos);
        SendMessageW(inspector,WM_LBUTTONUP,0,pos);
        inspectWin->layoutAndDraw();
    };
    auto pane=inspectWin->rootView.get();
    inspectClick(pane->findNodeByClass<tools::TreePanel>(),70,15);
    inspectClick(findButton(pane,"内边距"));
    auto inspectField=pane->findNodeByClass<EditText>();
    inspectClick(inspectField);
    SendMessageW(inspector,WM_CHAR,'8',1);
    CHECK(inspectField->value=="8");
    auto padding=hub->padding;
    inspectClick(findButton(pane,"应用"));
    CHECK(hub->padding.top==8 && hub->padding.right==8);
    inspectClick(findButton(pane,"还原"));
    CHECK(hub->padding.top==padding.top && hub->padding.right==padding.right);
    auto nav=findButton(hub.get(),"DLL 依赖");
    CHECK(nav);
    auto listeners=nav->listeners->size();
    auto original=nav->padding;
    inspectClick(findButton(pane,"选择控件"));
    click(nav);
    CHECK(findButton(hub.get(),"打开调试器") && nav->listeners->size()==listeners+1);
    inspectClick(findButton(pane,"应用"));
    CHECK(nav->padding.left==8);
    inspectWin->close();
    CHECK(nav->listeners->size()==listeners && nav->padding.left==original.left);
    press("DLL 依赖");
    CHECK(findButton(hub.get(),"选择 EXE / DLL"));
    press("PE 结构");
    CHECK(findButton(hub.get(),"选择 EXE / DLL"));
    CHECK(!field->visible);
    auto trayButton = findButton(hub.get(),"收起到托盘");
    CHECK(trayButton && trayButton->get_abs_rect().bottom() <= 560);
    auto target = CreateWindowW(L"STATIC",L"InkHwndFixture",WS_POPUP | WS_VISIBLE,
                                0,0,1,1,nullptr,nullptr,nullptr,nullptr);
    CHECK(target);
    auto child = CreateWindowW(L"STATIC",L"TestLeaf",WS_CHILD,0,0,1,1,target,nullptr,nullptr,nullptr);
    CHECK(child);
    press("窗口句柄");
    CHECK(findButton(hub.get(),"刷新窗口"));
    click(field);
    for (char c : std::string("InkHwndFixture")) SendMessageW(hwnd,WM_CHAR,c,1);
    render();
    SendMessageW(hwnd,WM_KEYDOWN,VK_RETURN,1);
    render();
    auto tree = hub->findNodeByClass<tools::TreePanel>();
    CHECK(tree && tree->frame.width > 400 && tree->frame.height >= 60);
    auto treeClick = [&](int x, int y) {
        auto at = tree->localToWorld(float(x),float(y));
        auto local = tree->worldToLocal(at.x,at.y);
        CHECK(local.x == x && local.y == y);
        CHECK(hub->hitTest(at.x,at.y) == tree);
        auto pos = MAKELPARAM(int(at.x),int(at.y));
        SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,pos);
        SendMessageW(hwnd,WM_LBUTTONUP,0,pos);
        render();
    };
    treeClick(15,15);
    CHECK(tree->frame.height < 60 && tree->selection().starts_with("0x"));
    click(field);
    for (char c : std::string("testleaf")) SendMessageW(hwnd,WM_CHAR,c,1);
    render();
    CHECK(tree->frame.height >= 60);
    treeClick(80,45);
    CHECK(tree->selection() == std::format("0x{:08X}", uintptr_t(child)));
    SendMessageW(hwnd,WM_KEYDOWN,VK_ESCAPE,1);
    render();
    CHECK(tree->frame.height < 60);
    treeClick(15,15);
    CHECK(tree->frame.height >= 60);
    DestroyWindow(child);
    press("刷新窗口");
    CHECK(tree->frame.height < 60);
    DestroyWindow(target);
    press("刷新窗口");
    CHECK(!hub->findNodeByClass<tools::TreePanel>());
    press("重新选择");
    CHECK(field->value == "InkHwndFixture");
    press("常用");
    press("待办事项");
    press("删除");
    CHECK(!findButton(hub.get(),"中文待办一"));
    press("全部");
    click(field);
    for (int i = 0; i < 12; ++i) {
        SendMessageW(hwnd,WM_IME_CHAR,L'项',1);
        SendMessageW(hwnd,WM_CHAR,L'A'+i,1);
        SendMessageW(hwnd,WM_KEYDOWN,VK_RETURN,1);
    }
    render();
    auto list = findOverflowScroll(hub.get());
    CHECK(list);
    auto rect = list->get_abs_rect();
    POINT p{LONG(rect.centerX()), LONG(rect.centerY())};
    ClientToScreen(hwnd,&p);
    SendMessageW(hwnd,WM_MOUSEWHEEL,MAKEWPARAM(0,-1200),MAKELPARAM(p.x,p.y));
    render();
    CHECK(list->scroll_model.scroll_top > 0);
    press("项A");
    press("已完成");
    CHECK(findButton(hub.get(),"项A") && !findButton(hub.get(),"项B"));
    wchar_t path[32768]{};
    CHECK(GetModuleFileNameW(nullptr, path, std::size(path)));
    auto panel = gc::make<tools::TreePanel>();
    panel->setTree(tools::inspectFile(path, tools::FileView::structure));
    CHECK(panel->hasTree());
    panel->filter("image_dos_header");
    CHECK(panel->height > 500);
    panel->filter("0x5a4d");
    CHECK(panel->height > 90 && panel->height < 120);
    win->setRootView(panel.get());
    render();
    auto pos = MAKELPARAM(95,75);
    SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,pos);
    SendMessageW(hwnd,WM_LBUTTONUP,0,pos);
    CHECK(panel->selection() == "0x5A4D");
    win->close();
}

int main() {
    try { App_use(); check(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
