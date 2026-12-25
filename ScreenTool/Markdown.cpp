#include "Hub.h"
#include "Core/Canvas.h"
#include "third_party/md4c/md4c.h"
#include <algorithm>
#include <commdlg.h>
#include <fstream>

namespace tools {
namespace {
struct Document {
    struct Style { int kind; DWRITE_TEXT_RANGE range; };
    enum { heading=100, quote=110 };
    std::vector<Style> styles;
    std::vector<size_t> spans;
    std::vector<int64_t> lists;
    std::string text;
    UINT32 pos=0;
    void append(std::string_view s) {
        text.append(s);
        // DirectWrite ranges count UTF-16 code units.
        for (unsigned char c:s) if ((c&0xc0)!=0x80) pos+=1+(c>=0xf0);
    }
    void line() { if (!text.empty() && text.back()!='\n') append("\n"); }
    void begin(int kind) {
        spans.push_back(styles.size());
        styles.push_back({kind,{pos,0}});
    }
    void end() {
        auto& range=styles[spans.back()].range;
        range.length=pos-range.startPosition;
        spans.pop_back();
    }
    static int block(MD_BLOCKTYPE t,void* data,void* user) {
        auto& d=*static_cast<Document*>(user);
        switch (t) {
        case MD_BLOCK_H: d.begin(heading+static_cast<MD_BLOCK_H_DETAIL*>(data)->level); break;
        case MD_BLOCK_CODE: d.begin(MD_SPAN_CODE); break;
        case MD_BLOCK_QUOTE: d.begin(quote); d.append("│  "); break;
        case MD_BLOCK_HR: d.append("────────────────"); break;
        case MD_BLOCK_OL: d.lists.push_back(static_cast<MD_BLOCK_OL_DETAIL*>(data)->start); break;
        case MD_BLOCK_UL: d.lists.push_back(-1); break;
        case MD_BLOCK_LI: {
            d.line();
            d.append(std::string((d.lists.size()-1)*3,' '));
            auto li=static_cast<MD_BLOCK_LI_DETAIL*>(data);
            if (li->is_task) d.append(li->task_mark==' '?"☐  ":"☑  ");
            else if (d.lists.back()<0) d.append("•  ");
            else d.append(std::to_string(d.lists.back())+".  ");
            if (d.lists.back()>=0) ++d.lists.back();
            break;
        }
        case MD_BLOCK_TH: d.begin(MD_SPAN_STRONG); break;
        default: break;
        }
        return 0;
    }
    static int finish(MD_BLOCKTYPE t,void*,void* user) {
        auto& d=*static_cast<Document*>(user);
        switch (t) {
        case MD_BLOCK_H: case MD_BLOCK_QUOTE: case MD_BLOCK_CODE: d.end(); break;
        case MD_BLOCK_UL: case MD_BLOCK_OL: d.lists.pop_back(); break;
        case MD_BLOCK_TH: d.end(); [[fallthrough]];
        case MD_BLOCK_TD: d.append("   │   "); return 0;
        case MD_BLOCK_TR: case MD_BLOCK_LI: d.line(); return 0;
        case MD_BLOCK_P: case MD_BLOCK_HR: case MD_BLOCK_TABLE: break;
        default: return 0;
        }
        d.line();
        if (d.lists.empty() && !d.text.ends_with("\n\n")) d.append("\n");
        return 0;
    }
    void render(const std::string& source) {
        MD_PARSER parser{};
        parser.flags=MD_FLAG_NOHTML|MD_FLAG_TASKLISTS|MD_FLAG_TABLES|MD_FLAG_STRIKETHROUGH|MD_FLAG_PERMISSIVEAUTOLINKS;
        parser.enter_block=block; parser.leave_block=finish;
        parser.enter_span=[](MD_SPANTYPE t,void*,void* u){ static_cast<Document*>(u)->begin(t); return 0; };
        parser.leave_span=[](MD_SPANTYPE,void*,void* u){ static_cast<Document*>(u)->end(); return 0; };
        parser.text=[](MD_TEXTTYPE t,const char* s,MD_SIZE n,void* u){
            auto& d=*static_cast<Document*>(u);
            if (t==MD_TEXT_BR || t==MD_TEXT_SOFTBR) d.append("\n");
            else d.append({s,n});
            return 0;
        };
        if (md_parse(source.data(),MD_SIZE(source.size()),&parser,this)!=0) { styles.clear(); text=source; }
    }
};
}

void MarkdownPreview::setSource(const std::string& text,bool reset) {
    if (reset) scroll=0;
    if (source!=text) { source=text; formatted.Reset(); }
    invalidDraw();
}

void MarkdownPreview::prepare(Canvas* canvas,float width) {
    if (formatted && wrapWidth==width) return;
    wrapWidth=width;
    Document doc;
    doc.render(source);
    plain=std::move(doc.text);
    canvas->fontFace("sans"); canvas->fontSize(15);
    formatted.Attach(canvas->wrappedLayout(plain,width));
    if (!formatted) return;
    for (auto [kind,r]:doc.styles) {
        if (!r.length) continue;
        if (kind>Document::heading && kind<=Document::heading+6) {
            formatted->SetFontSize(30.f-2.5f*(kind-Document::heading),r);
            formatted->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD,r);
        } else if (kind==MD_SPAN_STRONG) formatted->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD,r);
        else if (kind==MD_SPAN_EM || kind==Document::quote) formatted->SetFontStyle(DWRITE_FONT_STYLE_ITALIC,r);
        else if (kind==MD_SPAN_DEL) formatted->SetStrikethrough(TRUE,r);
        else if (kind==MD_SPAN_A) formatted->SetUnderline(TRUE,r);
        else if (kind==MD_SPAN_CODE) formatted->SetFontFamilyName(L"Consolas",r);
    }
    DWRITE_TEXT_METRICS metrics{};
    formatted->GetMetrics(&metrics);
    extent=metrics.height;
}

void MarkdownPreview::draw_self(Canvas* canvas) {
    View::draw_self(canvas);
    auto r=getContentRect_baseViewRect();
    if (r.w<=0 || r.h<=0) return;
    canvas->save();
    prepare(canvas,r.w);
    canvas->intersectScissor(r.x,r.y,r.w,r.h);
    scroll=std::clamp(scroll,0.f,std::max(0.f,extent-r.h));
    canvas->fillColorByInt32(0xff1d3034);
    if (formatted) canvas->drawLayout(r.x,r.y-scroll,formatted.Get());
    if (extent>r.h) {
        auto h=std::max(12.f,r.h*r.h/extent);
        canvas->fillColorByInt32(0x55607276);
        canvas->beginPath(); canvas->roundRect(r.x+r.w-3,r.y+scroll*(r.h-h)/(extent-r.h),3,h,1.5f); canvas->fill();
    }
    canvas->restore();
}

void MarkdownPreview::onEvent(Event* e) {
    View::onEvent(e);
    if (auto wheel=dynamic_cast<WheelEvent*>(e); wheel && wheel->isBubble()) {
        scroll-=wheel->deltaY/WHEEL_DELTA*48.f;
        invalidDraw(); wheel->stopPropagation();
    }
}

bool Hub::confirmMarkdown() {
    if (!mdDirty) return true;
    auto answer=MessageBoxW(hwnd,L"保存当前 Markdown 文档的修改？",L"ScreenTool",MB_YESNOCANCEL|MB_ICONQUESTION);
    return answer==IDNO || (answer==IDYES && markdownFile(Action::saveMd));
}

bool Hub::markdownFile(Action command,std::filesystem::path path) {
    bool save=command==Action::saveMd || command==Action::saveMdAs;
    if (command==Action::saveMd) path=mdPath;
    if (path.empty() && command!=Action::newMd) {
        wchar_t name[32768]{};
        OPENFILENAMEW dialog{sizeof(dialog)};
        dialog.hwndOwner=hwnd; dialog.lpstrFile=name; dialog.nMaxFile=std::size(name);
        dialog.lpstrFilter=L"Markdown\0*.md;*.markdown;*.mdown\0文本文件\0*.txt\0";
        dialog.lpstrDefExt=L"md";
        dialog.Flags=OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
        if (!(save?GetSaveFileNameW(&dialog):GetOpenFileNameW(&dialog))) return false;
        path=name;
    }
    if (save) {
        auto temp=path.parent_path()/ (L".ScreenTool-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L".tmp");
        auto file=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (file==INVALID_HANDLE_VALUE) { notify("无法写入此目录"); return false; }
        DWORD written{};
        const auto& text=mdEditor->value;
        bool ok=(!mdBom || WriteFile(file,"\xef\xbb\xbf",3,&written,nullptr)) &&
            WriteFile(file,text.data(),DWORD(text.size()),&written,nullptr) && written==text.size();
        CloseHandle(file);
        if (!ok || !MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(temp.c_str()); notify("保存失败，请检查文件权限"); return false;
        }
    } else {
        if (!confirmMarkdown()) return false;
        std::string text;
        bool bom=false;
        if (!path.empty()) {
            std::ifstream file(path,std::ios::binary|std::ios::ate);
            auto size=file.tellg();
            if (size<0 || size>2*1024*1024) { notify("无法读取文件或文件超过 2 MB"); return false; }
            text.resize(size_t(size));
            if (!file.seekg(0).read(text.data(),size)) { notify("读取失败"); return false; }
            bom=text.starts_with("\xef\xbb\xbf");
            if (bom) text.erase(0,3);
            if (text.find('\0')!=text.npos || utf8(wide(text))!=text) { notify("请选择 UTF-8 文本文件"); return false; }
        }
        mdBom=bom;
        mdEditor->setValue(text); mdEditor->selection.set_collapse_pos(0);
        mdPreview->setSource(text,true);
    }
    mdPath=path; mdDirty=false;
    if (page==Page::markdown) react();
    return true;
}
}
