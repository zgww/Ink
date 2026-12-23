#include "Hub.h"
#include "Core/Focus.h"
#include "Core/KeyEvent.h"
#include "Core/App.h"
#include "Dialog/Toast.h"
#include "Naga/Utf8Util.h"
#include <commctrl.h>
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <format>
#include <algorithm>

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
    auto self = pinRef(this);
    field->onValueChanged = CLOSURE([self](EditText*) { if (self->page != Page::todo) self->search(); });
    switchPage(Page::todo);
    if (!SetWindowSubclass(hwnd, hook, 1, DWORD_PTR(this))) return false;
    timer = mkTimerInterval(CLOSURE([self] { self->tick(); }), 100);
    return true;
}

void Hub::attachDesktop() {
    addTray();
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

void Hub::addTray() {
    NOTIFYICONDATAW n{sizeof(n)};
    n.hWnd = hwnd; n.uID = 1; n.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    n.uCallbackMessage = trayEvent;
    n.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101));
    wcscpy_s(n.szTip, L"ScreenTool");
    tray = Shell_NotifyIconW(NIM_ADD, &n);
}

void Hub::trayMenu() {
    auto menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, L"打开 ScreenTool");
    AppendMenuW(menu, MF_STRING, 2, L"OCR 截图");
    AppendMenuW(menu, MF_STRING, 3, L"屏幕取色");
    AppendMenuW(menu, MF_STRING, 4, L"新建便签");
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
    if (msg == taskbar) self->addTray();
    switch (msg) {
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
    for (auto state : {&dependencies, &structure, &resources, &locks}) {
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

TreePanel* Hub::activeTree() {
    if (auto file = currentFile()) return file->tree.get();
    if (page == Page::displays) return monitors.get();
    if (page == Page::errors) return errors.get();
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
    developer = currentFile() || currentWindow() || page == Page::errors || page == Page::inspector || page == Page::pin;
    if (page == Page::displays) monitors->setTree(inspectDisplays());
    auto tree = activeTree();
    setField(page == Page::errors ? errorQuery : page == Page::qr ? qrText : tree ? tree->query : currentWindow() ? currentWindow()->query : "");
    field->setVisible(page == Page::todo || page == Page::history || page == Page::launch || page == Page::pin);
    field->placeholder = page == Page::todo ? "添加待办事项" : page == Page::launch ? "搜索应用或收藏的文件" :
        page == Page::pin ? "搜索窗口" : "搜索剪贴板";
    load();
}

void Hub::load() {
    if (activeTree() || page==Page::qr || page==Page::record || page==Page::live || page==Page::inspector) items.clear();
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

void Hub::action(Action a, int i) {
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
    case Action::quit: getWindow()->close(); return;
    case Action::minimize: getWindow()->minimize(); return;
    case Action::maximize:
        if (IsZoomed(hwnd)) getWindow()->normal();
        else getWindow()->maximize();
        return;
    case Action::hide: if (tray) ShowWindow(hwnd, SW_HIDE); else ShowWindow(hwnd, SW_MINIMIZE); return;
    case Action::capture: return capture();
    case Action::refresh:
        if (page == Page::launch && !indexing.valid()) indexing = std::async(std::launch::async, programs);
        if (auto file=currentFile()) return readFile(file->path);
        if (page == Page::displays) monitors->setTree(inspectDisplays());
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
        else if (navigating) action(Action::select, cursorRow);
    } else if (navigating && !shown.empty() &&
               (k->char_code == VK_DOWN || k->char_code == VK_UP)) {
        moveCursor(cursorRow + (k->char_code == VK_UP ? -1 : 1), true);
    }
}
}
