#include "Hub.h"
#include "Core/Focus.h"
#include "Core/KeyEvent.h"
#include "Core/App.h"
#include "Dialog/Toast.h"
#include "Naga/Utf8Util.h"
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <shobjidl.h>
#include <format>
#include <algorithm>
#include <charconv>
#include <commctrl.h>

namespace tools {
constexpr UINT trayEvent = WM_APP + 20;
constexpr int keys[] = {VK_SPACE, 'O', 'I', 'V', 'P'};
constexpr Page shortcuts[] = {Page::launch, Page::ocr, Page::color, Page::history, Page::pin};

bool Hub::setup(const wchar_t* database) {
    hwnd = HWND(getWindow()->id);
    if (!db.open(database)) return false;
    notes.hub = hwnd;
    notes.db = &db;
    field = gc::make<EditText>();
    field->font_size = 15;
    field->padding.setAxis(0,10);
    field->backgroundColor = 0xffffffff;
    field->color = 0xff192d32;
    field->radius.setAll(6);
    field->border.setAll(1,0xffcdd9da);
    serverPort=gc::make<EditText>();
    serverPort->font_size=15;
    serverPort->padding.setAxis(0,10);
    serverPort->border.setAll(1,0xffcdd9da);
    serverPort->radius.setAll(6);
    serverPort->setValue("8080");
    DragAcceptFiles(hwnd,TRUE);
    auto self = pinRef(this);
    mdEditor=gc::make<TextArea>();
    mdPreview=gc::make<MarkdownPreview>();
    mdEditor->onValueChanged=CLOSURE([self](EditText* input) {
        self->mdPreview->setSource(input->value);
        if (!self->mdDirty) { self->mdDirty=true; self->react(); }
    });
    field->onValueChanged = CLOSURE([self](EditText*) { if (self->page != Page::todo) self->search(); });
    auto setupCommField = [](const Ref<EditText>& input, const char* placeholder, const char* value) {
        input->font_size=14; input->padding.setAxis(0,10); input->border.setAll(1,0xffcdd9da); input->radius.setAll(6);
        input->placeholder=placeholder; input->setValue(value);
    };
    commTarget=gc::make<EditText>(); commPort=gc::make<EditText>(); commBaud=gc::make<EditText>();
    commUnit=gc::make<EditText>(); commFunction=gc::make<EditText>(); commAddress=gc::make<EditText>();
    commCount=gc::make<EditText>(); commPayload=gc::make<EditText>();
    setupCommField(commTarget,"主机地址或 COM 端口","127.0.0.1");
    setupCommField(commPort,"端口","502");
    setupCommField(commBaud,"波特率","115200");
    setupCommField(commUnit,"站号","1");
    setupCommField(commFunction,"功能码","3");
    setupCommField(commAddress,"起始地址","0");
    setupCommField(commCount,"数量","1");
    setupCommField(commPayload,"十六进制，例如 01 03 00 00 00 01"," ");
    auto setupSshField = [](const Ref<EditText>& input, const char* placeholder = "") {
        input->font_size=14; input->padding.setAxis(0,9); input->border.setAll(1,0xffcdd9da); input->radius.setAll(6);
        input->placeholder=placeholder;
    };
    sshName=gc::make<EditText>(); sshHost=gc::make<EditText>(); sshPort=gc::make<EditText>(); sshUser=gc::make<EditText>(); sshPassword=gc::make<EditText>();
    sshJumpHost=gc::make<EditText>(); sshJumpPort=gc::make<EditText>(); sshJumpUser=gc::make<EditText>(); sshJumpPassword=gc::make<EditText>();
    sshPath=gc::make<EditText>(); sshCommand=gc::make<EditText>();
    setupSshField(sshName,"连接名称"); setupSshField(sshHost,"主机地址"); setupSshField(sshPort,"22");
    setupSshField(sshUser,"账号"); setupSshField(sshPassword,"密码（留空使用已保存密码）");
    setupSshField(sshJumpHost,"中转主机（可选）"); setupSshField(sshJumpPort,"22"); setupSshField(sshJumpUser,"中转账号");
    setupSshField(sshJumpPassword,"中转密码（留空使用已保存密码）"); setupSshField(sshPath,"/");
    setupSshField(sshCommand,"输入远程命令，例如 uname -a");
    sshTerminal=gc::make<TextArea>(); sshTerminal->font_size=14; sshTerminal->padding.setAll(10);
    sshTerminal->backgroundColor=0xff182326; sshTerminal->color=0xffd9f1ea; sshTerminal->caret_color=0xffd9f1ea;
    sshTerminal->border.setAll(1,0xff304347); sshTerminal->radius.setAll(5);
    switchPage(Page::todo);
    if (!SetWindowSubclass(hwnd, hook, 1, DWORD_PTR(this))) return false;
    timer = mkTimerInterval(CLOSURE([self] { self->tick(); }), 100);
    return true;
}

void Hub::attachDesktop() {
    updateTray(false,true);
    if (hasHejuKey()) refreshBalance(false);
    for (int i = 0; i < std::size(keys); ++i) {
        if (!RegisterHotKey(hwnd, i + 1, MOD_NOREPEAT | MOD_CONTROL | MOD_ALT, keys[i]))
            notify(std::string("快捷键已被占用：Ctrl+Alt+") + (i ? std::string(1,char(keys[i])) : "Space"));
    }
    if (db.recording()) record(true);
    for (auto& n : db.list(Page::notes)) if (n.marked) notes.show(n);
    indexing = std::async(std::launch::async, programs);
}

void Hub::notify(const std::string& text, int durationMs) {
    auto win = getWindow();
    if (!win->toast) win->toast = gc::make<Toast>();
    win->toast->showMessage(text, durationMs);
}

void Hub::refreshBalance(bool popup) {
    if (balanceQuery.valid()) return;
    balanceQuery=std::async(std::launch::async,queryHeju);
    balancePopup=popup;
    balancePoll.started(GetTickCount64());
}

void Hub::updateTray(bool popup,bool add) {
    NOTIFYICONDATAW n{sizeof(n)};
    n.hWnd=hwnd; n.uID=1; n.uFlags=NIF_MESSAGE | NIF_ICON | NIF_TIP;
    n.uCallbackMessage=trayEvent;
    HICON icon{};
    if (!balance.message.empty()) {
        auto taskbar=FindWindowW(L"Shell_TrayWnd",nullptr);
        auto dpi=taskbar ? GetDpiForWindow(taskbar) : GetDpiForSystem();
        icon=hejuIcon(balance.badge.empty()?L"!":balance.badge,GetSystemMetricsForDpi(SM_CXSMICON,dpi));
    }
    n.hIcon=icon ? icon : LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(101));
    auto tip=balance.message.empty()?std::wstring(L"ScreenTool"):L"ScreenTool\nHeju API · "+balance.message;
    wcsncpy_s(n.szTip,tip.c_str(),_TRUNCATE);
    if (popup) {
        n.uFlags|=NIF_INFO; n.dwInfoFlags=NIIF_INFO;
        wcscpy_s(n.szInfoTitle,L"Heju API 账号余额");
        wcsncpy_s(n.szInfo,balance.message.c_str(),_TRUNCATE);
    }
    auto ok=Shell_NotifyIconW(add?NIM_ADD:NIM_MODIFY,&n);
    if (add) tray=ok;
    if (icon) DestroyIcon(icon);
}

void Hub::trayMenu() {
    auto menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, L"打开 ScreenTool");
    AppendMenuW(menu, MF_STRING, 2, L"OCR 截图");
    AppendMenuW(menu, MF_STRING, 3, L"屏幕取色");
    AppendMenuW(menu, MF_STRING, 4, L"新建便签");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    UINT flags=MF_STRING | (balanceQuery.valid()?MF_GRAYED:0);
    AppendMenuW(menu,flags,6,balanceQuery.valid()?L"Heju API 账号余额查询中…":L"查询 Heju API 账号余额");
    if (!balance.message.empty()) AppendMenuW(menu,MF_GRAYED|MF_STRING,0,balance.message.c_str());
    AppendMenuW(menu,flags,7,L"设置 Heju API 密钥…");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 5, L"退出");
    POINT p{}; GetCursorPos(&p);
    SetForegroundWindow(hwnd);
    auto id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, p.x,p.y,0,hwnd,nullptr);
    DestroyMenu(menu);
    if (id == 1) { ShowWindow(hwnd, SW_RESTORE); SetForegroundWindow(hwnd); }
    if (id == 2 || id == 3) { switchPage(id == 2 ? Page::ocr : Page::color); capture(); }
    if (id == 4) { switchPage(Page::notes); action(Action::add); }
    if (id == 5) action(Action::quit);
    if ((id==6 || id==7) && !balanceQuery.valid()) {
        if (id==7 || !hasHejuKey()) {
            auto change=configureHeju(hwnd);
            if (change==KeyChange::cancelled) return;
            balance={}; updateTray();
            if (change==KeyChange::removed) { balancePoll.stop(); return; }
        }
        refreshBalance(true);
    }
}

void Hub::record(bool enable) {
    if (enable != listening) {
        if (enable && !AddClipboardFormatListener(hwnd)) {
            react();
            return notify("无法开启剪贴板历史");
        }
        if (!enable) RemoveClipboardFormatListener(hwnd);
        listening = enable;
    }
    clipRetries = 0;
    if (!db.setRecording(enable)) notify("无法保存剪贴板设置");
    if (page == Page::history) react();
}

void Hub::pin(HWND window, DWORD pid) {
    DWORD current{};
    GetWindowThreadProcessId(window, &current);
    if (!current || pid != current || pid == GetCurrentProcessId() || window == GetShellWindow() || window == GetDesktopWindow())
        return notify("请选择其他应用窗口");
    bool before = topmost(window);
    if (!setPinned(window, !before) || topmost(window) == before) return notify("无法更改窗口置顶状态");
    if (pins.contains(window) && pins[window].first == pid && pins[window].second == !before) pins.erase(window);
    else pins[window] = {pid, before};
    if (page == Page::pin) load();
    notify(before ? "已取消置顶" : "窗口已置顶");
}

void Hub::finish() {
    servers.clear();
    modbusSimulator.stop();
    commTransport.close();
    if (sshJob.valid()) sshJob.wait();
    sshSession.stop();
    cancelProbe();
    for (auto w : {previewWindow,recordWindow,inspectorWindow}) if (w) DestroyWindow(w);
    movie.finish();
    timer->cancel();
    notes.closeAll();
    for (auto& [w, state] : pins) {
        DWORD pid{};
        GetWindowThreadProcessId(w, &pid);
        if (state.first == pid && topmost(w) != state.second) setPinned(w, state.second);
    }
    for (int i = 1; i <= std::size(keys); ++i) UnregisterHotKey(hwnd, i);
    if (listening) RemoveClipboardFormatListener(hwnd);
    NOTIFYICONDATAW n{sizeof(n)};
    n.hWnd = hwnd; n.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &n);
}

LRESULT CALLBACK Hub::hook(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto self = reinterpret_cast<Hub*>(data);
    POINT client{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
    static UINT taskbar = RegisterWindowMessageW(L"TaskbarCreated");
    if (msg == taskbar) self->updateTray(false,true);
    switch (msg) {
    case WM_DROPFILES: {
        auto drop=HDROP(wp);
        auto count=DragQueryFileW(drop,0xffffffff,nullptr,0);
        std::wstring path(DragQueryFileW(drop,0,nullptr,0)+1,L'\0');
        path.resize(DragQueryFileW(drop,0,path.data(),UINT(path.size())));
        DragFinish(drop);
        if (count==1) self->droppedPath(path);
        else self->notify("请一次拖入一个目录、图片或 Markdown 文件");
        return 0;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        if (self->pickingView && self->pickView) {
            self->pickingView=false;
            self->pickedDown=true;
            SetCapture(hwnd);
            auto hit=self->hitTest(float(client.x),float(client.y));
            self->pickView->invoke(dynamic_cast<View*>(hit));
            return 0;
        }
        if (self->probeButton && self->probeButton->mounted &&
            self->hitTest(float(client.x),float(client.y)) == self->probeButton.get()) {
            self->probing = true;
            SetCapture(hwnd);
            self->updateProbe(client,false);
            return 0;
        }
        break;
    case WM_MOUSEMOVE:
        if (self->pickingView) { SetCursor(LoadCursorW(nullptr,IDC_CROSS)); return 0; }
        if (self->probing) { self->updateProbe(client,false); return 0; }
        break;
    case WM_LBUTTONUP:
        if (self->pickedDown) { self->pickedDown=false; ReleaseCapture(); return 0; }
        if (self->probing) { self->updateProbe(client,true); return 0; }
        break;
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
        self->pickedDown=false;
        if (self->probing) self->cancelProbe();
        break;
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {804,560};
        return DefSubclassProc(hwnd, msg, wp, lp);
    case WM_CLOSE:
        if (self->tray) { ShowWindow(hwnd, SW_HIDE); return 0; }
        if (!self->confirmMarkdown() || !self->confirmMetadata()) return 0;
        break;
    case WM_DESTROY:
        self->finish();
        RemoveWindowSubclass(hwnd, hook, id);
        break;
    case WM_CLIPBOARDUPDATE:
        if (self->listening && GetClipboardOwner() != hwnd) self->clipRetries = 5;
        return 0;
    case noteChanged:
        if (self->page == Page::notes) {
            auto offset = self->list->scroll_model.scroll_top;
            self->load();
            self->list->scroll_model.scroll_top = offset;
        }
        return 0;
    case trayEvent:
        if (self->capturing) return 0;
        if (lp == WM_RBUTTONUP) self->trayMenu();
        if (lp == WM_LBUTTONUP) { ShowWindow(hwnd, SW_RESTORE); SetForegroundWindow(hwnd); }
        return 0;
    case WM_HOTKEY: {
        if (self->capturing || self->probing || !IsWindowEnabled(hwnd) || wp < 1 || wp > std::size(shortcuts)) return 0;
        auto page = shortcuts[wp-1];
        if (page == Page::pin) {
            HWND active = GetForegroundWindow();
            DWORD pid{};
            GetWindowThreadProcessId(active, &pid);
            self->pin(active, pid);
        } else {
            self->switchPage(page);
            if (page == Page::color || page == Page::ocr) self->capture();
            else {
                ShowWindow(hwnd, SW_RESTORE); SetForegroundWindow(hwnd);
                insFocus()->focus(self->field.get());
            }
        }
        return 0;
    }
    }
    return DefSubclassProc(hwnd,msg,wp,lp);
}

void Hub::tick() {
    using namespace std::chrono_literals;
    if (balanceQuery.valid() && balanceQuery.wait_for(0ms)==std::future_status::ready) {
        balance=balanceQuery.get();
        updateTray(balancePopup);
    }
    if (balancePoll.due(GetTickCount64()) && IsWindowEnabled(hwnd)) refreshBalance(false);
    if (photoJob.valid() && photoJob.wait_for(0ms)==std::future_status::ready) finishImage();
    if (std::erase_if(servers,[](auto& entry){ return !entry.second->running(); }) && page==Page::server) react();
    if (probeBounds.valid() || samplePending) sampleProbe();
    notes.syncDesktop();
    if (movie.ready()) endRegion();
    if (scanning.valid() && scanning.wait_for(0ms)==std::future_status::ready) {
        auto text = scanning.get();
        qrMessage = text.empty() ? "未识别到文本二维码" : "已识别";
        if (!text.empty()) {
            qrText = text;
            qrImage = {}; qrBitmap = nullptr;
            if (page == Page::qr) setField(qrText);
        }
        if (page == Page::qr) react();
    }
    if (readingControls.valid() && readingControls.wait_for(0ms)==std::future_status::ready) {
        automation.tree->setTree(readingControls.get());
        if (page == Page::automation) search();
    }
    for (auto& [resultPage,job]:systemReading) {
        if (!job.valid() || job.wait_for(0ms)!=std::future_status::ready) continue;
        systemTree(resultPage)->setTree(job.get());
        if (page==resultPage) search();
    }
    for (auto state : {&dependencies, &structure, &resources, &locks, &portable}) {
        if (!state->parsing.valid() || state->parsing.wait_for(0ms) != std::future_status::ready) continue;
        state->tree->setTree(state->parsing.get());
        if (activeTree() == state->tree.get()) search();
    }
    if (!hoverTip.empty() && time_unixMs() >= tipAt) {
        notify(hoverTip, 1100);
        hoverTip.clear();
    }
    if (clipRetries > 0) {
        --clipRetries;
        if (captureClipboard(hwnd, db)) {
            clipRetries = 0;
            if (page == Page::history) load();
        }
    }
    if (indexing.valid() && indexing.wait_for(0ms) == std::future_status::ready) {
        apps = indexing.get();
        if (page == Page::launch) load();
    }
    if (ocr.valid() && ocr.wait_for(0ms) == std::future_status::ready) {
        recognition = ocr.get();
        if (page == Page::ocr) load();
        notify(recognition.error.empty() ? "文字识别完成" : recognition.error);
    }
    if (page == Page::ssh) {
        auto output = sshSession.pollOutput();
        if (!output.empty()) appendSshOutput(output);
        if (sshJob.valid() && sshJob.wait_for(0ms) == std::future_status::ready) finishSshJob();
        if (!sshSession.running() && sshStatus == "已连接") {
            sshStatus = "连接已断开";
            react();
        }
    }
}

void Hub::capture() {
    if (capturing || (page == Page::ocr && ocr.valid()) || (page == Page::qr && scanning.valid()) ||
        (page == Page::record && movie.active())) return;
    capturing = true;
    auto mode = page == Page::color ? snip::Mode::color : page == Page::ocr ? snip::Mode::ocr : snip::Mode::region;
    insFocus()->blur();
    ShowWindow(hwnd, SW_HIDE);
    DwmFlush();
    auto done = CLOSURE([self = pinRef(this), source=page](snip::Pixels pixels) {
        self->capturing = false;
        if (!IsWindow(self->hwnd)) return;
        if (!pixels.data.empty() && (source == Page::record || source == Page::live)) {
            auto p = pixels.origin;
            return self->startRegion({p.x,p.y,p.x+pixels.width,p.y+pixels.height});
        }
        ShowWindow(self->hwnd, SW_RESTORE);
        SetForegroundWindow(self->hwnd);
        if (pixels.data.empty()) return;
        if (source == Page::qr) {
            self->qrImage = {}; self->qrBitmap = nullptr;
            self->scanning = std::async(std::launch::async,readQr,std::move(pixels));
            self->qrMessage = "识别中…";
        } else if (source == Page::color) {
            auto value = hexColor(pixels.data[0]);
            self->db.add(Page::color, value, int(pixels.data[0] & 0xffffff));
            self->notify(putClipboard(self->hwnd, CF_UNICODETEXT, value) ? "已复制 " + value : "无法写入剪贴板");
        } else {
            self->recognition = {};
            self->ocr = std::async(std::launch::async, recognize, std::move(pixels));
        }
        self->load();
    });
    if (!snip::showOverlay(mode, done)) done->invoke({});
}

void Hub::setField(const std::string& text) {
    field->setValue(text);
    field->selection.set_collapse_pos(Utf8Util::length(text));
    field->draw_offset = 0;
}

Hub::FilePage* Hub::currentFile() {
    if (page == Page::portable) return &portable;
    if (page == Page::dependencies) return &dependencies;
    if (page == Page::pe) return &structure;
    if (page == Page::resources) return &resources;
    if (page == Page::locks) return &locks;
    return nullptr;
}

Hub::WindowPage* Hub::currentWindow() {
    if (page == Page::handles) return &handles;
    if (page == Page::probe) return &probe;
    if (page == Page::automation) return &automation;
    return nullptr;
}

TreePanel* Hub::systemTree(Page target) {
    if (target==Page::processTree) return processTree.get();
    if (target==Page::processes) return processes.get();
    if (target==Page::kernelHandles) return kernelHandles.get();
    if (target==Page::ports) return ports.get();
    return nullptr;
}

TreePanel* Hub::activeTree() {
    if (page==Page::metadata && selectedTag<0) return photoTree.get();
    if (auto file = currentFile()) return file->tree.get();
    if (page == Page::displays) return monitors.get();
    if (page == Page::errors) return errors.get();
    if (auto tree=systemTree(page)) return tree;
    if (auto window = currentWindow(); window && window->target.id) return window->tree.get();
    return nullptr;
}

void Hub::readFile(const std::filesystem::path& path) {
    auto& state = *currentFile();
    if (state.parsing.valid() || path.empty()) return;
    state.path = path;
    state.parsing = std::async(std::launch::async, inspectFile, state.path,state.view);
    insFocus()->blur();
    setField("");
    state.tree->setTree({});
    react();
}

void Hub::switchPage(Page next) {
    insFocus()->blur();
    probeButton = nullptr;
    editing = 0;
    page = next;
    developer = currentFile() || currentWindow() || page == Page::errors || page == Page::inspector || page == Page::pin ||
        systemTree(page) || page==Page::server || page==Page::communication || page==Page::ssh;
    if (page == Page::displays) monitors->setTree(inspectDisplays());
    auto tree = activeTree();
    setField(page == Page::errors ? errorQuery : page == Page::qr ? qrText : tree ? tree->query : currentWindow() ? currentWindow()->query : "");
    field->setVisible(page == Page::todo || page == Page::history || page == Page::launch || page == Page::pin);
    field->placeholder = page == Page::todo ? "添加待办事项" : page == Page::launch ? "搜索应用或收藏的文件" :
        page == Page::pin ? "搜索窗口" : "搜索剪贴板";
    load();
    if (systemTree(page)) action(Action::refresh);
}

void Hub::load() {
    if (activeTree() || page==Page::qr || page==Page::record || page==Page::live || page==Page::inspector || page==Page::communication) items.clear();
    else if (page == Page::ssh) { loadSshEntries(); search(); return; }
    else if (currentWindow()) items = windowChoices();
    else items = page == Page::pin ? windows() : db.list(page);
    if (page == Page::todo) std::stable_partition(items.begin(), items.end(), [](auto& n) { return !n.marked; });
    if (page == Page::launch) {
        for (auto& i : items) {
            i.detail = i.text;
            i.text = utf8(std::filesystem::path(wide(i.detail)).stem().wstring());
        }
        for (auto& app : apps) {
            if (std::none_of(items.begin(), items.end(), [&](auto& item) { return item.detail == app.detail; })) items.push_back(app);
        }
    }
    search();
}

void Hub::search() {
    shown.clear();
    if (page == Page::errors) {
        errorQuery = field->value;
        errors->setTree(inspectError(errorQuery));
    } else if (page == Page::qr && qrText != field->value) {
        qrText = field->value; qrMessage.clear(); qrImage = {}; qrBitmap = nullptr;
    } else if (auto tree = activeTree()) tree->filter(field->value);
    else if (currentWindow()) currentWindow()->query = field->value;
    auto term = wide(field->value);
    for (auto& item : items) {
        if (page == Page::todo) {
            if ((filter == Action::open && item.marked) || (filter == Action::completed && !item.marked)) continue;
        } else if (!term.empty() && !StrStrIW(wide(item.text).c_str(), term.c_str())) continue;
        shown.push_back(item);
    }
    cursorRow = 0;
    if (list) list->scroll_model.scroll_left = list->scroll_model.scroll_top = 0;
    react();
    if (page==Page::automation && automation.tree->hasTree() && field->value.empty())
        automation.tree->revealLocated();
}

void Hub::droppedPath(const std::filesystem::path& path) {
    std::error_code ec;
    if (std::filesystem::is_directory(path,ec)) {
        serverDirectory=path;
        return switchPage(Page::server);
    }
    auto ext=path.extension().wstring();
    if (!_wcsicmp(ext.c_str(),L".exe") || !_wcsicmp(ext.c_str(),L".dll")) {
        if (!currentFile()) switchPage(Page::portable);
        return readFile(path);
    }
    if (!_wcsicmp(ext.c_str(),L".md") || !_wcsicmp(ext.c_str(),L".markdown") || !_wcsicmp(ext.c_str(),L".mdown")) {
        if (markdownFile(Action::openMd,path)) switchPage(Page::markdown);
        return;
    }
    if (imageExtension(path)) return imageAction(Action::openImage,0,path);
    notify("请拖入文件夹、EXE、DLL、图片或 Markdown 文件");
}

bool Hub::confirmMetadata() {
    if (savingPhoto) { notify("正在保存图片，请稍候"); return false; }
    if (selectedTag<0) return true;
    tagValues[selectedTag]=tagEditor->value;
    for (size_t i=0;i<tagValues.size();++i) if (tagValues[i]!=photo.fields[i].text)
        return MessageBoxW(hwnd,L"放弃尚未保存的图片元数据修改？",L"ScreenTool",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES;
    return true;
}

void Hub::imageAction(Action command,int index,std::filesystem::path path) {
    if (photoJob.valid()) return notify("正在处理图片，请稍候");
    if (command==Action::cancelMetadata) {
        if (!confirmMetadata()) return;
        tagValues.clear(); selectedTag=-1;
        return switchPage(Page::metadata);
    }
    if (command==Action::editMetadata || command==Action::selectTag) {
        if (index<0 || size_t(index)>=photo.fields.size()) return;
        insFocus()->blur();
        if (selectedTag<0) {
            tagValues.clear();
            for (auto& f:photo.fields) tagValues.push_back(f.text);
        } else tagValues[selectedTag]=tagEditor->value;
        selectedTag=index;
        tagEditor->setValue(tagValues[index]);
        tagEditor->selection.set_collapse_pos(0);
        tagEditor->draw_offset=0;
        return react();
    }
    const bool save=command!=Action::openImage;
    if (save && (selectedTag<0 || photo.fields.empty())) return;
    if (command==Action::saveImage) path=photo.path;
    if (path.empty()) {
        wchar_t name[32768]{};
        OPENFILENAMEW dialog{sizeof(dialog)};
        dialog.hwndOwner=hwnd; dialog.lpstrFile=name; dialog.nMaxFile=std::size(name);
        dialog.lpstrFilter=L"图片文件\0*.jpg;*.jpeg;*.png;*.tif;*.tiff;*.gif;*.bmp;*.webp;*.heic;*.avif\0";
        if (save) {
            bool png=photo.format=="PNG";
            dialog.lpstrFilter=png?L"PNG\0*.png\0":L"JPEG\0*.jpg;*.jpeg\0";
            dialog.lpstrDefExt=png?L"png":L"jpg";
            wcscpy_s(name,(photo.path.stem().wstring()+L" - 副本"+photo.path.extension().wstring()).c_str());
        }
        dialog.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
        if (!(save?GetSaveFileNameW(&dialog):GetOpenFileNameW(&dialog))) return;
        path=name;
    }
    if (!save && !confirmMetadata()) return;
    insFocus()->blur();
    savingPhoto=save;
    if (save) {
        tagValues[selectedTag]=tagEditor->value;
        photoJob=std::async(std::launch::async,[original=photo,values=tagValues,path] {
            auto error=writeMetadata(original,values,path);
            if (error.empty()) return readMetadata(path);
            ImageMetadata failed;
            failed.properties.error=std::move(error);
            return failed;
        });
    } else photoJob=std::async(std::launch::async,readMetadata,path);
    switchPage(Page::metadata);
}

void Hub::finishImage() {
    auto result=photoJob.get();
    bool saved=savingPhoto;
    savingPhoto=false;
    if (!result.properties.error.empty()) notify(result.properties.error,4000);
    else {
        photo=std::move(result);
        photoTree->setTree(std::move(photo.properties));
        auto preview=std::move(photo.preview);
        photoPreview=nullptr;
        if (!preview.rgba.empty()) photoPreview=getWindow()->canvas->createImageRGBA(preview.width,preview.height,preview.rgba.data());
        selectedTag=-1; tagValues.clear(); tagEditor->setValue("");
        if (page==Page::metadata) setField("");
        if (saved) notify("图片元数据已保存");
    }
    if (page==Page::metadata) react();
}

void Hub::loadSshEntries() {
    sshEntries.clear();
    items.clear();
    for (auto& item : db.list(Page::ssh)) {
        SshProfile profile;
        if (!parseSshProfile(db.payload(item.id), profile)) continue;
        sshEntries.push_back({item, profile});
        items.push_back(item);
    }
}

void Hub::updateSshDraft() {
    sshDraft.name=sshName->value; sshDraft.host=sshHost->value; sshDraft.user=sshUser->value;
    sshDraft.jumpHost=sshJumpHost->value; sshDraft.jumpUser=sshJumpUser->value;
    sshDraft.remotePath=sshPath->value.empty()?"/":sshPath->value;
    auto number=[](const std::string& value,int fallback) {
        int result{}; auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),result);
        return error==std::errc{} && end==value.data()+value.size() ? result : fallback;
    };
    sshDraft.port=number(sshPort->value,22); sshDraft.jumpPort=number(sshJumpPort->value,22);
}

bool Hub::saveSshEntry() {
    updateSshDraft();
    if (sshDraft.name.empty()) sshDraft.name=sshDraft.host;
    if (sshDraft.host.empty() || sshDraft.user.empty() || sshDraft.port<1 || sshDraft.port>65535 ||
        (!sshDraft.jumpHost.empty() && (sshDraft.jumpPort<1 || sshDraft.jumpPort>65535))) {
        notify("请输入有效的 SSH 主机、账号和端口");
        return false;
    }
    Item item{};
    auto found=std::find_if(sshEntries.begin(),sshEntries.end(),[this](const SshEntry& entry){ return entry.item.id==sshSelected; });
    if (found != sshEntries.end()) item=found->item;
    item.text=sshDraft.name;
    item.detail=sshDraft.user+"@"+sshDraft.host;
    item.format=sshDraft.port;
    auto blob=serializeSshProfile(sshDraft);
    auto id=item.id ? (db.updateConfig(item,item.format,blob)?item.id:0) : db.add(Page::ssh,item.text,item.format,blob);
    if (!id) { notify("无法保存 SSH 连接"); return false; }
    sshSelected=id;
    if (!sshPassword->value.empty() && !saveSshPassword(id,sshPassword->value)) return notify("无法保存 SSH 密码到凭据管理器"),false;
    if (!sshJumpPassword->value.empty() && !saveSshPassword(id,sshJumpPassword->value,true)) return notify("无法保存中转密码到凭据管理器"),false;
    sshPassword->setValue(""); sshJumpPassword->setValue("");
    load();
    return true;
}

void Hub::appendSshOutput(const std::string& text) {
    if (text.empty()) return;
    sshTerminalText += text;
    if (sshTerminalText.size()>180000) sshTerminalText.erase(0,sshTerminalText.size()-160000);
    std::replace(sshTerminalText.begin(),sshTerminalText.end(),'\r',' ');
    sshTerminal->setValue(sshTerminalText);
    invalidDraw();
}

void Hub::finishSshJob() {
    auto job=sshJob.get();
    if (!job.output.empty()) appendSshOutput(job.output+"\n");
    if (!job.error.empty()) {
        sshStatus=job.error; notify(job.error,3500);
    } else if (!job.files.empty() || job.ok) {
        if (!job.files.empty()) sshFiles=std::move(job.files);
        sshStatus="已连接";
    }
    react();
}

void Hub::sshAction(Action command, int index) {
    if (command==Action::sshSelect) {
        if (index<0 || index>=int(sshEntries.size())) return;
        sshSession.stop();
        auto& entry=sshEntries[index];
        sshSelected=entry.item.id; sshDraft=entry.profile;
        sshName->setValue(sshDraft.name); sshHost->setValue(sshDraft.host); sshPort->setValue(std::to_string(sshDraft.port));
        sshUser->setValue(sshDraft.user); sshPassword->setValue("");
        sshJumpHost->setValue(sshDraft.jumpHost); sshJumpPort->setValue(std::to_string(sshDraft.jumpPort));
        sshJumpUser->setValue(sshDraft.jumpUser); sshJumpPassword->setValue("");
        sshRemotePath=sshDraft.remotePath.empty()?"/":sshDraft.remotePath; sshPath->setValue(sshRemotePath);
        sshFiles.clear(); sshStatus="未连接"; return react();
    }
    if (command==Action::sshSave) { saveSshEntry(); return; }
    if (command==Action::sshRemove) {
        if (index<0 || index>=int(sshEntries.size())) return;
        auto id=sshEntries[index].item.id;
        if (MessageBoxW(hwnd,L"删除这条 SSH 连接记录？",L"ScreenTool",MB_YESNO|MB_ICONQUESTION)!=IDYES) return;
        if (sshSelected==id) { sshSession.stop(); sshSelected=0; sshStatus="未连接"; }
        removeSshPasswords(id); db.remove(id); load();
        return;
    }
    if (command==Action::sshDisconnect) {
        sshSession.stop(); sshStatus="未连接"; appendSshOutput("\n[已断开 SSH 连接]\n"); return react();
    }
    if (command==Action::sshConnect) {
        if (!saveSshEntry()) return;
        auto found=std::find_if(sshEntries.begin(),sshEntries.end(),[this](const SshEntry& entry){ return entry.item.id==sshSelected; });
        if (found==sshEntries.end()) return notify("请先保存 SSH 连接");
        auto profile=found->profile;
        auto password=loadSshPassword(sshSelected), jumpPassword=loadSshPassword(sshSelected,true);
        if (!sshPassword->value.empty()) password=sshPassword->value;
        if (!sshJumpPassword->value.empty()) jumpPassword=sshJumpPassword->value;
        sshSession.stop();
        if (!sshSession.start(profile,password,jumpPassword)) return notify("无法启动 OpenSSH 会话");
        sshStatus="已连接"; sshTerminalText.clear(); sshFiles.clear();
        appendSshOutput(std::format("[正在连接 {}@{}:{}]\n",profile.user,profile.host,profile.port));
        react();
        return sshAction(Action::sshRefresh);
    }
    if (command==Action::sshCommand) {
        if (!sshSession.running()) return notify("请先连接 SSH");
        if (sshCommand->value.empty()) return;
        sshSession.send(sshCommand->value+"\r"); sshCommand->setValue(""); return;
    }
    if (command==Action::sshRefresh) {
        if (!sshSession.running()) return notify("请先连接 SSH");
        if (sshJob.valid()) return;
        sshRemotePath=sshPath->value.empty()?"/":sshPath->value;
        auto path=sshRemotePath;
        sshStatus="正在读取目录";
        sshJob=std::async(std::launch::async,[this,path] {
            SshJob result; result.files=sshSession.listRemote(path,result.error); result.ok=result.error.empty(); return result;
        });
        return react();
    }
    if (command==Action::sshOpenDirectory) {
        if (index<0) {
            auto slash=sshRemotePath.find_last_of('/');
            sshRemotePath=slash==std::string::npos || slash==0?"/":sshRemotePath.substr(0,slash);
        }
        else if (index<int(sshFiles.size()) && sshFiles[index].directory) sshRemotePath=sshFiles[index].path;
        if (sshRemotePath.empty()) sshRemotePath="/";
        sshPath->setValue(sshRemotePath); return sshAction(Action::sshRefresh);
    }
    if (command==Action::sshUpload || command==Action::sshDownload) {
        if (sshSelected<=0) return notify("请先选择并保存 SSH 连接");
        auto found=std::find_if(sshEntries.begin(),sshEntries.end(),[this](const SshEntry& entry){ return entry.item.id==sshSelected; });
        if (found==sshEntries.end() || sshJob.valid()) return;
        wchar_t path[32768]{}; OPENFILENAMEW dialog{sizeof(dialog)}; dialog.hwndOwner=hwnd; dialog.lpstrFile=path; dialog.nMaxFile=std::size(path);
        dialog.lpstrFilter=L"所有文件\0*.*\0"; dialog.Flags=OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|(command==Action::sshUpload?OFN_FILEMUSTEXIST:OFN_OVERWRITEPROMPT);
        if (command==Action::sshUpload) {
            if (!GetOpenFileNameW(&dialog)) return;
        } else {
            if (index<0 || index>=int(sshFiles.size()) || sshFiles[index].directory) return;
            wcscpy_s(path,wide(sshFiles[index].name).c_str());
            dialog.lpstrDefExt=L"";
            if (!GetSaveFileNameW(&dialog)) return;
        }
        auto profile=found->profile;
        auto password=loadSshPassword(sshSelected), jumpPassword=loadSshPassword(sshSelected,true);
        if (command==Action::sshUpload) {
            auto local=std::wstring(path); auto remote=sshRemotePath+"/"+utf8(std::filesystem::path(local).filename().wstring());
            sshStatus="正在上传"; sshJob=std::async(std::launch::async,[profile,password,jumpPassword,local,remote] {
                auto result=sshUpload(profile,password,jumpPassword,utf8(local),remote); return SshJob{{},result.ok?"": "上传失败",result.output,result.ok};
            });
        } else {
            auto remote=sshFiles[index].path; auto local=std::string(utf8(path));
            sshStatus="正在下载"; sshJob=std::async(std::launch::async,[profile,password,jumpPassword,remote,local] {
                auto result=sshDownload(profile,password,jumpPassword,remote,local); return SshJob{{},result.ok?"":"下载失败",result.output,result.ok};
            });
        }
        return react();
    }
}

void Hub::appendComm(std::string direction, std::string text, std::string detail) {
    commLog.push_back({std::move(direction),std::move(text),std::move(detail)});
    if (commLog.size()>120) commLog.erase(commLog.begin(),commLog.begin()+20);
    if (page==Page::communication) react();
}

void Hub::communicationAction(Action command, int index) {
    if (command==Action::communicationMode) {
        communicationModeValue=CommMode(index);
        communicationTransportKind=0;
        commNetworkUdp=false;
        return react();
    }
    if (command==Action::communicationTransport) {
        communicationTransportKind=index;
        commNetworkUdp=page==Page::communication && communicationModeValue==CommMode::network && index==1;
        return react();
    }
    if (command==Action::communicationClear) { commLog.clear(); return react(); }
    if (command==Action::communicationStop) {
        modbusSimulator.stop();
        appendComm("状态","Modbus TCP 仿真器已停止");
        return;
    }
    if (command==Action::communicationStart) {
        int port{}; auto [p,ec]=std::from_chars(commPort->value.data(),commPort->value.data()+commPort->value.size(),port);
        if (ec!=std::errc{} || p!=commPort->value.data()+commPort->value.size()) return notify("请输入有效的仿真端口");
        int unit{}; auto [u,uec]=std::from_chars(commUnit->value.data(),commUnit->value.data()+commUnit->value.size(),unit);
        if (uec!=std::errc{} || u!=commUnit->value.data()+commUnit->value.size() || unit<1 || unit>247) return notify("站号范围为 1 到 247");
        auto error=modbusSimulator.start(port,uint8_t(unit));
        if (!error.empty()) return notify(error);
        appendComm("状态",std::format("Modbus TCP 仿真器已监听 0.0.0.0:{}",port),"功能码 01/02/03/04/05/06/15/16");
        return;
    }
    if (command==Action::communicationClose) {
        commTransport.close();
        appendComm("状态","串口或网络连接已关闭");
        return;
    }
    if (command==Action::communicationOpen) {
        std::string error;
        if (communicationModeValue==CommMode::serial ||
            (communicationModeValue==CommMode::modbusHelper && communicationTransportKind==0)) {
            int baud{}; auto [p,ec]=std::from_chars(commBaud->value.data(),commBaud->value.data()+commBaud->value.size(),baud);
            if (ec!=std::errc{} || p!=commBaud->value.data()+commBaud->value.size()) return notify("请输入有效的波特率");
            error=commTransport.openSerial(commTarget->value,baud);
        } else {
            int port{}; auto [p,ec]=std::from_chars(commPort->value.data(),commPort->value.data()+commPort->value.size(),port);
            if (ec!=std::errc{} || p!=commPort->value.data()+commPort->value.size()) return notify("请输入有效端口");
            error=commTransport.openNetwork(commTarget->value,port,communicationModeValue==CommMode::network && commNetworkUdp);
        }
        if (!error.empty()) return notify(error);
        appendComm("状态","连接已打开",commTarget->value);
        return;
    }
    if (command != Action::communicationSend) return;
    std::string error;
    auto bytes=parseHex(commPayload->value,error);
    bool modbus=communicationModeValue==CommMode::modbusHelper;
    bool blank=std::all_of(commPayload->value.begin(),commPayload->value.end(),[](unsigned char c) {
        return c==' ' || c=='\t' || c=='\r' || c=='\n';
    });
    if (modbus && blank) {
        error.clear();
        int unit{},function{},address{},count{};
        auto number=[&](const Ref<EditText>& input,int& value) {
            auto [p,ec]=std::from_chars(input->value.data(),input->value.data()+input->value.size(),value);
            return ec==std::errc{} && p==input->value.data()+input->value.size();
        };
        if (!number(commUnit,unit) || !number(commFunction,function) || !number(commAddress,address) || !number(commCount,count) ||
            unit<1 || unit>247 || function<1 || function>4 || address<0 || address>65535 || count<1 || count>125)
            return notify("功能码、站号、地址或数量无效");
        bool tcp=communicationTransportKind==1;
        bytes=modbusRequest(tcp,commTransaction++,uint8_t(unit),uint8_t(function),uint16_t(address),uint16_t(count));
    }
    if (bytes.empty()) return notify(error.empty()?"请输入十六进制数据":error);
    if (!commTransport.connected()) return notify("请先打开串口或网络连接");
    appendComm("发送",hexBytes(bytes),modbus?describeModbus(bytes,communicationTransportKind==1):"原始十六进制");
    auto result=commTransport.exchange(bytes);
    if (!result.ok) return appendComm("错误",result.error);
    if (!result.data.empty()) appendComm("接收",hexBytes(result.data),modbus?describeModbus(result.data,communicationTransportKind==1):"收到响应");
    else appendComm("接收","(超时无数据)");
}

void Hub::serverAction(Action a,int index) {
    if (a==Action::chooseDirectory) {
        Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog))) ||
            FAILED(dialog->SetOptions(FOS_FORCEFILESYSTEM|FOS_PICKFOLDERS|FOS_PATHMUSTEXIST|FOS_NOCHANGEDIR)))
            return notify("无法打开目录选择器");
        if (FAILED(dialog->Show(hwnd))) return;
        Microsoft::WRL::ComPtr<IShellItem> item;
        PWSTR path{};
        if (FAILED(dialog->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&path)))
            return notify("无法读取目录");
        serverDirectory=path;
        CoTaskMemFree(path);
        return react();
    }
    auto dir=serverDirectory;
    int port=parsePort(serverPort->value);
    if (a!=Action::startServer) {
        if (index<0 || index>=int(shown.size())) return;
        const auto& row=shown[index];
        dir=wide(row.text); port=row.format;
        if (a==Action::edit) {
            serverDirectory=dir;
            serverPort->setValue(std::to_string(port));
            serverPort->selection.set_collapse_pos(int(serverPort->value.size()));
            serverPort->draw_offset=0;
            return react();
        }
        if (a==Action::stopServer) { servers.erase(row.id); return react(); }
        if (a==Action::remove) {
            if (!servers.contains(row.id) && !db.remove(row.id)) return notify("删除失败");
            return load();
        }
        if (a==Action::copyServer || a==Action::openServer) {
            auto url=std::format("http://{}:{}/",serverAddress(),port);
            if (a==Action::copyServer) return notify(putClipboard(hwnd,CF_UNICODETEXT,url)?"已复制地址":"复制失败");
            if (INT_PTR(ShellExecuteW(hwnd,L"open",wide(url).c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32) notify("无法打开浏览器");
            return;
        }
    }
    if (dir.empty()) return notify("请先选择目录");
    if (!port) return notify("端口范围为 1 到 65535");
    auto service=std::make_unique<StaticServer>();
    auto error=service->start(dir,port);
    if (!error.empty()) return notify(error);
    auto id=db.add(Page::server,utf8(dir.wstring()),port);
    if (!id) return notify("无法保存服务记录，启动已取消");
    servers.emplace(id,std::move(service));
    insFocus()->blur();
    load();
}

void Hub::action(Action a, int i) {
    if (page==Page::ssh && (a==Action::sshConnect || a==Action::sshDisconnect || a==Action::sshSave ||
        a==Action::sshSelect || a==Action::sshCommand || a==Action::sshRefresh || a==Action::sshUpload ||
        a==Action::sshDownload || a==Action::sshOpenDirectory || a==Action::sshRemove))
        return sshAction(a,i);
    if (page==Page::communication && (a==Action::communicationMode || a==Action::communicationTransport ||
        a==Action::communicationOpen || a==Action::communicationClose || a==Action::communicationSend ||
        a==Action::communicationStart || a==Action::communicationStop || a==Action::communicationClear))
        return communicationAction(a,i);
    if (page==Page::server && (a==Action::edit || a==Action::remove || a==Action::chooseDirectory ||
        a==Action::startServer || a==Action::stopServer || a==Action::restartServer || a==Action::copyServer || a==Action::openServer))
        return serverAction(a,i);
    auto copy = [&](const std::string& text, int format = CF_UNICODETEXT) {
        notify(putClipboard(hwnd, format, text) ? "已复制到剪贴板" : "无法写入剪贴板");
    };
    auto makeNote = [&](std::string text) {
        auto id = db.add(Page::notes, text);
        if (!id || !notes.show({id, std::move(text)})) notify("便签创建失败");
    };
    switch (a) {
    case Action::viewControls:
        if (readingControls.valid()) return notify("正在读取控件…");
        automation.target=probe.target;
        automation.point=probe.point;
        automation.tree->setTree({});
        switchPage(Page::automation);
        return action(Action::refresh);
    case Action::group: developer = i != 0; return react();
    case Action::generateQr:
        qrImage = makeQr(qrText);
        qrBitmap = nullptr;
        qrMessage = qrImage.data.empty() ? "请输入有效内容，或缩短文本" : "";
        return react();
    case Action::copyText: if (!qrText.empty()) copy(qrText); return;
    case Action::copyQr: return notify(qrImage.copy(hwnd) ? "已复制二维码" : "无法复制图片");
    case Action::saveQr: {
        wchar_t path[32768] = L"二维码.png";
        OPENFILENAMEW dialog{sizeof(dialog)};
        dialog.hwndOwner=hwnd; dialog.lpstrFile=path; dialog.nMaxFile=std::size(path);
        dialog.lpstrFilter=L"PNG 图片\0*.png\0"; dialog.lpstrDefExt=L"png";
        dialog.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
        if (GetSaveFileNameW(&dialog)) notify(qrImage.save(path)?"已保存二维码":"保存失败");
        return;
    }
    case Action::openInspector: return openInspector();
    case Action::stopRecord: movie.stop(); return;
    case Action::openMovie:
        if (INT_PTR(ShellExecuteW(hwnd,L"open",movie.path.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32) notify("无法打开视频");
        return;
    case Action::closePreview: if (previewWindow) DestroyWindow(previewWindow); return;
    case Action::page: return switchPage(Page(i));
    case Action::quit: if (confirmMarkdown() && confirmMetadata()) getWindow()->close(); return;
    case Action::openImage: case Action::editMetadata: case Action::selectTag:
    case Action::cancelMetadata: case Action::saveImage: case Action::saveImageAs:
        return imageAction(a,i);
    case Action::newMd: case Action::openMd: case Action::saveMd: case Action::saveMdAs:
        markdownFile(a); return;
    case Action::minimize: getWindow()->minimize(); return;
    case Action::maximize:
        if (IsZoomed(hwnd)) getWindow()->normal();
        else getWindow()->maximize();
        return;
    case Action::hide: if (tray) ShowWindow(hwnd, SW_HIDE); else ShowWindow(hwnd, SW_MINIMIZE); return;
    case Action::capture: return capture();
    case Action::refresh:
        if (page==Page::metadata && !photo.path.empty()) return imageAction(Action::openImage,0,photo.path);
        if (page == Page::launch && !indexing.valid()) indexing = std::async(std::launch::async, programs);
        if (auto file=currentFile()) return readFile(file->path);
        if (page == Page::displays) monitors->setTree(inspectDisplays());
        if (auto tree=systemTree(page)) {
            auto& job=systemReading[page];
            if (job.valid()) return;
            auto task=[](Page selected)->Inspection {
                if (selected==Page::processTree) return inspectProcessTree();
                if (selected==Page::processes) return inspectProcesses();
                if (selected==Page::kernelHandles) return inspectKernelHandles();
                return inspectPorts();
            };
            job=std::async(std::launch::async,task,page);
            tree->setTree({});
            return load();
        }
        if (auto state=currentWindow(); state && state->target.id) {
            auto w = HWND(state->target.id);
            auto pid = DWORD(state->target.format);
            if (page == Page::automation) {
                if (readingControls.valid()) return;
                state->tree->setTree({});
                readingControls = std::async(std::launch::async,inspectAutomation,w,pid,state->point);
            } else state->tree->setTree(page == Page::probe ? inspectProbe(w,pid) : inspectWindow(w,pid));
        }
        return load();
    case Action::chooseFile: {
        wchar_t path[32768]{};
        OPENFILENAMEW dialog{sizeof(dialog)};
        dialog.hwndOwner = hwnd;
        dialog.lpstrFilter = page == Page::locks ? L"所有文件\0*.*\0" : L"程序文件\0*.exe;*.dll\0所有文件\0*.*\0";
        dialog.lpstrFile = path;
        dialog.nMaxFile = std::size(path);
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST;
        if (GetOpenFileNameW(&dialog)) readFile(path);
        else if (CommDlgExtendedError()) notify("无法打开文件选择器");
        return;
    }
    case Action::chooseWindow:
        if (page == Page::automation && readingControls.valid()) return;
        currentWindow()->point.reset();
        currentWindow()->target = {};
        currentWindow()->tree->setTree({});
        return switchPage(page);
    case Action::copy:
        if (auto tree = activeTree()) {
            auto text = tree->selection();
            if (text.empty()) return notify("请先选择节点");
            return copy(text);
        }
        break;
    case Action::clear:
        if (MessageBoxW(hwnd, L"清空所有未固定的记录？", L"ScreenTool", MB_YESNO | MB_ICONQUESTION) == IDYES) {
            db.clear(page);
            load();
        }
        return;
    case Action::all: case Action::open: case Action::completed: filter = a; return search();
    case Action::note: makeNote(recognition.text); return;
    case Action::add:
        if (page == Page::todo) {
            std::string value = field->value;
            auto begin = value.find_first_not_of(" \r\n\t");
            if (begin == value.npos) return notify("待办内容不能为空");
            value = value.substr(begin, value.find_last_not_of(" \r\n\t") - begin + 1);
            if (editing) {
                for (auto& item : items) if (item.id == editing) {
                    item.text = value;
                    if (!db.update(item)) return notify("保存失败");
                }
            } else {
                if (!db.add(page,value)) return notify("添加失败");
                if (filter == Action::completed) filter = Action::all;
            }
            editing = 0;
            setField("");
            insFocus()->focus(field.get());
        } else if (page == Page::notes) makeNote("");
        else if (page == Page::launch) {
            wchar_t path[32768]{};
            OPENFILENAMEW dialog{sizeof(dialog)};
            dialog.hwndOwner = hwnd;
            dialog.lpstrFilter = L"应用和文件\0*.*\0";
            dialog.lpstrFile = path;
            dialog.nMaxFile = std::size(path);
            dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_NODEREFERENCELINKS;
            if (!GetOpenFileNameW(&dialog)) return;
            db.add(page, utf8(path));
            setField("");
        }
        return load();
    default: break;
    }
    if (page == Page::ocr) return copy(recognition.text);
    if (i < 0 || i >= int(shown.size())) return;
    auto item = shown[i];
    if (a == Action::remove) {
        if (page == Page::notes) {
            if (MessageBoxW(hwnd, L"删除这张便签？", L"ScreenTool", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
            notes.remove(item.id);
        } else db.remove(item.id);
        if (editing == item.id) { editing = 0; setField(""); }
    } else if (a == Action::edit) {
        editing = item.id;
        setField(item.text);
        insFocus()->focus(field.get());
    } else if (a == Action::favorite) {
        if (item.id) db.remove(item.id);
        else db.add(page, item.detail);
    } else if (a == Action::mark || (page == Page::todo && a == Action::select)) {
        item.marked = !item.marked;
        db.update(item);
    } else if (page == Page::history) {
        return copy(item.format == CF_UNICODETEXT ? item.text : db.payload(item.id), item.format);
    } else if (page == Page::color) return copy(a == Action::rgb ? rgbColor(item.format) : item.text);
    else if (page == Page::notes) {
        if (!notes.show(item)) notify("无法打开便签");
        return;
    }
    else if (page == Page::pin) return pin(HWND(item.id), DWORD(item.format));
    else if (currentWindow()) {
        currentWindow()->target = item;
        insFocus()->blur();
        setField("");
        return action(Action::refresh);
    }
    else if (page == Page::launch) {
        auto path = wide(item.detail);
        if (INT_PTR(ShellExecuteW(hwnd, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
            return notify("无法打开此项目");
        return action(Action::hide);
    }
    load();
}

void Hub::key(Event* event) {
    auto k = dynamic_cast<KeyEvent*>(event);
    if (!k || !k->isKeyDown || capturing || field->text_editing) return;
    if (probing) { if (k->char_code == VK_ESCAPE) cancelProbe(); return; }
    if (pickingView && k->char_code==VK_ESCAPE) {pickingView=false; return;}
    if (page==Page::metadata && !tagEditor->text_editing) {
        if (k->ctrl && k->char_code=='O') return action(Action::openImage);
        if (selectedTag>=0) {
            if (k->ctrl && k->char_code=='S') return action(k->shift?Action::saveImageAs:Action::saveImage);
            if (k->char_code==VK_ESCAPE) return action(Action::cancelMetadata);
            return;
        }
    }
    if (page==Page::markdown && k->ctrl && !mdEditor->text_editing) {
        if (k->char_code=='S') return action(k->shift?Action::saveMdAs:Action::saveMd);
        if (k->char_code=='O') return action(Action::openMd);
        if (k->char_code=='N') return action(Action::newMd);
    }
    bool choosing = currentWindow() && !currentWindow()->target.id;
    bool navigating = page == Page::launch || page == Page::history || choosing;
    if (activeTree() && k->ctrl && k->char_code == 'C' && !insFocus()->isFocus(field.get()))
        return action(Action::copy);
    if ((choosing || activeTree()) && k->char_code == VK_F5)
        return action(Action::refresh);
    if (k->char_code == VK_ESCAPE) {
        if (editing || !field->value.empty()) { editing = 0; setField(""); search(); }
        else if (currentWindow() && currentWindow()->target.id) action(Action::chooseWindow);
        else action(Action::hide);
    } else if (k->char_code == VK_RETURN) {
        if (page == Page::todo) action(Action::add);
        else if (page == Page::qr) action(Action::generateQr);
        else if (page==Page::server && insFocus()->isFocus(serverPort.get())) action(Action::startServer);
        else if (navigating) action(Action::select, cursorRow);
    } else if (navigating && !shown.empty() &&
               (k->char_code == VK_DOWN || k->char_code == VK_UP)) {
        moveCursor(cursorRow + (k->char_code == VK_UP ? -1 : 1), true);
    }
}
}
