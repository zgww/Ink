// Each body is both compiled here and embedded as the Gallery's copyable example.
SAMPLE(Button, "基础控件", "按钮", "单击按钮，查看点击次数和事件记录。") {
    auto v = gc::make<Button>();
    v->width = 160;
    v->height = 42;
    v->setLabel("发布版本");
    v->react();
    v->onClick = CLOSURE([v, clicks = 0](MouseEvent*) mutable {
        v->setLabel(std::format("已发布  {} 次", ++clicks));
        v->invalidReact();
    });
    return v;
}
SAMPLE(Checkbox, "基础控件", "复选框", "点击方框切换勾选状态。") {
    auto v = gc::make<Checkbox>();
    v->width = v->height = 22;
    v->setChecked(true);
    return v;
}
SAMPLE(Switch, "基础控件", "开关", "点击滑块切换开关状态。") {
    auto v = gc::make<Switch>();
    v->width = 42;
    v->setChecked(true);
    return v;
}
SAMPLE(RadioGroup, "基础控件", "单选组", "选择一项，或用左右方向键切换。") {
    auto v = gc::make<RadioGroup>();
    v->setItems({"仅自己", "团队成员", "所有人"});
    v->select(1);
    return v;
}
SAMPLE(SegmentedControl, "基础控件", "分段选择", "点击分段，或使用 Home / End 选择首尾项。") {
    auto v = gc::make<SegmentedControl>();
    v->setItems({"日", "周", "月", "年"});
    v->select(1);
    return v;
}
SAMPLE(Select, "基础控件", "下拉选择", "点击展开系统菜单，选择一项。") {
    auto v = gc::make<Select>();
    v->width = 200;
    v->height = 38;
    v->options = {"简体中文", "English", "日本語"};
    v->setValue(0);
    v->react();
    return v;
}
SAMPLE(Slider, "基础控件", "滑块", "点击轨道或拖动滑块调整数值。") {
    auto v = gc::make<Slider>();
    v->width = 340;
    v->toValue = 100;
    v->setRatioByValue(60);
    return v;
}
SAMPLE(RangeSlider, "基础控件", "区间滑块", "拖动两个端点；空格切换端点，方向键微调。") {
    auto v = gc::make<RangeSlider>();
    v->setRange(0.15f, 0.82f);
    return v;
}
SAMPLE(ColorPicker, "基础控件", "颜色选择器", "点击色块打开调色板。") {
    auto v = gc::make<ColorPicker>();
    v->width = v->height = 56;
    v->radius.setAll(10);
    v->backgroundColor = 0xff3467da;
    return v;
}
SAMPLE(ContextMenu, "基础控件", "上下文菜单", "右键点击文件，或左键选中后按 Shift+F10。试试子菜单、禁用项和勾选项。") {
    auto v = gc::make<ContextMenu>();
    v->caption = "项目说明.md";
    v->setItems({{1, "打开"}, {2, "收藏", {}, true, true}, {},
                 {0, "导出为", {{3, "PDF 文档"}, {4, "网页"}}},
                 {5, "删除", {}, false}});
    v->onCommand = CLOSURE([v](int id) {
        const char* actions[] = {"", "打开", "收藏", "导出为 PDF", "导出为网页"};
        v->caption = std::string(actions[id]) + "  ·  项目说明.md";
        v->invalidDraw();
    });
    return v;
}
SAMPLE(EditText, "输入与编辑", "文本框", "输入文字，尝试选择、复制和粘贴。") {
    auto v = gc::make<EditText>();
    v->width = 320;
    v->height = 40;
    v->padding.setAll(8);
    v->placeholder = "项目名称";
    v->border.setAll(1, 0xffc9d4e4);
    return v;
}
SAMPLE(SearchBox, "输入与编辑", "搜索框", "输入关键词，Enter 提交；Esc 或右侧 × 清空。") {
    auto v = gc::make<SearchBox>();
    v->placeholder = "搜索文档";
    v->width = 320;
    return v;
}
SAMPLE(NumberBox, "输入与编辑", "数字输入框", "输入整数后回车，或使用加减按钮与上下键。范围 0 至 100，步长 5。") {
    auto v = gc::make<NumberBox>();
    v->setRange(0, 100, 5);
    v->setValue(35);
    return v;
}
SAMPLE(DatePicker, "输入与编辑", "日期选择器", "点击日期选择，滚轮或两侧箭头翻月，点击月份返回选中日期。") {
    auto v = gc::make<DatePicker>();
    v->setDate(std::chrono::year(2028) / 2 / 29);
    return v;
}
SAMPLE(TimePicker, "输入与编辑", "时间选择器", "点击时、分的加减按钮，或选中后用滚轮调节。") {
    auto v = gc::make<TimePicker>();
    v->setTime(9, 30);
    return v;
}
SAMPLE(TextArea, "输入与编辑", "多行文本", "支持换行、滚动、中文输入和跨行选择。") {
    auto v = gc::make<TextArea>();
    v->width = 480;
    v->height = 160;
    v->padding.setAll(12);
    v->setValue("迭代记录\n\n1. 完成界面设计\n2. 验证键盘交互");
    return v;
}
SAMPLE(RichText, "输入与编辑", "富文本", "选中文字后点击工具栏，或按 Ctrl+B / I / U。无选区时，格式将应用于接下来输入的文字。") {
    auto v = gc::make<RichText>();
    v->height = 232;
    v->setValue("本周计划\n\n周三  ·  设计评审\n周五  ·  发布新版本\n\n选中一段文字，试试上方的格式工具。");
    v->setStyle(0, 4, {.bold = true, .color = 0xff285ed6, .size = 23});
    v->setStyle(6, 2, {.bold = true});
    v->setStyle(13, 4, {.underline = true, .color = 0xff087963});
    v->setStyle(18, 2, {.bold = true});
    v->setStyle(25, 5, {.italic = true, .color = 0xffc34342});
    return v;
}
SAMPLE(CodeEditor, "输入与编辑", "代码编辑器", "直接编辑源码。左侧显示逻辑行号，注释、字符串与关键词会自动着色。") {
    auto v = gc::make<CodeEditor>();
    v->height = 174;
    v->setValue("// Ink 示例\nint main() {\n    auto title = \"Ink\";\n    return 0;\n}");
    return v;
}
SAMPLE(NavigationPane, "导航与布局", "左侧导航菜单", "点击左上角折叠面板。上下键切换页面，左右键收起或展开，页面内容会保留。") {
    auto v = gc::make<NavigationPane>();
    v->title = "工作区";
    v->iconFont = "Segoe MDL2 Assets";
    auto tasks = gc::make<DataGrid>();
    tasks->setData({"任务", "进度"}, {{"整理文档", "已完成"}, {"设计评审", "进行中"}});
    v->addItem("任务清单", "\uE73A", "项目", tasks.get());
    auto notes = gc::make<TextArea>();
    notes->padding.setAll(16);
    notes->setValue("会议记录\n\n在这里填写讨论内容。");
    v->addItem("我的笔记", "\uE70F", "项目", notes.get());
    auto files = gc::make<TreeView>();
    files->setItems({{0, "共享目录"}, {1, "文档"}, {1, "图片"}});
    v->addItem("共享文件", "\uE8B7", "项目", files.get());
    auto settings = gc::make<PropertyGrid>();
    settings->setProperties({{"主题", "浅色"}, {"语言", "简体中文"}});
    v->addItem("偏好设置", "\uE713", "系统", settings.get());
    return v;
}
SAMPLE(Drawer, "导航与布局", "滑动侧边栏", "点击或拖动标题栏，选择分类筛选文件。点击遮罩、关闭按钮或按 Esc 收起。") {
    auto v = gc::make<Drawer>();
    v->title = "文件分类";
    v->panelWidth = 196;
    auto files = gc::make<DataGrid>();
    files->editable = false;
    auto filters = gc::make<VirtualList>();
    filters->setSource(4, CLOSURE([](int i) {
        const char* names[] = {"全部文件", "文档", "图片", "表格"};
        return std::string(names[i]);
    }));
    filters->onChanged = CLOSURE([files](int i) {
        std::vector<DataGrid::Row> rows = {
            {"项目计划.md", "文档", "今天"}, {"封面.png", "图片", "昨天"},
            {"预算.xlsx", "表格", "星期一"}};
        if (i > 0) rows = {rows[i - 1]};
        files->setData({"文件名", "分类", "修改时间"}, rows);
    });
    filters->select(0);
    filters->onInvoked = CLOSURE([v](int) { v->setOpen(false); });
    v->setContent(files.get());
    v->setPanel(filters.get());
    v->setOpen(true);
    return v;
}
SAMPLE(Carousel, "导航与布局", "轮播图", "拖动图片、点击箭头或圆点切换。鼠标悬停时暂停自动播放，左右键也可切换。") {
    auto v = gc::make<Carousel>();
    // 使用本地图片时，将路径填入第一列并省略 drawSlide。
    v->setSlides({{"", "湖畔晨光", "清晨  ·  06:20"},
                  {"", "山间落日", "黄昏  ·  18:45"},
                  {"", "静夜星河", "深夜  ·  23:10"}});
    v->drawSlide = CLOSURE([](Canvas* c, int i, float w, float h) {
        const unsigned sky[] = {0xff509eb5, 0xffbe6276, 0xff101d50};
        const unsigned glow[] = {0xfffce6bd, 0xffffc581, 0xff758fd9};
        const unsigned ridge[] = {0xff226071, 0xff763f60, 0xff23335c};
        c->beginPath();
        c->rect(0, 0, w, h);
        c->linearGradient(true, 0, 0, 0, h * .64f, sky[i], glow[i]);
        c->fill();
        if (i == 2) for (int j = 1; j < 70; ++j)
            inkui::box(c, w * (j * 37 % 89) / 89, h * (j * 19 % 43) / 100, 2, 2, 0xabffffff, 1);
        float sun = w * (.68f - i * .16f);
        c->beginPath();
        c->circle(sun, h * (i == 2 ? .25f : .37f), h * .115f);
        c->fillColorByInt32(i == 2 ? 0xffeef5ff : 0xfffff2ce);
        c->fill();
        for (int layer = 0; layer < 3; ++layer) {
            c->beginPath();
            c->moveTo(0, h);
            for (int j = 0; j <= 100; ++j) {
                float t = j * .01f, p = t * 9 + i + layer * 2;
                float y = .44f + layer * .088f + .07f * std::sin(p) + .036f * std::sin(p * 2.7f);
                c->lineTo(w * t, h * y);
            }
            c->lineTo(w, h);
            c->closePath();
            c->fillColorByInt32((ridge[i] & 0xffffff) | ((95u + layer * 80u) << 24));
            c->fill();
        }
        c->beginPath();
        c->rect(0, h * .68f, w, h * .32f);
        c->linearGradient(true, 0, h * .68f, 0, h, sky[i], ridge[i]);
        c->fill();
        for (int j = 0; j < 14; ++j) {
            float r = 4.f + j * 1.7f;
            inkui::box(c, sun - r + std::sin(j * 7.f) * 9, h * (.69f + j * .02f), r * 2, 1.5f, 0x70fff2ce);
        }
    });
    v->setAutoPlay(4000);
    return v;
}
SAMPLE(Steps, "导航与布局", "步骤条", "点击步骤或按方向键切换，Home / End 跳到首尾。下方可切换布局、模拟错误或完成。") {
    auto v = gc::make<Steps>();
    v->setItems({{"创建项目", "名称与模板"}, {"配置环境", "运行参数"},
                 {"检查设置", "确认依赖"}, {"发布", "生成安装包"}});
    v->select(1);
    return v;
}
SAMPLE(TabView, "导航与布局", "标签页", "切换页面后，已输入的文字和选中状态会保留。") {
    auto v = gc::make<TabView>();
    auto note = gc::make<TextArea>();
    note->padding.setAll(12);
    note->setValue("本周计划\n整理文档，发布新版本。");
    v->addPage("笔记", note.get());
    auto list = gc::make<TreeView>();
    list->setItems({{0, "附件"}, {1, "说明.md"}});
    v->addPage("附件", list.get());
    return v;
}
SAMPLE(Breadcrumb, "导航与布局", "面包屑", "点击路径中的任意层级，查看触发的导航索引。") {
    auto v = gc::make<Breadcrumb>();
    v->setItems({"工作区", "设计", "图标", "导出"});
    return v;
}
SAMPLE(ToolBar, "导航与布局", "工具栏", "点击命令，或用方向键选择、回车触发。") {
    auto v = gc::make<ToolBar>();
    v->setItems({"新建", "打开", "保存", "导出"});
    return v;
}
SAMPLE(Pagination, "导航与布局", "分页器", "点击页码或箭头，页码窗口会随当前页移动。") {
    auto v = gc::make<Pagination>();
    v->setPageCount(28);
    v->setPage(5);
    return v;
}
SAMPLE(SplitView, "导航与布局", "分割面板", "拖动中间的分隔条，或选中后用方向键调整比例。") {
    auto v = gc::make<SplitView>();
    auto left = gc::make<TreeView>();
    left->backgroundColor = 0xffedf3ff;
    left->setItems({{0, "项目"}, {1, "文档"}, {1, "图标"}});
    v->appendChild(left.get());
    auto right = gc::make<TextArea>();
    right->padding.setAll(12);
    right->setValue("在这里编辑内容");
    v->appendChild(right.get());
    return v;
}
SAMPLE(Expander, "导航与布局", "折叠面板", "点击标题收起或展开内容，也可以按空格键。") {
    auto v = gc::make<Expander>();
    v->title = "项目设置";
    auto fields = gc::make<PropertyGrid>();
    fields->setProperties({{"项目名", "Ink"}, {"编码", "UTF-8"}});
    v->appendChild(fields.get());
    return v;
}
SAMPLE(VirtualList, "数据展示", "虚拟列表", "十万行按需取值。滚动或拖动滚动条，按 End 跳到最后一行。") {
    auto v = gc::make<VirtualList>();
    v->setSource(100000, CLOSURE([](int i) {
        return std::format("{:06}     订单记录  ·  第 {} 批", i + 1, i / 20 + 1);
    }));
    return v;
}
SAMPLE(TreeView, "数据展示", "树形视图", "点击节点前的加减号折叠与展开，使用方向键逐层浏览。") {
    auto v = gc::make<TreeView>();
    v->setItems({{0, "工作区"}, {1, "设计资源"}, {2, "图标.svg"},
                 {2, "色板.json"}, {1, "项目文档"}, {2, "使用说明.md"}});
    v->select(2);
    return v;
}
SAMPLE(DataGrid, "数据展示", "数据表格", "点击列标题排序。双击单元格或按 F2 编辑，Enter 保存，Esc 取消。") {
    auto v = gc::make<DataGrid>();
    v->width = 620;
    v->setData({"应用", "模块", "负责人", "进度"},
               {{"Ink Code", "文本编辑", "林溪", "95%"},
                {"Ink Files", "目录管理", "周宁", "80%"},
                {"Ink Gantt", "时间轴", "陈洋", "76%"},
                {"Ink Mind", "自动布局", "林溪", "88%"},
                {"Ink JSON", "结构树", "周宁", "92%"}});
    v->select(1);
    return v;
}
SAMPLE(PropertyGrid, "数据展示", "属性表格", "属性名只读。双击右侧的值进行编辑。") {
    auto v = gc::make<PropertyGrid>();
    v->setProperties({{"名称", "Ink Gallery"}, {"宽度", "1200"},
                      {"高度", "800"}, {"主题", "浅色"}});
    return v;
}
SAMPLE(ChartView, "数据展示", "图表", "点击柱形或按左右键选择数据点。可切换柱状图与折线图。") {
    auto v = gc::make<ChartView>();
    v->width = 560;
    v->setValues({26, 43, -12, 55, 37, 68, 84, 64, 81, 98});
    v->select(6);
    return v;
}
SAMPLE(ProgressView, "状态与反馈", "进度条", "用下方滑块模拟任务进度。") {
    auto v = gc::make<ProgressView>();
    v->width = 360;
    v->height = 10;
    v->setValue(0.68f);
    return v;
}
SAMPLE(ProgressRing, "状态与反馈", "环形进度", "用下方滑块调整百分比，取值范围为 0 到 1。") {
    auto v = gc::make<ProgressRing>();
    v->setValue(0.68f);
    return v;
}
SAMPLE(Badge, "状态与反馈", "徽标", "切换状态，观察徽标文字与颜色。") {
    auto v = gc::make<Badge>();
    v->setCaption("进行中");
    return v;
}
SAMPLE(InfoBar, "状态与反馈", "提示条", "点击右侧 × 关闭提示。切换下方类型重新显示。") {
    auto v = gc::make<InfoBar>();
    v->show("项目已保存到本地。", InfoBar::Level::Success);
    return v;
}
SAMPLE(Toast, "状态与反馈", "轻提示", "点击任一类型，在窗口底部显示 3 秒。再次点击会替换提示并重新计时。") {
    auto v = gc::make<ToolBar>();
    v->width = 440;
    v->setItems({"信息", "成功", "警告", "错误", "关闭"});
    v->onInvoked = CLOSURE([v](int i) {
        auto window = v->getWindow();
        if (i == 4) return dismissToast(window);
        const char* text[] = {"正在同步项目", "项目已保存", "有未保存的更改", "保存失败，请稍后重试"};
        showToast(window, text[i], 3000, Toast::Level(i));
    });
    return v;
}
SAMPLE(WindowsNotification, "状态与反馈", "系统通知", "点击发送一条 Windows 通知。横幅和声音受系统通知设置及勿扰模式影响。") {
    auto v = gc::make<Button>();
    v->width = 200;
    v->height = 42;
    v->setLabel("发送 Windows 通知");
    v->react();
    v->onClick = CLOSURE([v](MouseEvent*) {
        bool ok = showNotification(v->getWindow(), "Ink Gallery", "这是一条来自 Ink 的测试通知。");
        v->setLabel(ok ? "已提交 · 再次发送" : "发送失败 · 重试");
        v->invalidReact();
    });
    return v;
}
SAMPLE(StatusBar, "状态与反馈", "状态栏", "切换连接状态，查看左右两端的信息。") {
    auto v = gc::make<StatusBar>();
    v->setStatus("已连接", "UTF-8   ·   行 12，列 8");
    return v;
}
