#include "Gallery.h"
#include "Naga/Utf8Util.h"
namespace gallery {
void Gallery::wire() {
    auto self = pinRef(this);
    auto p = sample.get();
    auto changed = CLOSURE([self](int n) { self->record(std::format("值变更  {}", n)); });
    auto toggle = CLOSURE([self](bool v) { self->record(v ? "已开启" : "已关闭"); });
    if (auto v = dynamic_cast<ContextMenu*>(p)) {
        auto command = v->onCommand;
        v->onCommand = CLOSURE([self, command](int id) {
            if (command) command->invoke(id);
            self->record(std::format("菜单命令  {}", id));
        });
        v->onDismissed = CLOSURE([self] { self->record("菜单已关闭"); });
    }
    if (auto v = dynamic_cast<RichText*>(p))
        v->onFormat = CLOSURE([self](RichText::Format action) {
            const char* names[] = {"加粗", "斜体",     "下划线",   "删除线",
                                   "颜色", "增大字号", "减小字号", "清除格式"};
            self->record(std::string("格式  ") + names[int(action)]);
        });
    if (auto v = dynamic_cast<NavigationPane*>(p)) {
        v->onChanged = CLOSURE([self](int i) { self->record(std::format("切换至第 {} 页", i + 1)); });
        v->onCollapsed = CLOSURE([self](bool compact) { self->record(compact ? "收起导航" : "展开导航"); });
    }
    if (auto v = dynamic_cast<Button*>(p)) {
        auto original = v->onClick;
        v->onClick = CLOSURE([self, v = pinRef(v), original](MouseEvent* e) {
            original->invoke(e);
            self->record(v->label);
            if (catalog()[self->selected()].name != "WindowsNotification" || !v->getWindow()) return;
            if (auto notification = v->getWindow()->notification.load()) {
                notification->onEvent = CLOSURE([self, v](WindowsNotification::Event event) {
                    if (self->preview() != v.get()) return;
                    const char* events[] = {"系统已显示通知", "点击了通知", "通知已关闭", "通知已超时"};
                    self->record(events[int(event)]);
                });
            }
        });
    }
    if (auto v = dynamic_cast<Switch*>(p))
        v->onCheckedChanged = CLOSURE([toggle](Switch* s) { toggle->invoke(s->checked); });
    if (auto v = dynamic_cast<Checkbox*>(p)) v->onChanged = toggle;
    if (auto v = dynamic_cast<Expander*>(p)) v->onChanged = toggle;
    if (auto v = dynamic_cast<NumberBox*>(p)) v->onChanged = changed;
    if (auto v = dynamic_cast<Pagination*>(p))
        v->onChanged = CLOSURE([self](int n) { self->record(std::format("第 {} 页", n)); });
    if (auto v = dynamic_cast<ChoiceBar*>(p)) {
        v->onChanged = CLOSURE([self](int n) { self->record(std::format("选中索引  {}", n)); });
        auto original = v->onInvoked.load();
        v->onInvoked = CLOSURE([self, original](int n) {
            if (original) original->invoke(n);
            if (catalog()[self->selected()].name == "Toast") {
                auto toast = self->getWindow()->toast.load();
                self->record(toast && toast->visible ? toast->message : "已关闭提示");
            } else {
                self->record(std::format("触发索引  {}", n));
            }
        });
    }
    if (auto v = dynamic_cast<EditText*>(p))
        v->onValueChanged = CLOSURE([self](EditText* field) {
            self->record(std::format("已编辑  {} 个字符", Utf8Util_length(field->value.c_str())));
        });
    if (auto v = dynamic_cast<SearchBox*>(p))
        v->onSearch = CLOSURE([self](std::string s) { self->record("搜索  " + s); });
    if (auto v = dynamic_cast<Select*>(p))
        v->onChanged = CLOSURE([self](int, std::string s) { self->record("选中  " + s); });
    if (auto v = dynamic_cast<ColorPicker*>(p))
        v->onChanged = CLOSURE([self, v = pinRef(v)](int color) {
            if (self->preview() == v.get()) self->record(std::format("颜色  #{:08X}", unsigned(color)));
        });
    if (auto v = dynamic_cast<Slider*>(p))
        v->onChanged = CLOSURE([self](float n) { self->record(std::format("数值  {:.1f}", n)); });
    if (auto v = dynamic_cast<RangeSlider*>(p))
        v->onChanged = CLOSURE([self](float a, float b) {
            self->record(std::format("范围  {:.0f}% — {:.0f}%", a * 100, b * 100));
        });
    if (auto v = dynamic_cast<SplitView*>(p))
        v->onChanged = CLOSURE([self](float f) { self->record(std::format("分割位置  {:.0f}%", f * 100)); });
    if (auto v = dynamic_cast<DatePicker*>(p))
        v->onChanged =
            CLOSURE([self](std::chrono::year_month_day d) { self->record(std::format("日期  {:%F}", d)); });
    if (auto v = dynamic_cast<TimePicker*>(p))
        v->onChanged =
            CLOSURE([self](int n) { self->record(std::format("时间  {:02}:{:02}", n / 60, n % 60)); });
    if (auto v = dynamic_cast<VirtualList*>(p))
        v->onChanged = CLOSURE([self](int n) { self->record(std::format("选中第 {} 行", n + 1)); });
    if (auto v = dynamic_cast<TreeView*>(p))
        v->onExpanded = CLOSURE([self](int n, bool expanded) {
            self->record(std::format("{}节点  {}", expanded ? "展开" : "折叠", n));
        });
    if (auto v = dynamic_cast<DataGrid*>(p)) {
        v->onEdited = CLOSURE([self](int i, int j, std::string s) {
            self->record(std::format("修改 [{}，{}]  {}", i + 1, j + 1, s));
        });
        v->onSorted = CLOSURE([self](int j, bool desc) {
            self->record(std::format("第 {} 列  {}", j + 1, desc ? "降序" : "升序"));
        });
    }
    if (dynamic_cast<ProgressRing*>(p) || dynamic_cast<ProgressView*>(p)) {
        auto slider = gc::make<Slider>();
        slider->width = 300;
        slider->setRatio(.68f);
        slider->onChanged = CLOSURE([self](float f) {
            if (auto ring = dynamic_cast<ProgressRing*>(self->preview())) ring->setValue(f);
            if (auto bar = dynamic_cast<ProgressView*>(self->preview())) bar->setValue(f);
            self->record(std::format("进度  {:.0f}%", f * 100));
        });
        adjust = slider;
    }
    auto options = [&](std::vector<std::string> items, int selected = 0) {
        auto bar = gc::make<SegmentedControl>();
        bar->setItems(std::move(items));
        bar->select(selected);
        bar->height = 36;
        bar->width = 300;
        adjust = bar;
        return bar;
    };
    if (auto v = dynamic_cast<Drawer*>(p)) {
        v->onChanged = CLOSURE([self](bool open) { self->record(open ? "展开侧边栏" : "收起侧边栏"); });
        options({"左侧滑出", "右侧滑出"})->onInvoked = CLOSURE([self, v = pinRef(v)](int i) {
            v->setSide(i ? Drawer::Side::Right : Drawer::Side::Left);
            v->setOpen(true);
            self->record(i ? "右侧滑出" : "左侧滑出");
        });
    }
    if (auto v = dynamic_cast<Carousel*>(p)) {
        v->onChanged = CLOSURE([self](int i) { self->record(std::format("显示第 {} 张", i + 1)); });
        options({"自动播放", "手动切换"})->onChanged = CLOSURE([self, v = pinRef(v)](int i) {
            v->setAutoPlay(i ? 0 : 4000);
            self->record(i ? "已暂停" : "每 4 秒切换");
        });
    }
    if (auto v = dynamic_cast<Steps*>(p)) {
        auto bar = gc::make<ToolBar>();
        bar->width = 440;
        bar->setItems({"上一步", "下一步", "切换方向", "错误", "完成"});
        bar->onInvoked = CLOSURE([self, v = pinRef(v)](int i) {
            if (i == 0) return v->previous();
            if (i == 1) return v->next();
            if (i == 2) {
                v->setVertical(!v->vertical());
                v->width = v->vertical() ? 200 : 560;
                v->height = v->vertical() ? 220 : 104;
                self->record(v->vertical() ? "纵向布局" : "横向布局");
            } else {
                v->setStatus(i == 3 ? Steps::Status::Error : Steps::Status::Complete);
                self->record(i == 3 ? "当前步骤出错" : "当前步骤完成");
            }
        });
        adjust = bar;
        v->onChanged = CLOSURE([self](int i) { self->record(std::format("进入第 {} 步", i + 1)); });
    }
    if (auto v = dynamic_cast<ChartView*>(p)) {
        v->onChanged =
            CLOSURE([self](int i, double n) { self->record(std::format("第 {} 项  {}", i + 1, n)); });
        options({"柱状图", "折线图"})->onChanged = CLOSURE([self, v = pinRef(v)](int i) {
            v->lineChart = i != 0;
            self->record(i ? "折线图" : "柱状图");
        });
    }
    if (auto v = dynamic_cast<Badge*>(p))
        options({"进行中", "已完成"})->onChanged = CLOSURE([self, v = pinRef(v)](int i) {
            v->accent = i ? 0xff087963 : inkui::accent;
            v->setCaption(i ? "已完成" : "进行中");
            self->record(v->caption);
        });
    if (auto v = dynamic_cast<InfoBar*>(p)) {
        v->onDismissed = CLOSURE([self] { self->record("已关闭提示"); });
        options({"信息", "成功", "警告", "错误"}, 1)->onInvoked = CLOSURE([self, v = pinRef(v)](int i) {
            const char* messages[] = {"正在准备保存。", "项目已保存到本地。", "项目有未保存的更改。",
                                      "保存失败，请检查目标文件夹。"};
            v->show(messages[i], InfoBar::Level(i));
            self->record(messages[i]);
        });
    }
    if (auto v = dynamic_cast<StatusBar*>(p))
        options({"在线", "离线"})->onChanged = CLOSURE([self, v = pinRef(v)](int i) {
            v->setStatus(i ? "离线" : "已连接", i ? "本地模式" : "UTF-8   ·   行 12，列 8");
            self->record(v->message);
        });
}
} // namespace gallery
