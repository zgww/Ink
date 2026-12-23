#include "Hub.h"
#include "View/TextView.h"
#include "View/ImageView.h"
#include "View/Switch.h"
#include "Naga/Utf8Util.h"
#include <cstring>
#include <format>

namespace tools {
namespace {
constexpr int ink = 0xff1d3034, muted = 0xff607276, accent = 0xff087966, bg = 0xfff3f6f6;
constexpr int white = 0xffffffff, mint = 0xffdcf2ed, rule = 0xffe4ebea, selected = 0xffedf8f5;
// Lucide 0.468.0 atlas: 48px cells in four colors, see LICENSE-Lucide.txt.
enum Glyph { tasks, sticky, scan, pipette, clipboard, pinIcon, rocket, logo, plus, trash, check, duplicate,
             star, refresh, pencil, square, checked, unpin, complete, folder, power, inbox, closeIcon,
             launch, searchIcon, arrow, image, file, paste, save, count };
enum ExtraGlyph { minus = count, monitorIcon, video, mini, qrIcon, crosshair, network, boxes, alert,
                  fileLock, bug, stopIcon, scanQr, glyphCount };
constexpr struct { Page page; int glyph; const char* title; } pages[] = {
    {Page::todo, tasks, "待办事项"}, {Page::notes, sticky, "桌面便签"}, {Page::ocr, scan, "OCR 截图"},
    {Page::color, pipette, "屏幕取色"}, {Page::history, clipboard, "剪贴板历史"},
    {Page::launch, rocket, "快捷启动"}, {Page::qr,qrIcon,"二维码工具"}, {Page::record,video,"屏幕录制"},
    {Page::live,mini,"实时区域预览"}, {Page::displays,monitorIcon,"显示器信息"},
    {Page::pin, pinIcon, "窗口置顶"}, {Page::handles, duplicate, "窗口句柄"}, {Page::probe,crosshair,"窗口探针"},
    {Page::automation,network,"UI Automation"}, {Page::dependencies, file, "DLL 依赖"}, {Page::pe, folder, "PE 结构"},
    {Page::resources,boxes,"PE 资源"}, {Page::locks,fileLock,"文件占用查询"}, {Page::errors,alert,"错误码查询"},
    {Page::inspector,bug,"Ink 调试器"}
};

}

Ref<Image> IconAtlas::get(int glyph, int tone) {
    constexpr int side = 48, stride = side * 4, tones = 4;
    if (glyph < 0 || glyph >= glyphCount || tone < 0 || tone >= tones) return nullptr;
    const int key = tone * glyphCount + glyph;
    if (auto cached = images.get(key)) return cached;
    auto module = GetModuleHandleW(nullptr);
    int columns = glyph > minus ? glyphCount-monitorIcon : int(count);
    auto resource = FindResourceW(module, MAKEINTRESOURCEW(glyph > minus ? 103 : 102), RT_RCDATA);
    if (!resource || SizeofResource(module,resource) != columns * stride * side * tones) return nullptr;
    auto pixels = static_cast<const unsigned char*>(LockResource(LoadResource(module,resource)));
    if (!pixels) return nullptr;
    unsigned char tile[side * stride];
    std::memset(tile, 0, sizeof(tile));
    if (glyph == minus) {
        const auto* source = pixels + ((tone * side + 24) * count + plus) * stride + 24 * 4;
        for (int y = 22; y <= 25; ++y) {
            int left = y == 22 || y == 25 ? 10 : 8;
            int right = y == 22 || y == 25 ? 37 : 39;
            for (int x = left; x <= right; ++x) {
                std::memcpy(tile + y * stride + x * 4, source, 4);
            }
        }
    } else {
        int col = glyph > minus ? glyph-monitorIcon : glyph;
        for (int y = 0; y < side; ++y)
            std::memcpy(tile + y * stride, pixels + ((tone * side + y) * columns + col) * stride, stride);
    }
    auto bitmap = canvas->createImageRGBA(side,side,tile);
    if (bitmap) images.set(key,bitmap);
    return bitmap;
}

namespace {

void grow(ViewBase* view) {
    if (!view->getLayoutCellByType<LayoutLinearCell>())
        view->gocLayoutCells()->push(gc::make<LayoutLinearCell>().get());
}

void spacer(Node* parent) {
    Node& o = *parent;
    RN(View, "spacer") {
        grow(&o);
    } REND;
}

ImageView* icon(Node* parent, IconAtlas* atlas, int glyph, int tone, float size) {
    ImageView* result = nullptr;
    Node& o = *parent;
    RN(ImageView, "glyph") {
        result = &o;
        o._img = atlas->get(glyph,tone);
        o.setImageMode(ImageMode_Contain);
        o.width = o.height = size;
    } REND;
    return result;
}

TextView* label(Node* parent, const std::string& value, float size = 14, int color = ink, const char* key = "label") {
    TextView* result = nullptr;
    Node& o = *parent;
    RN(TextView, key) {
        result = &o;
        o.setText(value);
        o.setFontSize(size);
        o.color = color;
        o.needClip = true;
    } REND;
    return result;
}

// Button supplies focus-independent click and hover dispatch. Keep the icon and
// caption in its child tree so layout and text measurement stay with ink.
class ToolButton final : public Button {
public:
    Ref<IconAtlas> atlas{this};
    int glyph = -1, tone = 0, swatch = 0;
    bool expandable = false;
    std::string detail;
    void react() override {
        startInnerReact();
        auto& o = *this;
        backgroundColor = hover ? hoverBg : normalBg;
        if (swatch) {
            RN(View, "swatch") {
                o.width = o.height = 30;
                o.radius.setAll(6);
                o.backgroundColor = swatch;
                o.margin.right = 12;
            } REND;
        } else if (glyph >= 0) {
            auto glyphView = icon(&o,atlas.get(),glyph,hover && glyph == trash ? 3 : tone,iconSize);
            glyphView->margin.right = label.empty() ? 0 : expandable ? 15 : 8;
        }
        if (!label.empty()) {
            auto caption = tools::label(&o,label,fontSize,labelColor);
            if (expandable) grow(caption);
        }
        if (!detail.empty()) tools::label(&o,detail,14,muted,"detail")->margin.left = 10;
        endInnerReact();
    }
};

std::string preview(const std::string& text) {
    auto s = text.substr(0, Utf8Util_numCharLen(text.c_str(),130));
    if (s.size() < text.size()) s += "…";
    for (auto& c : s) if (c == '\r' || c == '\n' || c == '\t') c = ' ';
    return s;
}
}

void NoteView::react() {
    if (!icons) {
        icons = gc::make<IconAtlas>();
        icons->canvas = getWindow()->canvas;
    }
    bool pinned = topmost(hwnd);
    startInnerReact();
    auto& o = *this;
    o.column().aiMaxOrStretch();
    backgroundColor = 0xfffff6c7;
    RN(LayoutLinear, "title") {
        o.row().aic();
        o.height = float(getWindow()->borderlessTitleHeight);
        o.padding = mkInset(0, 7, 0, 14);
        o.backgroundColor = 0xffffec99;
        auto title = pinRef(label(&o, "桌面便签", 13, 0xff645528));
        grow(title.get());
        for (bool pin : {true, false}) {
            RN(ToolButton, pin ? "pin" : "close") {
                o.atlas = icons;
                o.label.clear();
                o.name = pin ? (pinned ? "取消置顶" : "置顶") : "关闭";
                o.glyph = pin ? (pinned ? unpin : pinIcon) : closeIcon;
                o.tone = pin && pinned ? 1 : 0;
                o.normalBg = pin && pinned ? mint : 0;
                o.hoverBg = pin ? 0x23000000 : 0xffffcebc;
                o.width = 32;
                o.height = 28;
                o.iconSize = 16;
                o.padding.setAll(0);
                o.hitTestType = "nochildren";
                o.cbOnHoverChanged = CLOSURE([title, button = pinRef(&o)] {
                    title->setText(button->hover ? button->name : "桌面便签");
                });
                o.onClick = CLOSURE([self = pinRef(this), pin](MouseEvent* e) {
                    if (e->button != 0) return;
                    e->stopPropagation();
                    if (pin) self->togglePin();
                    else SendMessageW(self->hwnd, WM_CLOSE, 0, 0);
                });
            } REND;
        }
    } REND;
    RN(TextArea, "content") {
        if (o.created) {
            editor = pinRef(&o);
            grow(&o);
            o.padding = mkInset(10, 14, 12, 14);
            o.backgroundColor = 0;
            o.color = o.caret_color = 0xff343120;
            o.font_size = 17;
            o.placeholder = "写点什么…";
            o.placeholder_color = 0xff897e4f;
            o.setValue(item.text);
            o.onValueChanged = CLOSURE([window = hwnd](EditText*) { SetTimer(window, 1, 300, nullptr); });
        }
    } REND;
    endInnerReact();
    invalidLayout();
}

Button* Hub::button(Node* parent, int glyph, const std::string& caption, Action a, int index,
                    bool primary, const std::string& tip) {
    ToolButton* result = nullptr;
    Node& o = *parent;
    auto key = std::format("button:{}:{}",int(a),a == Action::page || a == Action::group ? index : 0);
    bool nav = a == Action::page;
    bool row = a == Action::select;
    bool marked = (a == Action::mark && shown[index].marked) || (a == Action::favorite && shown[index].id);
    bool active = (nav && index == int(page)) || marked || a == filter || (a == Action::group && index == int(developer));
    RN(ToolButton, key) {
        result = &o;
        o.atlas = icons;
        o.glyph = glyph;
        o.iconSize = nav || row ? 19 : 17;
        o.tone = primary ? 2 : active || (row && shown[index].marked) ? 1 : 0;
        o.label = caption;
        o.labelColor = primary ? white : active ? accent : row && page == Page::todo && shown[index].marked ? muted : ink;
        o.fontSize = row || nav ? 15 : 14;
        o.normalBg = primary ? accent : active ? mint : row || nav || caption.empty() ? 0 : bg;
        o.hoverBg = primary ? 0xff056653 : active ? mint : 0xffe5eeed;
        o.width = caption.empty() ? 34 : NAN_F;
        o.height = nav ? 35 : row ? 46 : caption.empty() ? 34 : 38;
        o.padding.setAxis(0, caption.empty() ? 0 : 12);
        o.hitTestType = "nochildren";
        o.name = tip.empty() ? caption : tip;
        o.expandable = row;
        if (nav || row) o.jcs();
        if (row) {
            grow(&o);
            o.swatch = page == Page::color ? int(0xff000000 | shown[index].format) : 0;
            o.detail = page == Page::color ? rgbColor(shown[index].format) : "";
        }
        auto self = pinRef(this);
        auto current = pinRef(&o);
        o.onClick = CLOSURE([self,a,index](MouseEvent* e) {
            if (e->button == 0) { e->stopPropagation(); self->action(a,index); }
        });
        if (a == Action::probe) probeButton = current;
        if (!tip.empty()) o.cbOnHoverChanged = CLOSURE([self,current] {
            self->hoverTip = current->hover ? current->name : "";
            self->tipAt = time_unixMs() + 500;
        });
    } REND;
    return result;
}

void Hub::sidebar(LayoutLinear* nav) {
    nav->column().aiMaxOrStretch();
    nav->width = 194;
    nav->backgroundColor = bg;
    nav->border.r.set(1,rule);
    nav->padding = mkInset(0,12,17,12);
    Node& o = *nav;
    RN(LayoutLinear) {
        o.height = 60;
        o.padding.left = 7;
        RN(LayoutLinear) {
            o.jcc();
            o.width = o.height = 32;
            o.backgroundColor = accent;
            o.radius.setAll(7);
            icon(&o,icons.get(),logo,2,22);
        } REND;
        label(&o,"ScreenTool",19)->margin.left = 10;
    } REND;
    RN(LayoutLinear,"groups") {
        o.height = 32;
        o.margin.bottom = 8;
        for (int i=0;i<2;++i) {
            auto tab = button(&o,-1,i ? "开发" : "常用",Action::group,i);
            tab->height = 32;
            grow(tab);
        }
    } REND;
    for (size_t i=0;i<std::size(pages);++i) {
        if ((i >= 10) != developer) continue;
        auto entry = pages[i];
        button(&o,entry.glyph,entry.title,Action::page,int(entry.page))->margin.bottom = 3;
    }
    spacer(&o);
    RN(LayoutLinear,"footer") {
        o.border.t.set(1,rule);
        o.padding.top = 12;
        button(&o,power,"",Action::quit,0,false,"退出 ScreenTool");
        button(&o,inbox,"收起到托盘",Action::hide);
    } REND;
}

void Hub::windowBar(LayoutLinear* body) {
    Node& o = *body;
    RN(LayoutLinear,"windowBar") {
        o.height = 38;
        // The page body keeps a 30px right gutter; the custom title bar spans
        // to the window edge so its controls sit flush with the frame.
        o.margin.right = -30;
        o.padding.left = 10;
        o.border.b.set(1,rule);
        label(&o,"ScreenTool",14,muted,"windowTitle");
        spacer(&o);
        button(&o,minus,"",Action::minimize,0,false,"最小化");
        button(&o,square,"",Action::maximize,0,false,"最大化");
        button(&o,closeIcon,"",Action::quit,0,false,"关闭");
    } REND;
}

void Hub::inputBar(LayoutLinear* body, int glyph, const std::string& caption, Action action,
                   int width, bool visible, const std::string& tip) {
    Node& o = *body;
    RN(LayoutLinear,"input") {
        o.visible = visible;
        o.height = 40;
        o.margin.top = 9;
        o.margin.bottom = visible ? 14 : 22;
        field->visible = visible;
        field->height = 40;
        grow(field.get());
        o.placeKid(field.get());
        if (glyph >= 0) {
            auto command = button(&o,glyph,caption,action,0,true,tip);
            command->margin.left = 12;
            command->height = 40;
            command->width = width;
        }
    } REND;
}

void Hub::todoPage(LayoutLinear* body) {
    Node& o = *body;
    RN(LayoutLinear,"header") {
        o.height = 82;
        label(&o,"待办事项",22);
        spacer(&o);
        auto done = std::count_if(items.begin(),items.end(),[](auto& item) { return item.marked; });
        label(&o,std::format("已完成  {} / {}",done,items.size()),14,muted,"progress");
    } REND;
    inputBar(body,editing ? save : plus,editing ? "保存" : "添加",Action::add,106,true);
    RN(LayoutLinear,"filters") {
        o.height = 45;
        for (auto a : {Action::all,Action::open,Action::completed}) {
            auto tab = button(&o,-1,a == Action::all ? "全部" : a == Action::open ? "进行中" : "已完成",a);
            tab->width = 74;
            tab->height = 34;
            tab->margin.right = 4;
            if (a != filter) tab->setNormalBg(0);
        }
    } REND;
    listResults(body,"暂无待办事项",tasks,!shown.empty(),false,[this](LayoutLinear* content) {
        Node& o = *content;
        for (int i = 0; i < int(shown.size()); ++i) {
            RN(LayoutLinear,i) { todoRow(&o,i); } REND;
        }
    });
}

void Hub::notesPage(LayoutLinear* body) {
    Node& o = *body;
    RN(LayoutLinear,"header") {
        o.height = 82;
        label(&o,"桌面便签",22);
        spacer(&o);
        button(&o,plus,"新建便签",Action::add,0,true);
    } REND;
    inputBar(body,-1,"",Action::add,0,false);
    listResults(body,"暂无便签",sticky,!shown.empty(),false,[this](LayoutLinear* content) {
        Node& o = *content;
        for (int i = 0; i < int(shown.size()); ++i) {
            RN(LayoutLinear,i) { notesRow(&o,i); } REND;
        }
    });
}

void Hub::ocrPage(LayoutLinear* body) {
    Node& o = *body;
    RN(LayoutLinear,"header") {
        o.height = 82;
        label(&o,"OCR 截图",22);
        spacer(&o);
        if (!recognition.text.empty()) {
            button(&o,sticky,"转为便签",Action::note)->margin.right = 10;
            button(&o,duplicate,"复制文字",Action::copy)->margin.right = 10;
        }
        button(&o,scan,ocr.valid() ? "识别中" : "框选识别",Action::capture,0,true);
    } REND;
    inputBar(body,-1,"",Action::add,0,false);
    listResults(body,recognition.error.empty() ? (ocr.valid() ? "正在识别…" : "暂无识别结果") : recognition.error,
                scan,!recognition.text.empty(),false,[this](LayoutLinear* content) {
        auto text = recognition.text;
        std::erase(text,'\r');
        auto result = label(content,text,16,ink,"recognition");
        result->setWrap(true);
        result->setLineHeight(1.8f);
        result->padding = mkInset(16,14,16,0);
    });
}

void Hub::colorPage(LayoutLinear* body) {
    Node& o = *body;
    RN(LayoutLinear,"header") {
        o.height = 82;
        label(&o,"屏幕取色",22);
        spacer(&o);
        if (!items.empty()) button(&o,trash,"",Action::clear,0,false,"清空未固定颜色")->margin.right = 8;
        button(&o,pipette,"开始取色",Action::capture,0,true);
    } REND;
    inputBar(body,-1,"",Action::add,0,false);
    listResults(body,"暂无取色记录",pipette,!shown.empty(),false,[this](LayoutLinear* content) {
        Node& o = *content;
        for (int i = 0; i < int(shown.size()); ++i) {
            RN(LayoutLinear,i) { colorRow(&o,i); } REND;
        }
    });
}

void Hub::historyPage(LayoutLinear* body) {
    Node& o = *body;
    RN(LayoutLinear,"header") {
        o.height = 82;
        label(&o,"剪贴板历史",22);
        spacer(&o);
        label(&o,listening ? "正在记录" : "记录已关闭",14,muted,"status")->margin.right = 10;
        RN(Switch,"toggle") {
            o.width = 42;
            o.height = 23;
            o.trackOnColor = accent;
            o.trackOffColor = 0xff9aa9ac;
            o.checked = listening;
            o.backgroundColor = listening ? accent : o.trackOffColor;
            o.onCheckedChanged = CLOSURE([self=pinRef(this)](Switch* s) { self->record(s->checked); });
        } REND;
    } REND;
    inputBar(body,trash,"清空",Action::clear,106,true,"保留固定项");
    listResults(body,"暂无剪贴板记录",clipboard,!shown.empty(),true,[this](LayoutLinear* content) {
        Node& o = *content;
        for (int i = 0; i < int(shown.size()); ++i) {
            RN(LayoutLinear,i) { historyRow(&o,i); } REND;
        }
    });
}

void Hub::pinPage(LayoutLinear* body) {
    Node& o = *body;
    RN(LayoutLinear,"header") {
        o.height = 82;
        label(&o,"窗口置顶",22);
        spacer(&o);
    } REND;
    inputBar(body,refresh,"",Action::refresh,36,true,"刷新窗口");
    listResults(body,"暂无匹配窗口",pinIcon,!shown.empty(),true,[this](LayoutLinear* content) {
        Node& o = *content;
        for (int i = 0; i < int(shown.size()); ++i) {
            RN(LayoutLinear,i) { pinRow(&o,i); } REND;
        }
    });
}

void Hub::launchPage(LayoutLinear* body) {
    Node& o = *body;
    RN(LayoutLinear,"header") {
        o.height = 82;
        label(&o,"快捷启动",22);
        spacer(&o);
        button(&o,refresh,"",Action::refresh,0,false,"刷新应用");
    } REND;
    inputBar(body,plus,"添加文件",Action::add,106,true);
    listResults(body,indexing.valid() ? "正在读取应用…" : "暂无匹配应用",rocket,!shown.empty(),true,[this](LayoutLinear* content) {
        Node& o = *content;
        for (int i = 0; i < int(shown.size()); ++i) {
            RN(LayoutLinear,i) { launchRow(&o,i); } REND;
        }
    });
}

void Hub::filePage(LayoutLinear* body, FilePage& state, const char* title, int glyph) {
    const bool busy = state.parsing.valid();
    auto tree = state.tree.get();
    Node& o = *body;
    RN(LayoutLinear,"header") {
        o.height = 82;
        label(&o,title,22);
        spacer(&o);
        if (!state.path.empty() && !busy)
            button(&o,refresh,"",Action::refresh,0,false,"重新读取文件")->margin.right = 8;
        if (!busy) button(&o,folder,page == Page::locks ? "选择文件" : "选择 EXE / DLL",Action::chooseFile,0,true);
    } REND;
    if (tree->hasTree() && !busy) return treeResults(body,tree);
    inputBar(body,-1,"",Action::add,0,false);
    auto message = busy ? "正在查询…" : tree->error.empty() ? (page == Page::locks ? "尚未选择文件" : "尚未选择 EXE 或 DLL") : tree->error;
    listResults(body,message,glyph,false,false,[](LayoutLinear*) {});
}

void Hub::handlesPage(LayoutLinear* body) {
    auto state = currentWindow();
    bool busy = page == Page::automation && readingControls.valid();
    Node& o = *body;
    RN(LayoutLinear,"header") {
        o.height = 82;
        label(&o,page == Page::probe ? "窗口探针" : page == Page::automation ? "UI Automation" : "窗口句柄 (HWND)",22);
        spacer(&o);
        if (!busy && (page==Page::probe || page==Page::automation))
            button(&o,crosshair,"拖动准星",Action::probe,0,true)->margin.right=8;
        if (page==Page::probe && state->tree->hasTree())
            button(&o,network,"查看控件",Action::viewControls)->margin.right=8;
        if (!busy && state->target.id) button(&o,duplicate,"重新选择",Action::chooseWindow)->margin.right = 8;
        if (!busy && page==Page::probe && state->target.id) button(&o,refresh,"",Action::refresh,0,false,"刷新窗口");
        else if (!busy) button(&o,refresh,"刷新窗口",Action::refresh,0,false);
    } REND;
    if (state->target.id) {
        if (state->tree->hasTree()) return treeResults(body,state->tree.get());
        inputBar(body,-1,"",Action::add,0,false);
        return listResults(body,busy ? "正在读取控件…" : state->tree->error,duplicate,false,false,[](LayoutLinear*) {});
    }
    field->placeholder = "搜索窗口标题、类名或 HWND";
    inputBar(body,-1,"",Action::add,0,true);
    listResults(body,"暂无匹配窗口",duplicate,!shown.empty(),true,[this](LayoutLinear* content) {
        Node& o = *content;
        for (int i = 0; i < int(shown.size()); ++i) {
            RN(LayoutLinear,i) {
                o.height = 50;
                o.border.b.set(1,rule);
                o.backgroundColor = cursorRow == i ? selected : 0;
                o.padding.right = 12;
                button(&o,duplicate,preview(shown[i].text),Action::select,i);
            } REND;
        }
    });
}

void Hub::diagnosticsPage(LayoutLinear* body) {
    Node& o = *body;
    bool display = page == Page::displays;
    RN(LayoutLinear,"header") {
        o.height = 82;
        label(&o,display ? "显示器信息" : "Windows 错误码查询",22);
        spacer(&o);
        if (display) button(&o,refresh,"刷新",Action::refresh);
    } REND;
    auto tree = activeTree();
    if (tree->hasTree()) return treeResults(body,tree);
    field->placeholder = "错误码，如 5、0x80070005 或 -2147024891";
    inputBar(body,-1,"",Action::add,0,!display);
    listResults(body,tree->error,display?monitorIcon:alert,false,false,[](LayoutLinear*){});
}

void Hub::qrPage(LayoutLinear* body) {
    Node& o = *body;
    RN(LayoutLinear,"header") {
        o.height = 82;
        label(&o,"二维码工具",22);
        spacer(&o);
        if (!qrText.empty()) button(&o,duplicate,"复制文本",Action::copyText)->margin.right=8;
        button(&o,scanQr,"截图识别",Action::capture);
    } REND;
    field->placeholder = "文本或网址";
    inputBar(body,qrIcon,"生成",Action::generateQr,106,true);
    RN(LayoutLinear,"qrBody") {
        o.column().jcc().aic();
        grow(&o);
        o.border.t.set(1,rule);
        if (!qrImage.data.empty()) {
            if (!qrBitmap) getWindow()->canvas->updateVideoFrame(qrBitmap,qrImage.width,qrImage.height,
                reinterpret_cast<const unsigned char*>(qrImage.data.data()));
            RN(ImageView,"code") {
                o._img=qrBitmap;
                o.setImageMode(ImageMode_Contain);
                o.width=o.height=280;
            } REND;
            RN(LayoutLinear,"qrActions") {
                button(&o,duplicate,"复制图片",Action::copyQr)->margin.right = 10;
                button(&o,save,"保存 PNG",Action::saveQr);
            } REND;
        } else {
            icon(&o,icons.get(),qrIcon,1,44)->margin.bottom=16;
            label(&o,qrMessage.empty()?"尚未生成二维码":qrMessage,15,muted);
        }
    } REND;
}

void Hub::mediaPage(LayoutLinear* body) {
    Node& o = *body;
    bool live = page == Page::live, debug = page == Page::inspector;
    auto glyph = debug ? bug : live ? mini : video;
    RN(LayoutLinear,"header") {
        o.height = 82;
        label(&o,debug ? "Ink 调试器" : live ? "实时区域预览" : "屏幕录制",22);
        spacer(&o);
        if (!live && !debug && !movie.active() && !movie.path.empty() && movieMessage.empty())
            button(&o,launch,"打开视频",Action::openMovie);
    } REND;
    inputBar(body,-1,"",Action::add,0,false);
    RN(LayoutLinear,"media") {
        o.column().jcc().aic();
        grow(&o);
        o.border.t.set(1,rule);
        icon(&o,icons.get(),glyph,1,46)->margin.bottom=18;
        auto text = debug ? "ScreenTool · View 树" : live ? (previewWindow ? "预览中" : "置顶预览") :
            movie.active() ? "录制中" : "MP4 · H.264 · 20 FPS · 无声";
        label(&o,text,16)->margin.bottom=20;
        if (debug) button(&o,bug,"打开调试器",Action::openInspector,0,true);
        else if (live && previewWindow) button(&o,closeIcon,"关闭预览",Action::closePreview);
        else if (!live && movie.active()) button(&o,stopIcon,"停止录制",Action::stopRecord);
        else button(&o,scan,live?"选择预览区域":"选择录制区域",Action::capture,0,true);
        if (!live && !debug && (!movieMessage.empty() || !movie.path.empty())) {
            auto status = label(&o,movieMessage.empty()?utf8(movie.path.wstring()):movieMessage,14,muted,"status");
            status->setWrap(true); status->margin.top=16;
        }
    } REND;
}

void Hub::treeResults(LayoutLinear* body, TreePanel* tree) {
    bool handles = page == Page::handles;
    field->placeholder = handles ? "搜索 HWND、类名或标题" : page == Page::pe ? "搜索结构体、字段或数值" :
        page == Page::dependencies ? "搜索 DLL 或函数名" : page == Page::errors ? "错误码，如 5、0x80070005 或 -2147024891" : "搜索名称或属性";
    inputBar(body,duplicate,handles ? "复制句柄" : "复制所选",Action::copy,116,true);
    Node& o = *body;
    RN(View,"separator") {
        o.height = 1;
        o.backgroundColor = rule;
    } REND;
    RN(ScrollArea,std::format("tree:{}",int(page))) {
        list = pinRef(&o);
        grow(&o);
        o.scrollDirection = "both";
        o.aiMaxOrStretch();
        RN(LayoutLinear,"tree") {
            o.column().aiMaxOrStretch();
            o.placeKid(tree);
        } REND;
    } REND;
    if (page == Page::resources) {
        if (!tree->onSelected) tree->onSelected=CLOSURE([self=pinRef(this)]{ self->react(); });
        if (auto pixels=tree->previewImage()) {
            RN(LayoutLinear,"resourcePreview") {
                o.height=166;o.jcc();o.border.t.set(1,rule);
                RN(ImageView,"bitmap") {
                    getWindow()->canvas->updateVideoFrame(o._img,pixels->width,pixels->height,
                        reinterpret_cast<const unsigned char*>(pixels->data.data()));
                    o.width=float(pixels->width);o.height=float(pixels->height);
                    o.setImageMode(ImageMode_Contain);
                } REND;
            } REND;
        }
    }
}

void Hub::listResults(LayoutLinear* body, const std::string& emptyMessage, int emptyGlyph,
                      bool hasResults, bool cursorNavigation,
                      const std::function<void(LayoutLinear*)>& renderRows) {
    Node& o = *body;
    RN(View,"separator") {
        o.height = 1;
        o.backgroundColor = rule;
    } REND;
    RN(ScrollArea,"results") {
        list = pinRef(&o);
        grow(&o);
        o.useMaxWidthConstraint = true;
        o.aiMaxOrStretch();
        o.visible = hasResults;
        if (!cursorNavigation) o.onScrollChanged = nullptr;
        else if (!o.onScrollChanged) {
            o.onScrollChanged = CLOSURE([self=pinRef(this)](ScrollArea* area) {
                auto y = area->scroll_model.scroll_top;
                auto height = self->content->getChildAsView(0);
                if (!height || height->frame.height <= 0) return;
                float step = height->frame.height;
                int first = int(std::ceil(y / step));
                int last = std::max(first, int((y + area->frame.height) / step) - 1);
                self->moveCursor(std::clamp(self->cursorRow,first,last),false);
            });
        }
        RN(LayoutLinear,"content") {
            content = pinRef(&o);
            o.column().aiMaxOrStretch();
            if (hasResults) renderRows(&o);
        } REND;
    } REND;
    if (!hasResults) {
        RN(LayoutLinear,"empty") {
            grow(&o);
            o.column().aic().jcc();
            o.padding.bottom = 48;
            icon(&o,icons.get(),emptyGlyph,1,36)->margin.bottom = 16;
            label(&o,emptyMessage,15,muted)->setWrap(true);
        } REND;
    }
}

void Hub::todoRow(LayoutLinear* line, int i) {
    const auto& item = shown[i];
    line->height = 56;
    line->border.b.set(1,rule);
    line->padding.right = 12;
    button(line,item.marked ? checked : square,preview(item.text),Action::select,i);
    button(line,pencil,"",Action::edit,i,false,"编辑");
    button(line,trash,"",Action::remove,i,false,"删除");
}

void Hub::notesRow(LayoutLinear* line, int i) {
    const auto& item = shown[i];
    line->height = 67;
    line->border.b.set(1,rule);
    line->padding.right = 12;
    auto title = preview(item.text);
    if (title.empty()) title = "空白便签";
    button(line,sticky,title,Action::select,i);
    label(line,item.marked ? "已打开" : "已收起",13,muted)->margin.right = 8;
    button(line,trash,"",Action::remove,i,false,"删除");
}

void Hub::colorRow(LayoutLinear* line, int i) {
    const auto& item = shown[i];
    line->height = 56;
    line->border.b.set(1,rule);
    line->padding.right = 12;
    button(line,int(page),preview(item.text),Action::select,i);
    button(line,duplicate,"",Action::rgb,i,false,"复制 RGB");
    button(line,pinIcon,"",Action::mark,i,false,item.marked ? "取消固定" : "固定");
    button(line,trash,"",Action::remove,i,false,"删除");
}

void Hub::historyRow(LayoutLinear* line, int i) {
    const auto& item = shown[i];
    line->height = 56;
    line->border.b.set(1,rule);
    line->padding.right = 12;
    line->backgroundColor = cursorRow == i ? selected : 0;
    int glyph = item.format == CF_DIB ? image : item.format == CF_HDROP ? folder : file;
    button(line,glyph,preview(item.text),Action::select,i);
    button(line,pinIcon,"",Action::mark,i,false,item.marked ? "取消固定" : "固定");
    button(line,trash,"",Action::remove,i,false,"删除");
}

void Hub::pinRow(LayoutLinear* line, int i) {
    const auto& item = shown[i];
    line->height = 56;
    line->border.b.set(1,rule);
    line->padding.right = 12;
    line->backgroundColor = cursorRow == i ? selected : 0;
    button(line,int(page),preview(item.text),Action::select,i);
    button(line,item.marked ? unpin : pinIcon,item.marked ? "取消置顶" : "置顶",Action::togglePin,i,item.marked)->width = 112;
}

void Hub::launchRow(LayoutLinear* line, int i) {
    const auto& item = shown[i];
    line->height = 56;
    line->border.b.set(1,rule);
    line->padding.right = 12;
    line->backgroundColor = cursorRow == i ? selected : 0;
    button(line,item.id ? star : launch,preview(item.text),Action::select,i);
    button(line,star,"",Action::favorite,i,false,item.id ? "移出收藏" : "添加收藏");
}

void Hub::moveCursor(int index, bool reveal) {
    if (shown.empty()) return;
    if (auto old = dynamic_cast<View*>(content->getChild(cursorRow))) old->backgroundColor = 0;
    cursorRow = std::clamp(index,0,int(shown.size())-1);
    auto row = static_cast<LayoutLinear*>(content->getChild(cursorRow));
    row->backgroundColor = selected;
    if (reveal) {
        auto& top = list->scroll_model.scroll_top;
        top = std::min(row->frame.y,std::max(top,row->frame.getBottom()-list->frame.height));
    }
    invalidDraw();
}

void Hub::react() {
    if (!field) return;
    if (!icons) {
        icons = gc::make<IconAtlas>();
        icons->canvas = getWindow()->canvas;
    }
    hoverTip.clear();
    startInnerReact();
    auto& o = *this;
    o.row().aiStretch();
    backgroundColor = white;
    RN(LayoutLinear) {
        sidebar(&o);
    } REND;
    RN(LayoutLinear) {
        grow(&o);
        o.column().aiMaxOrStretch();
        o.padding = mkInset(0,30,12,32);
        windowBar(&o);
        switch (page) {
        case Page::todo: todoPage(&o); break;
        case Page::notes: notesPage(&o); break;
        case Page::ocr: ocrPage(&o); break;
        case Page::color: colorPage(&o); break;
        case Page::history: historyPage(&o); break;
        case Page::pin: pinPage(&o); break;
        case Page::launch: launchPage(&o); break;
        case Page::dependencies: filePage(&o,dependencies,"DLL 依赖",file); break;
        case Page::pe: filePage(&o,structure,"PE 结构",folder); break;
        case Page::resources: filePage(&o,resources,"PE 资源",boxes); break;
        case Page::locks: filePage(&o,locks,"文件占用查询",fileLock); break;
        case Page::probe: case Page::automation: case Page::handles: handlesPage(&o); break;
        case Page::errors: case Page::displays: diagnosticsPage(&o); break;
        case Page::qr: qrPage(&o); break;
        case Page::record: case Page::live: case Page::inspector: mediaPage(&o); break;
        }
    } REND;
    endInnerReact();
    invalidLayout();
}
}
