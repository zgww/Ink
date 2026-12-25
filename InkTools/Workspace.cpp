#include "Workspace.h"
#include "Core/App.h"
#include <commctrl.h>
#include <commdlg.h>
#include <fstream>
#include <shobjidl.h>
#include <wrl/client.h>

namespace studio {
void box(Canvas* c, float x, float y, float w, float h, int color, float radius) {
    if (w <= 0 || h <= 0) return;
    c->beginPath();
    if (radius)
        c->roundRect(x, y, w, h, radius);
    else
        c->rect(x, y, w, h);
    c->fillColorByInt32(color);
    c->fill();
}
void line(Canvas* c, float x, float y, float xx, float yy, int color, float width) {
    c->beginPath();
    c->moveTo(x, y);
    c->lineTo(xx, yy);
    c->strokeWidth(width);
    c->strokeColorByInt32(color);
    c->stroke();
}
void label(Canvas* c, float x, float y, const string& text, int color, float size, float limit, bool mono) {
    if (text.empty() || limit < 0) return;
    if (limit) {
        c->save();
        c->intersectScissor(x, y - size, limit, size * 2);
    }
    c->fontFace(mono ? "Consolas" : "sans");
    c->fontSize(size);
    c->fillColorByInt32(color);
    c->textAlign(CANVAS_ALIGN_LEFT | CANVAS_ALIGN_MIDDLE);
    c->text(x, y, text.c_str());
    if (limit) c->restore();
}
void place(View* v, float x, float y, float w, float h) {
    v->frame.x = x;
    v->frame.y = y;
    v->frame.setTight(std::max(1.f, w), std::max(1.f, h));
    v->layout(&v->frame);
}
string read(const Path& path, size_t max) {
    auto size = fs::file_size(path);
    require(size <= max, format("文件超过 {} KB", max / 1024));
    std::ifstream f(path, std::ios::binary);
    string text(size, '\0');
    require(bool(f.read(text.data(), size)), "读取失败");
    require(
        text.find('\0') == text.npos &&
            (!size || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), int(size), nullptr, 0)),
        "仅支持 UTF-8 文本");
    return text;
}
void write(const Path& path, const string& text) {
    auto tmp = path;
    tmp += L".ink-" + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    auto h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    require(h != INVALID_HANDLE_VALUE, "创建临时文件失败，请检查目录权限");
    DWORD n{};
    bool ok = text.size() <= MAXDWORD && WriteFile(h, text.data(), DWORD(text.size()), &n, nullptr) &&
              n == text.size() && FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        throw std::runtime_error("无法保存，请检查磁盘空间和文件权限");
    }
}
void set(EditText* e, const string& value, bool select) {
    e->setValue(value);
    e->selection.set_collapse_pos(0);
    if (select) {
        e->selection.set_end(INT_MAX);
        insFocus()->focus(e);
    }
}
Workspace::Workspace(string name, int color) : title(std::move(name)), accent(color) {
    backgroundColor = fog;
    needClip = true;
}
void Workspace::tool(string text, Action action, bool primary) {
    float x = tools.empty() ? 204 : tools.back().x + tools.back().w + 5;
    float w = 24;
    for (wchar_t ch : to_hstring(text))
        w += ch < 128 ? 8.f : 14.f;
    tools.push_back({text, std::move(action), x, w, primary});
}
int Workspace::hit(float x, float y) const {
    if (y >= 12 && y < 48)
        for (int i = 0; i < int(tools.size()); ++i)
            if (x >= tools[i].x && x < tools[i].x + tools[i].w) return i;
    return -1;
}
void Workspace::notice(string text, bool error) {
    status = std::move(text);
    failed = error;
    invalidDraw();
}
void Workspace::run(Action action) {
    try {
        action();
    } catch (const winrt::hresult_error& e) {
        notice(to_string(e.message()), true);
    } catch (const fs::filesystem_error&) {
        notice("无法访问文件或目录", true);
    } catch (const std::exception& e) {
        notice(e.what(), true);
    }
    updateTitle();
    invalidDraw();
}
bool Workspace::discard() {
    return !dirty || MessageBoxW(hwnd(), L"放弃未保存的修改？", to_hstring(title).c_str(),
                                 MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) == IDYES;
}
Path Workspace::choose(const wchar_t* ext, bool save) {
    wchar_t path[32768]{};
    std::wstring filter;
    if (*ext) {
        filter = std::wstring(L"*.") + ext;
        filter += L'\0';
        filter += L"*.";
        filter += ext;
        filter += L'\0';
    }
    filter += L"所有文件";
    filter += L'\0';
    filter += L"*.*";
    filter += L'\0';
    OPENFILENAMEW d{sizeof(d)};
    d.hwndOwner = hwnd();
    d.lpstrFilter = filter.c_str();
    d.lpstrDefExt = ext;
    d.nMaxFile = DWORD(std::size(path));
    d.lpstrFile = path;
    d.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    return (save ? GetSaveFileNameW(&d) : GetOpenFileNameW(&d)) ? Path(path) : Path{};
}
Path Workspace::folder() {
    Microsoft::WRL::ComPtr<IFileOpenDialog> d;
    winrt::check_hresult(
        CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)));
    d->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR);
    if (FAILED(d->Show(hwnd()))) return {};
    Microsoft::WRL::ComPtr<IShellItem> item;
    winrt::check_hresult(d->GetResult(&item));
    PWSTR name{};
    winrt::check_hresult(item->GetDisplayName(SIGDN_FILESYSPATH, &name));
    Path result(name);
    CoTaskMemFree(name);
    return result;
}
void Workspace::browse() {
    auto p = choose();
    if (!p.empty() && discard()) open(p);
}
void Workspace::updateTitle() {
    if (getWindow())
        getWindow()->setTitle(
            ((dirty ? "* " : string{}) + title + (file.empty() ? "" : "   —   " + utf(file))).c_str());
}
void Workspace::layoutContent(Frame* f) {
    W = f->width;
    H = f->height - footer;
    arrange();
}
void Workspace::draw_self(Canvas* c) {
    View::draw_self(c);
    if (W < 100 || H < 100) return;
    c->save();
    c->intersectScissor(0, top, W, H - top);
    paint(c);
    c->restore();
    box(c, 0, 0, W, top, paper);
    box(c, 0, top - 1, W, 1, edge);
    box(c, 16, 15, 30, 30, accent, 8);
    for (int i = 0; i < 3; ++i)
        line(c, 23 + i * 5.f, 35, 28 + i * 5.f, 25, paper, 2.4f);
    label(c, 56, 30, title, ink, title.size() > 15 ? 14 : 16, 146);
    for (int i = 0; i < int(tools.size()); ++i) {
        auto& t = tools[i];
        bool over = i == hoverTool;
        box(c, t.x, 13, t.w, 34, t.primary ? (over ? ink : accent) : (over ? sky : fog), 6);
        label(c, t.x + 12, 30, t.title, t.primary ? paper : ink, 14);
    }
    box(c, 0, H, W, footer, 0xff1d2c42);
    label(c, 15, H + 15, (dirty ? "●  未保存    " : string{}) + status, failed ? 0xffffa5a8 : 0xffe3ebf9, 13,
          W - 320);
    label(c, W - 285, H + 15, info, 0xffb5cde8, 13, 276);
}
void Workspace::onEvent(Event* e) {
    auto m = dynamic_cast<MouseEvent*>(e);
    if (!m || m->isCapture || m->target != this) return;
    float x = m->clientX, y = m->clientY;
    int i = hit(x, y);
    if (hoverTool != i) {
        hoverTool = i;
        invalidDraw();
    }
    if (m->isMouseDown) {
        insFocus()->blur();
        if (i >= 0 && m->button == 0) {
            run(tools[i].run);
            return;
        }
        if (y < top || y >= H) return;
    }
    if ((m->isMouseMove || m->isMouseUp) && y < top && GetCapture() != hwnd()) return;
    if (m->isMouseMove) {
        if (GetCapture() == hwnd()) {
            mouse(*m, x, y);
            invalidDraw();
        }
        return;
    }
    run([&] { mouse(*m, x, y); });
}
namespace {
LRESULT CALLBACK hook(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    auto& a = *reinterpret_cast<Workspace*>(data);
    if (msg == WM_GETMINMAXINFO) {
        reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {990, 580};
        return 0;
    }
    if (msg == WM_KEYDOWN) {
        bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
        auto e = dynamic_cast<EditText*>(insFocus()->getFocusNode());
        if (!e || !e->text_editing) {
            if (ctrl && w == 'O') {
                a.run([&] { a.browse(); });
                return 0;
            }
            if (ctrl && w == 'S') {
                a.run([&] { a.save(shift); });
                return 0;
            }
            bool handled = true;
            try {
                handled = a.key(int(w), ctrl, shift);
            } catch (const std::exception& err) {
                a.notice(err.what(), true);
            } catch (...) {
                a.notice("操作失败", true);
            }
            if (handled) {
                a.updateTitle();
                a.invalidDraw();
                return 0;
            }
        }
    }
    if (msg == WM_CAPTURECHANGED || msg == WM_CANCELMODE) a.endDrag();
    if (msg == WM_CLOSE && (!a.canClose() || !a.discard())) return 0;
    if (msg == WM_DESTROY) {
        insFocus()->blur();
        a.cleanup();
        RemoveWindowSubclass(h, hook, id);
    }
    return DefSubclassProc(h, msg, w, l);
}
} // namespace
Ref<Window> mount(Ref<Workspace> app, const vector<Path>& args) {
    auto w = gc::make<Window>();
    w->setRootView(app.get());
    w->showFps = false;
    w->setSize(1190, 768);
    app->updateTitle();
    require(SetWindowSubclass(HWND(w->id), hook, 1, DWORD_PTR(app.get())), "窗口初始化失败");
    if (args.empty()) app->run([&] { app->start(); });
    for (auto& p : args)
        app->run([&] { app->open(fs::absolute(p)); });
    return w;
}
} // namespace studio
