#include "Hub.h"
#include "View/TextView.h"
#include <algorithm>
#include <charconv>
#include <format>

namespace tools {
namespace {
std::string insets(Inset p) {
    return std::format("{:g} {:g} {:g} {:g}",p.top,p.right,p.bottom,p.left);
}

class Inspector final : public LayoutLinear {
    Ref<TreePanel> tree{this,gc::make<TreePanel>()};
    Ref<ScrollArea> list{this};
    Ref<EditText> input{this};
    Ref<TextView> info{this},perf{this};
    Ref<View> selected{this};
    Ref<RefList<View>> views{this};
    struct Values { float width,height; Inset padding,margin; int color; } original{};
    bool changed=false;
    size_t events=0;
    std::string lastEvent;
    int field=0, highlighted=-1;
    std::string previous;
    TreeEntry snapshot(View* view) {
        int id=views->size();
        views->push(view);
        if (view==selected.get()) highlighted=id;
        std::string title=view->getClassName();
        if (!view->name.empty()) title+="  "+view->name;
        else if (!view->gocKey.empty()) title+="  "+view->gocKey;
        if (!view->visible) title+="  [隐藏]";
        TreeEntry node{title,std::to_string(id)};
        node.detail=std::format("{:g} × {:g}",view->frame.width,view->frame.height);
        for (int i=0;i<view->getChildrenCount();++i)
            if (auto child=dynamic_cast<View*>(view->getChild(i))) node.children.push_back(snapshot(child));
        return node;
    }
    void describe() {
        if (!selected || !selected->mounted) { previous.clear();info->setText("未选择控件"); return; }
        auto& v=*selected;
        auto cell=v.getLayoutCellByType<LayoutLinearCell>();
        auto text=std::format("{}  {}    frame ({:g}, {:g})  {:g} × {:g}\npadding {}     margin {}\nbackground #{:08X}     visible {}     grow {:g}     listeners {}",
            v.getClassName(),v.name,v.frame.x,v.frame.y,v.frame.width,v.frame.height,insets(v.padding),insets(v.margin),
            unsigned(v.backgroundColor),v.visible,cell?cell->grow:0.f,v.listeners->size()-1);
        text+=std::format("\n父级 {}    子节点 {}    事件 {}  {}",v.parent?v.parent->getClassName():"Window",v.getChildrenCount(),events,lastEvent);
        if (previous!=text) {previous=text;info->setText(text);invalidLayout();}
    }
    void choose(View* v) {
        if (selected.get()!=v) {
            restore();
            if (selected) selected->removeListener(this);
            selected=pinRef(v);
            if (v) v->addListenerOnce(this);
            events=0;lastEvent.clear();
        }
        onHighlight->invoke(v);
        describe();
    }
    void apply() {
        if (!selected || !selected->mounted) return;
        auto& v=*selected;
        if (!changed) original={v.width,v.height,v.padding,v.margin,v.backgroundColor};
        auto text=std::string_view(input->value);
        bool color=field==4;
        if (color && text.starts_with('#')) text.remove_prefix(1);
        unsigned n{};
        auto result=std::from_chars(text.data(),text.data()+text.size(),n,color?16:10);
        if (result.ec!=std::errc{} || result.ptr!=text.data()+text.size() ||
            (color ? text.size()!=6 && text.size()!=8 : n>4096)) {
            input->border.setAll(1,0xffb83236);invalidDraw();return;
        }
        input->border.setAll(1,0xffcdd9da);
        changed=true;
        if (color) v.backgroundColor=text.size()==6 ? n|0xff000000 : n;
        else if (field==0) v.width=float(n);
        else if (field==1) v.height=float(n);
        else if (field==2) v.padding.setAll(float(n));
        else v.margin.setAll(float(n));
        v.invalidLayout();
    }
public:
    void onListenerEvent(Event* event) override {
        if (auto ve=dynamic_cast<ViewEvent*>(event); ve && ve->isCapture) return;
        ++events;
        if (auto m=dynamic_cast<MouseEvent*>(event))
            lastEvent=m->isMouseDown?"MouseDown":m->isMouseUp?"MouseUp":m->isMouseMove?"MouseMove":"MouseEvent";
        else lastEvent=event->name.empty()?"Event":event->name;
    }
    Ref<Hub> target{this};
    Ref<Closure<void(View*)>> onHighlight{this};
    Ref<Closure<void()>> onPick{this};
    void restore() {
        if (!changed || !selected) return;
        changed=false;
        selected->width=original.width;selected->height=original.height;
        selected->padding=original.padding;selected->margin=original.margin;
        selected->backgroundColor=original.color;
        selected->invalidLayout();
    }
    void refresh(View* pick=nullptr) {
        if (pick) choose(pick);
        views=gc::make<RefList<View>>();
        highlighted=-1;
        tree->setTree({snapshot(target.get())});
        if (highlighted<0) choose(nullptr);
        else list->scroll_model.scroll_top=float(std::max(0,tree->reveal(std::to_string(highlighted))-60));
        invalidLayout();
    }
    void tick() {
        if (!target->getWindow()) return;
        for (int i=0;i<views->size();++i) {
            if (!views->get(i)->mounted) { refresh();break; }
        }
        auto& fps=target->getWindow()->fps;
        perf->setText(std::format("{:.0f} FPS    布局 {} ms    绘制 {} ms",fps.fps,fps.layoutCostMs,fps.drawCostMs));
        describe();
        invalidLayout();
    }
    void react() override {
        startInnerReact();
        auto& o=*this;
        column().aiMaxOrStretch();
        padding.setAll(12);backgroundColor=0xffffffff;
        auto self=pinRef(this);
        auto command=[&](Node* parent,const char* label,int action,bool active=false) {
            Node& o=*parent;
            RN(Button,label) {
                o.name=o.label=label;
                o.fontSize=14;o.height=34;o.margin.right=5;o.padding.setAxis(0,10);
                o.normalBg=active?0xff087966:0xffedf4f3;o.hoverBg=active?0xff066251:0xffd9ede8;
                o.labelColor=active?0xffffffff:0xff1d3034;
                o.onClick=CLOSURE([self,action](MouseEvent*){
                    if (action==5) self->onPick->invoke();
                    else if (action==6) self->refresh();
                    else if (action==7) self->apply();
                    else if (action==8) self->restore();
                    else {self->field=action;self->react();}
                });
            } REND;
        };
        RN(LayoutLinear,"toolbar") {
            o.height=44;
            command(&o,"选择控件",5,true);command(&o,"刷新",6);
            RN(TextView,"fps") {perf=pinRef(&o);o.setFontSize(13);o.color=0xff607276;} REND;
        } REND;
        RN(ScrollArea,"inspectorTree") {
            list=pinRef(&o);
            o.scrollDirection="both";
            if (o.created) o.gocLayoutCells()->push(gc::make<LayoutLinearCell>().get());
            o.aiMaxOrStretch();
            RN(LayoutLinear,"tree") {o.column().aiMaxOrStretch();o.placeKid(tree.get());} REND;
        } REND;
        RN(TextView,"info") {
            info=pinRef(&o);o.height=112;o.setWrap(true);o.setFontSize(14);o.color=0xff1d3034;o.padding.setAll(8);o.backgroundColor=0xfff3f6f6;
        } REND;
        RN(LayoutLinear,"fields") {
            o.height=48;
            int i=0;
            for (auto name:{"宽度","高度","内边距","外边距","背景色"}) { command(&o,name,i,field==i);++i; }
        } REND;
        RN(LayoutLinear,"edit") {
            RN(EditText,"value") {
                input=pinRef(&o);o.height=36;o.padding.setAxis(0,8);o.border.setAll(1,0xffcdd9da);
                o.placeholder=field==4?"#RRGGBB / #AARRGGBB":"px";
                if (o.created) o.gocLayoutCells()->push(gc::make<LayoutLinearCell>().get());
                o.margin.right=8;
            } REND;
            command(&o,"应用",7,true);command(&o,"还原",8);
        } REND;
        tree->onSelected=CLOSURE([self]{
            auto id=std::atoi(self->tree->selection().c_str());
            auto v=self->views->get(id);
            if (v && v->mounted) self->choose(v); else self->refresh();
        });
        endInnerReact();
        invalidLayout();
    }
    void close() {choose(nullptr);insFocus()->blurNode(input.get());}
};
}

void Hub::openInspector() {
    if (inspectorWindow) {ShowWindow(inspectorWindow,SW_RESTORE);SetForegroundWindow(inspectorWindow);return;}
    auto win=gc::make<Window>();
    auto pane=gc::make<Inspector>();
    inspectorWindow=HWND(win->id);
    win->showFps=false;win->devicePixelRatio=1;
    win->setTitle("Ink 调试器 · ScreenTool");
    win->setSize(600,660);
    auto self=pinRef(this);
    pane->target=self;
    pane->onHighlight=CLOSURE([self](View* view){self->inspected=pinRef(view);self->invalidDraw();});
    pane->onPick=CLOSURE([self]{self->pickingView=true;SetForegroundWindow(self->hwnd);});
    pickView=CLOSURE([pane](View* view){pane->refresh(view);});
    win->setRootView(pane.get());
    pane->react();pane->refresh();pane->tick();
    auto poll=mkTimerInterval(CLOSURE([pane]{pane->tick();}),400);
    win->onClosed=CLOSURE([self,pane,poll](Window*){
        poll->cancel();pane->close();self->pickingView=false;self->pickView=nullptr;
        self->inspected=nullptr;self->inspectorWindow=nullptr;self->invalidDraw();
    });
    win->show();
}

void Hub::draw_children(Canvas* canvas) {
    LayoutLinear::draw_children(canvas);
    if (!inspected || !inspected->mounted || !inspected->visible) return;
    auto r=inspected->get_abs_rect();
    canvas->beginPath();canvas->rect(r.x,r.y,r.w,r.h);
    canvas->fillColorByInt32(0x2800b890);canvas->fill();
    canvas->beginPath();canvas->rect(r.x,r.y,r.w,r.h);
    canvas->strokeWidth(2);canvas->strokeColorByInt32(0xff04a580);canvas->stroke();
}
}
