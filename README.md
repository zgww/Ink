# ink

Windows C++20 GUI 静态库。窗口使用 Win32，绘图用 Direct2D，文字用 DirectWrite，PNG 解码用 WIC。Direct3D 硬件设备创建失败时会尝试 WARP。

## 构建和测试

在本目录运行，需安装 CMake、MSVC 和 Windows SDK。

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

调试时将两处 Release 换成 Debug。应用通过 CMake 的 `target_link_libraries(my_app PRIVATE ink)` 链接，目标会传递 gc 和 Windows 库依赖。旧版 `TreeSelfCtrlView` 从工作目录的 `asset` 子目录读取箭头 PNG，CMake 配置时会将其复制到 `build/ink/asset`。

## Ink Agent

[Ink Agent](InkAgent/) 是基于 Ink 的独立 Windows 桌面助手。支持多轮对话、模型工具调用、查看执行结果、停止任务、复制回复和管理本地会话。

```powershell
cmake --build build --config Release --target ink_agent ink_agent_tests
ctest --test-dir build -C Release -R '^ink_agent_tests$' --output-on-failure
.\build\InkAgent\Release\ink_agent.exe
```

首次运行默认使用**本地工具**。此模式按固定指令工作，不访问网络，也不需要模型或密钥。可以依次输入：

```text
计算 (128 + 36) * 0.85
统计 你好，Ink！
时间
添加待办 周五前整理项目周报
查看待办
完成待办 1
```

**使用 AI**：点击左下角「模型设置」，填写支持工具调用的 OpenAI 兼容 Chat Completions 完整接口地址、模型名和服务所需的密钥，然后点击「使用 AI 模型」。例如输入「计算 12 件单价 38 元的商品打八折后的总价，并添加一条核对报价的待办」。模型可一次请求多个工具，并根据工具结果继续请求或给出最终回复。每次任务最多请求 6 次模型、执行 12 次工具。模型能调用上面六项工具，不能执行任意命令或读写其他文件。

**流式输出**：AI 模式默认发送 `stream: true`，按收到的 SSE 事件逐段显示回复。工具名称和参数按调用编号拼接，收到完整响应后再执行。若服务直接返回普通 JSON，应用会一次显示完整回复。连接及等待响应头的超时为 90 秒，接收时连续 90 秒未收到数据也会超时。按 `Esc` 或点击「停止」可中止生成；已显示的片段可选中复制，不会写入历史或用于后续对话。

也可以在启动前设置环境变量 `INK_AGENT_URL`、`INK_AGENT_MODEL`、`INK_AGENT_KEY`。配置地址或密钥会默认进入 AI 模式。默认地址为 `https://api.openai.com/v1/chat/completions`，模型为 `gpt-4.1-mini`；本机兼容服务可使用 `http://127.0.0.1:11434/v1/chat/completions` 等地址，模型名须与已部署的模型一致。应用不附带模型。修改地址会清空设置框中的密钥。

**接口地址与 HTTP 301**：输入 `https://api.example.com` 或 `https://api.example.com/v1/` 时，应用会补全为 `https://api.example.com/v1/chat/completions`。自定义前缀如 `/api/v1` 会保留并追加 `/chat/completions`。远程服务要求 HTTPS。应用最多跟随 3 次同源的 301、302、307、308 跳转，保留 POST 请求体和鉴权信息。如果协议、主机或端口不同，应用会停止跳转。此时请核对服务商文档，填写最终接口地址，避免使用官网或控制台网址。

- `Enter` 发送，`Shift+Enter` 换行，`Esc` 停止，`Ctrl+N` 新建会话。失败或停止时不会提交本轮待办修改，已发送的网络请求无法撤回。
- AI 模式向所选服务发送当前输入、当前会话最近最多 12 轮问答（最多 64 KiB）和本轮调用的工具结果。会话列表按本地模式或服务地址与模型名隔离。待办只属于创建它的会话。
- 默认在 `%LOCALAPPDATA%\InkAgent\history.json` 明文保存对话、工具结果、待办、模型名和接口地址，最多 100 个会话、每个 100 轮，文件上限 8 MiB。设置中的密钥不会写入历史。不要将密钥放入消息或地址。运行 `ink_agent.exe --temporary` 可跳过历史文件读写，临时会话在退出后清除。
- 测试使用仅监听本机的模拟模型服务，验证实际 HTTP、工具调用、界面和会话保存，不依赖外部模型或真实密钥。

## Ink Gallery

[Ink Gallery](ink/examples/gallery/) 是独立的原生控件示例程序。默认打开 `DataGrid`，也可以传入控件类名直接打开对应示例。只需构建 `ink_gallery` 即可运行，示例源码已嵌入程序。

```powershell
cmake --build build --config Release --target ink_gallery ink_gallery_tests -j 3
.\build\ink\Release\ink_gallery.exe
.\build\ink\Release\ink_gallery.exe DatePicker
ctest --test-dir build -C Release -R '^ink_gallery_tests$' --output-on-failure
```

选择顶部分类后，按 `Ctrl+F` 搜索中文名称、英文类名或操作说明。`Enter` 打开第一个结果，`Esc` 清空搜索；`Ctrl+Tab` 和 `Ctrl+Shift+Tab` 在匹配的示例中前后切换。预览区可直接操作，右下角显示最近的事件。切换或重置示例会重新创建预览控件。“复制代码”复制完整的 C++ 创建函数，包含头文件，不包含 Gallery 的日志和辅助调节控件。

| 分类 | 示例 |
| --- | --- |
| 基础控件 | `Button`、`Checkbox`、`Switch`、`RadioGroup`、`SegmentedControl`、`Select`、`Slider`、`RangeSlider`、`ColorPicker`、`ContextMenu` |
| 输入与编辑 | `EditText`、`SearchBox`、`NumberBox`、`DatePicker`、`TimePicker`、`TextArea`、`RichText`、`CodeEditor` |
| 导航与布局 | `NavigationPane`、`Drawer`、`Carousel`、`Steps`、`TabView`、`Breadcrumb`、`ToolBar`、`Pagination`、`SplitView`、`Expander` |
| 数据展示 | `VirtualList`、`TreeView`、`DataGrid`、`PropertyGrid`、`ChartView` |
| 状态与反馈 | `ProgressView`、`ProgressRing`、`Badge`、`InfoBar`、`Toast`、`WindowsNotification`、`StatusBar` |

应用可以引入 [View/Controls.h](ink/View/Controls.h) 或单独包含对应模块。以下示例将表格添加到已有容器：

```cpp
#include "View/Controls.h"

void addTasks(View* parent) {
    auto grid = gc::make<DataGrid>();
    grid->setData({"任务", "状态"}, {{"整理文档", "进行中"}, {"发布", "待处理"}});
    grid->onEdited = CLOSURE([](int row, int column, std::string value) {
        // 在这里保存修改。行列索引从 0 开始，行号按当前排序计算。
    });
    parent->appendChild(grid.get());
}
```

- `VirtualList` 为固定行高的单选列表，按可见行请求文本。`TreeView` 接受从深度 0 开始的前序数据，`selected()` 返回可见行号，`selectedItem()` 返回原始节点编号。
- `DataGrid` 使用等宽列，按字符串稳定排序。双击或 `F2` 进入编辑，回车或失焦提交，`Esc` 取消。`PropertyGrid` 锁定属性名并关闭排序。
- `NumberBox` 接受整数；`RangeSlider` 和进度控件使用 0 到 1 的比例。`DatePicker` 使用 `std::chrono::year_month_day`，`TimePicker` 使用 24 小时制，回调值为从午夜起的分钟数。
- `CodeEditor` 显示逻辑行号，按词法规则着色；超过 150,000 个 UTF-16 代码单元时跳过着色。`ChartView` 支持单系列柱状图和折线图。
- `ContextMenu` 可以包住一个子视图，右键或聚焦后按 `Shift+F10`、菜单键打开 Windows 原生菜单。也可以调用 `showAt(view, x, y)` 在指定视图的局部坐标弹出。`setItems` 支持子菜单、禁用项、勾选项和空标签分隔线。选中命令时 `onCommand` 返回自定义 ID，菜单关闭时（含取消）触发 `onDismissed`。
- `RichText` 用 `setValue` 设置纯文本并重置样式，随后用 `setStyle(起点, 长度, 样式)` 设置格式，位置从 0 开始按 Unicode 码点计数。工具栏支持加粗、斜体、下划线、删除线、颜色、字号和清除格式。`Ctrl+B`、`Ctrl+I`、`Ctrl+U` 分别切换前三项。没有选区时，格式作用于后续输入。`setToolbarVisible(false)` 可隐藏工具栏。剪贴板按纯文本处理，当前不提供 HTML 或 RTF 导入导出。
- `NavigationPane` 通过 `addItem(标题, 图标, 分组, 页面)` 添加左侧菜单项。相邻同名分组合并显示，省略页面可作为独立菜单使用。点击顶部按钮或按左右键折叠、展开，上下键及 `Home`、`End` 切换页面。切换时保留已挂载页面和编辑内容。`onChanged` 返回从 0 开始的索引，`onCollapsed` 返回折叠状态。
- `Drawer` 用 `setContent` 和 `setPanel` 分别设置主视图和滑动面板。用 `panelWidth` 调整宽度，`setSide(Drawer::Side::Right)` 切换到右侧。点击或拖动标题栏、调用 `setOpen(true)` 或 `toggle()` 控制开合；点击遮罩、× 或在面板内按 `Esc` 关闭。`onChanged` 返回开合状态。关闭时面板保持挂载。
- `Carousel` 调用 `setSlides({{"cover.jpg", "封面", "第一张"}, {"lake.png", "湖畔", "第二张"}})` 设置本地图片、标题和说明。图片居中裁切，可设置 `drawSlide` 自绘背景。左右拖动、点击箭头和圆点、按左右键或 `Home` / `End` 切换。`setAutoPlay(4000)` 开启自动播放，正数间隔至少 500 毫秒，鼠标悬停暂停，`setAutoPlay(0)` 关闭。`Drawer` 和 `Carousel` 的 `durationMs` 设为 0 可关闭过渡动画。
- `Steps` 用 `setItems({{"配置", "运行参数"}, {"发布", "生成安装包"}})` 设置标题和说明。`select(i)`、`previous()`、`next()` 切换当前步骤，`setStatus(Steps::Status::Error)` 或 `Complete` 标记当前步骤。默认横排，调用 `setVertical(true)` 可改为竖排并按需增加高度。`Steps` 与 `Carousel` 的 `onChanged` 返回从 0 开始的索引，空列表的 `selected()` 返回 -1。
- 添加示例时，在 [Samples.inc](ink/examples/gallery/Samples.inc) 追加 `SAMPLE` 定义，函数结束的 `}` 独占一行并顶格。CMake 会在下一次构建时更新嵌入的源码。

### 窗口轻提示与 Windows 通知

在 UI 线程中调用。运行 `ink_gallery.exe Toast` 或 `ink_gallery.exe WindowsNotification` 可以直接打开示例。系统通知仅在点击发送按钮后提交。

```cpp
#include "View/Controls.h"

void saved(Window* window) {
    showToast(window, "项目已保存", 3000, Toast::Level::Success);
}

void exportFinished(Window* window) {
    if (!showNotification(window, "导出完成", "报表已保存到下载目录。")) {
        showToast(window, "导出完成，报表已保存到下载目录。");
    }
}
```

- `Toast` 在窗口底部居中显示单行文字，支持 `Info`、`Success`、`Warning`、`Error`。默认显示 2000 毫秒；重复调用会替换当前提示并重新计时，`dismissToast(window)` 可提前关闭。原有的 `showToast("消息")` 使用最后创建且尚未关闭的窗口。
- `showNotification` 使用 Windows 通知区域接口 `Shell_NotifyIconW`，第四个参数可选 `WindowsNotification::Level::Info`、`Warning` 或 `Error`，第五个参数为 `true` 时请求静音。返回 `true` 表示系统已接受请求。横幅、声音以及是否保留在通知中心由 Windows 控制。标题和正文分别最多保留 63、255 个 UTF-16 代码单元。
- 需要回调时，使用 `auto n = gc::make<WindowsNotification>();`，设置 `n->onEvent` 后调用 `n->show(window, 标题, 正文)`。`WindowsNotification::Event` 包括 `Shown`、`Clicked`、`Dismissed`、`TimedOut`，以系统实际发出的事件为准。每个窗口保留一条活动通知。调用 `n->dismiss()`、新通知提交成功、系统通知结束或窗口关闭时，框架清理临时托盘图标；若系统没有返回结束事件，60 秒后清理。应用退出后不接收通知点击。

## Ink Tools

十六个独立的 Windows 应用共用 [InkTools](InkTools/) 中的窗口、工具栏和文件读写代码。需要支持 C++/WinRT 和 `winsqlite3` 的 Windows SDK。Git 图还需要把 Git for Windows 的 `git.exe` 加入 `PATH`。

```powershell
cmake --build build --config Release --target ink_tools -j 4
ctest --test-dir build -C Release -R '^ink_tool_' --output-on-failure
.\build\InkTools\Release\ink_code.exe .\InkTools\main.cpp
.\build\InkTools\Release\ink_git_graphview.exe .
.\build\InkTools\Release\ink_disk.exe .\ink
.\build\InkTools\Release\ink_kanban.exe
.\build\InkTools\Release\ink_files.exe .\InkTools .\InkTools\examples
.\build\InkTools\Release\ink_gantt.exe .\InkTools\examples\迭代计划.inkgantt
.\build\InkTools\Release\ink_charts.exe .\InkTools\examples\订单趋势.csv
.\build\InkTools\Release\ink_mind.exe .\InkTools\examples\发布大纲.md
.\build\InkTools\Release\ink_json.exe .\InkTools\examples\项目配置.json
```

在 `build\InkTools\Release\` 中直接启动程序，或传入本地文件路径。`Ctrl+O` 打开文件或仓库，支持保存的编辑器用 `Ctrl+S` 保存、`Ctrl+Shift+S` 另存。

| 程序 | 操作与格式 |
| --- | --- |
| `ink_code.exe` | 多标签 UTF-8 编辑器，打开上限 2 MiB。`Ctrl+F` 查找，`F3` 查找下一处，`Ctrl+空格` 补全关键词，`Ctrl+Tab` 切换标签。超过 15 万个 UTF-16 单元时关闭着色。 |
| `ink_db.exe` | SQLite 文件默认只读。单击表名查看数据，再点“表结构”查看字段。`Ctrl+Enter` 每次执行一条 SQL。启用写入后默认自动提交；显式事务需 `COMMIT` 或 `ROLLBACK`。CSV 仅导出结果表中显示的数据，最多 5000 行，BLOB 显示字节数。 |
| `ink_flow.exe` | 编辑 `.inkflow` 流程图。选中起点，点“连线”，再选终点；重复同一方向的连线可删除它。 |
| `ink_diff.exe` | 可传入左右两个 UTF-8 文件，每个最多 4 MiB。`F7` / `F8` 切换差异，`Enter` 将当前差异块从左合入右侧，`Ctrl+Z` 撤销，右侧结果另存。忽略换行风格差异，差异区过大会提示分段比较。 |
| `ink_svg_editor.exe` | 编辑基础 SVG：矩形、圆、椭圆、文字。使用无单位坐标和十六进制填充色。导入遇到路径、分组、变换、样式等暂不支持的内容时会提示并停止。保存时圆转为椭圆，XML 排版和注释不保留。 |
| `ink_pdf_reader.exe` | 用 Windows PDF 接口逐页渲染。`PageUp` / `PageDown` 翻页，输入页码回车跳转，`Ctrl+滚轮` 缩放，拖动平移。 |
| `ink_spreadsheet.exe` | 单表 UTF-8 CSV，最多 10000 行 × 256 列、8 MiB。点单元格在公式栏编辑，`Enter` 下移，`Tab` 右移，`Shift+滚轮` 横向滚动。支持四则运算、单元格引用、`=SUM(B2:B5)` 和 `=AVERAGE(B2:B5)`；保存保留公式。 |
| `ink_git_graphview.exe` | 传入本地仓库目录。只读显示最近 2500 条提交和父子关系，可按作者、分支、哈希或提交说明查找。`F5` 刷新。 |
| `ink_infinite_canvas.exe` | `.inkboard` 白板，支持便签、矩形、椭圆和自由笔迹。双击空白处添加便签，`Esc` 退出画笔。 |
| `ink_disk.exe` | 磁盘空间分析器。选择磁盘或文件夹，查看目录明细、前 200 个大文件、按扩展名汇总的大小和矩形树图。`Esc` 停止，`F5` 重新扫描，`Ctrl+S` 导出当前列表为 CSV。 |
| `ink_kanban.exe` | 看板任务管理。提供待办、进行中、待验收、已完成四列，支持任务编辑、拖动排序和换列、负责人、标签、优先级、截止日期、搜索筛选、归档、撤销重做和自动保存。文件使用 `.inkkanban` UTF-8 JSON。 |
| `ink_files.exe` | 双栏文件管理器，可传入两个目录。支持独立地址栏、前进后退、排序筛选、多选、后台复制与移动、新建目录、改名和删除。 |
| `ink_gantt.exe` | 项目甘特图，支持日、周、月刻度，任务条拖动、工期、负责人、进度、里程碑和前置任务。打开 `.inkgantt` 或导入 `.inkkanban`。 |
| `ink_charts.exe` | 图表设计器。导入或编辑 CSV，切换柱状图、折线图、面积图、堆叠柱、饼图和环形图。保存 `.inkchart` 或导出 SVG。 |
| `ink_mind.exe` | 双向自动布局的思维导图，支持拖放分支、折叠和配色。保存 `.inkmind`、导入导出 Markdown 大纲、导出 SVG。 |
| `ink_json.exe` | JSON 源码与结构树联动，支持校验、格式化、压缩、查找、节点增删改和复制路径。 |

Flow、SVG 和无限画布共用 [InfiniteCanvas](InkTools/InfiniteCanvas.h)。拖动空白处平移，滚轮以指针为中心缩放，拖动对象右下角调整大小，`0` 适应窗口。每份文档上限 3000 个对象、8 MiB。`.inkflow`、`.inkboard` 是 Ink 自定义 XML 格式。

### Ink Disk 统计方式

启动后单击盘符或用 `Ctrl+O` 选择目录，也可在命令行传入目录路径。扫描在后台读取目录元数据，停止扫描会保留上次完成的结果。单击列表或色块选中项目，双击或按 `Enter` 进入目录或在资源管理器中定位文件。`Backspace` 返回上一级，`Ctrl+C` 复制路径。大文件和文件类型按本次扫描的根目录汇总。

- **逻辑大小**按文件名逐项累加文件长度。**占用空间**使用 Windows 目录条目报告的分配字节数；在 NTFS 上，同一文件的多个硬链接只将占用计入首次遍历到的路径。
- 扫描跳过重解析点（包括符号链接、目录联接和部分云文件）并报告读取错误。磁盘概览使用系统的卷容量数据，包含文件系统自身的开销，可能与扫描汇总不同。扫描不会删除或修改文件。

### Ink Kanban

启动后会打开 `%LOCALAPPDATA%\Ink\Kanban\个人看板.inkkanban`；文件不存在时从空看板开始。也可以通过命令行传入 `.inkkanban` 文件，或使用工具栏的“打开”和“新建看板”。任务卡支持标题、说明、负责人、标签、截止日期、优先级和状态。拖动卡片可以调整顺序或移动到其他列，单击卡片打开编辑窗口。

- `Ctrl+N` 新建任务，`Ctrl+F` 聚焦搜索，`Ctrl+S` 保存，`Ctrl+Shift+S` 另存为，`Ctrl+Z` / `Ctrl+Y` 撤销或重做，`Esc` 取消编辑或清除筛选。
- 顶部筛选支持全部、高优先级、今日到期和已逾期；搜索会匹配标题、负责人、标签及任务说明。归档任务从主看板隐藏，可在“归档区”查看并恢复。
- 编辑时点“保存任务”或按 `Ctrl+Enter` 提交，未提交的草稿关闭前会提示确认。移动、归档和撤销等操作会自动保存。保存使用临时文件替换，并在发现当前文件被其他窗口修改时拒绝覆盖。单个看板限制为 8 MiB，当前会话中撤销和重做分别保留最多 40 条记录、16 MiB。
- [版本发布示例](InkTools/examples/版本发布.inkkanban) 包含 10 张示例卡片。体验时可先用“另存为”创建副本，保留原始示例。

### Ink Files

`Tab` 切换当前栏，`Ctrl+L` 输入路径，`Ctrl+F` 按名称筛选，`Esc` 清除筛选。单击列头排序，双击或按 `Enter` 打开，`Backspace` 返回上级，`F5` 刷新两栏。`Ctrl` / `Shift` 多选，`Ctrl+A` 全选当前筛选结果，`Ctrl+C` 复制路径。`F2` 改名，`F7` 新建目录，`F6` 移到对面。

复制和移动会预先检查目标重名及目录包含关系。一次可提交一批项目，执行期间可继续浏览，出现 Windows 进度窗口时可在其中取消。部分项目可能已经完成。移动和删除需要确认；删除向系统请求使用回收站，网络目录及部分卷可能永久删除。目录枚举和排序在界面线程进行。

### 项目、图表与思维导图

以下三个应用以带版本标识的 UTF-8 CSV 保存各自的项目文件，支持 `Ctrl+Z` / `Ctrl+Y` 撤销与重做。导入看板、CSV 数据或 Markdown 会生成一个待另存的新项目。项目文件上限 8 MiB。

- **Gantt**：在底部编辑所选任务，按 `Enter` 应用，`Esc` 放弃本次输入。工期按自然日计算，0 天为里程碑。拖任务条平移，拖右端改工期，`Shift+滚轮` 平移时间轴。前置编号填上方任务的行号，0 表示无依赖；时间冲突显示红线，需手动调整。最多 3000 项。导入看板时跳过归档卡，按截止日期安排 1 天，日期留空则用今天，已完成列记为 100%，其他列记为 0%。
- **Charts**：首行为列名，首列为分类，其后为 1 至 8 列数值，最多 1000 个分类、1 MiB。编辑标题、数据或配色即可预览。点击图例隐藏或显示系列；饼图和环形图通过图例选一个系列，最多 20 个分类，要求数值非负且总和大于零。设计文件内嵌 CSV，导出 SVG 尺寸为 1100 × 630。
- **Mind**：`Tab` 增加子主题，`Enter` 新增同级或结束改名，`F2` 编辑，`空格` 折叠，`Delete` 删除整支。拖到其他节点更换父级，滚轮缩放，拖空白处平移，`0` 适应窗口。Markdown 使用 `# 中心主题` 和 `- 子主题`，每级缩进两个空格。最多 2000 个节点、32 层子主题。Markdown 导出全部主题，SVG 仅导出可见分支。

### Ink JSON

单击结构树节点选中源码中的值。右下角输入合法 JSON 值（字符串需双引号）可以替换所选值，或向对象、数组追加子节点；对象还需填写键名。`Ctrl+F` 查找键或值，`F3` 下一处，`Ctrl+L` 格式化，`Ctrl+Shift+L` 压缩。格式转换保留键顺序、重复键、数字原文和转义。遇到语法错误时显示行列并阻止保存；原文件被外部修改时请另存。支持 UTF-8，最多 2 MiB、10 万个节点、96 层嵌套。

## ScreenTool

Windows 桌面工具箱，使用系统 SQLite 和 Windows OCR。需带 C++/WinRT、`winsqlite3` 的 Windows SDK。OCR 在本地运行，识别语言取决于 Windows 语言设置中已安装的文字识别组件。

```powershell
cmake --build build --config Release --target ScreenTool
.\build\ScreenTool\Release\ScreenTool.exe
```

| 工具 | 全局快捷键 | 操作 |
| --- | --- | --- |
| 待办事项 | | 输入后按 Enter 添加，点击事项切换完成状态，可编辑、删除和筛选。 |
| 桌面便签 | | 独立多行窗口自动保存内容、位置和大小。右键标题栏切换置顶。关闭后可从列表重新打开。 |
| OCR 截图 | `Ctrl+Alt+O` | 拖动框选后按 Enter 或双击选区识别，可复制结果或转成便签。Ctrl+S 保存 PNG，Esc 取消。 |
| 屏幕取色 | `Ctrl+Alt+I` | 方向键微调，单击或 Enter 复制 HEX，Esc 取消。可从记录复制 RGB。 |
| 剪贴板历史 | `Ctrl+Alt+V` | 默认关闭，开启后记录新复制的文字、位图和文件路径。搜索后点击或按 Enter 复制回剪贴板。 |
| 窗口置顶 | `Ctrl+Alt+P` | 快捷键切换前台窗口的置顶状态，也可从列表选择。退出时尝试恢复原来的置顶状态。 |
| 快捷启动 | `Ctrl+Alt+Space` | 搜索开始菜单快捷方式或添加本地文件，星标收藏，上下键选择，Enter 打开。 |

关闭主窗口时收起到托盘，左击托盘图标恢复，右击可新建便签、截屏、取色或退出。重启时恢复上次打开的便签。记录保存在 `%LOCALAPPDATA%\ScreenTool\data.db`。剪贴板历史和取色各保留最近 50 条未固定记录，清空时保留固定项。剪贴板单条上限为文字 1 MiB、位图或文件列表 16 MiB。分发时保留程序旁的 `LICENSE-Lucide.txt`。

## NetDiag

```powershell
cmake --build build --config Release --target NetDiag
.\build\NetDiag\Release\NetDiag.exe
```

启动时检测 `localhost`。输入单个主机名、IPv4 或 IPv6 地址，可选填 TCP 端口。Enter 开始检测，Esc 停止，F5 刷新网卡和 Windows IPv4 邻居缓存。右侧显示解析结果、TCP 连接状态、10 次 Ping 延迟和丢包率，支持复制报告。目标可能禁用 ICMP，应结合 TCP 检测结果判断。

## ScreenShot

Windows 截屏工具，启动后定格整个虚拟桌面，可跨显示器框选。拖动鼠标左键选择区域，拖动选区内部移动，拖动边缘或角点调整大小。放大镜显示指针所指像素的颜色，导出时只使用原始截图。

```powershell
cmake --build build --config Release --target ScreenShot
.\build\ScreenShot\Release\ScreenShot.exe
```

- 双击选区、Enter 或 Ctrl+C 复制到剪贴板。Ctrl+S 另存为 PNG。复制或保存成功后自动退出。
- Ctrl+A 选择全部显示器。没有选区时，复制和保存默认使用全屏。
- 方向键移动 1 像素，按住 Shift 移动 10 像素。
- 右键清除选区，再次右键或按 Esc 退出。

## MediaPlay

本地音视频播放器使用 FFmpeg 共享库解码，Direct2D 显示画面，XAudio2 输出声音。需要 Windows 10 或更新版本及 x64 版 FFmpeg 开发包。当前构建使用 [BtbN 的 LGPL 共享包](https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-lgpl-shared.zip)。解压后将 `FFMPEG_ROOT` 指向包含 bin、include 和 lib 的目录。缺少 SDK 时 CMake 跳过播放器，其他目标仍可编译。

```powershell
cmake -S . -B build -A x64 -DFFMPEG_ROOT="$PWD/build/ffmpeg/ffmpeg-master-latest-win64-lgpl-shared"
cmake --build build --config Release --target MediaPlay
.\build\MediaPlay\Release\MediaPlay.exe
```

支持从命令行传入一个本地文件路径，或用 Ctrl+O 打开文件。空格暂停或继续，左右方向键跳转 10 秒，上下方向键或滚轮调整音量，M 静音，F 或 F11 切换全屏，Esc 退出全屏。拖动进度条时显示目标时间，松开后跳转。

移动程序时请同时保留输出目录下的 FFmpeg DLL 和 LICENSE.txt。构建全部目标后运行 `ctest --test-dir build -C Release --output-on-failure` 可生成小型媒体样本并测试解码和窗口交互。

## RemoteDesk

`RemoteDeskServer` 是 Windows TCP 中转服务，默认端口为 `20000`。`RemoteDeskClient` 使用 ink 绘制窗口，复用 MediaPlay 的 `FFMPEG_ROOT`。缺少 FFmpeg SDK 时，服务端仍可单独构建。

```powershell
cmake --build build --config Release --target RemoteDeskServer RemoteDeskClient
Start-Process .\build\RemoteDeskServer\Release\RemoteDeskServer.exe -ArgumentList 20000
.\build\RemoteDeskClient\Release\RemoteDeskClient.exe 127.0.0.1 20000
```

在两台电脑上启动客户端，填写同一中转服务器的地址和端口。被控端点击「显示密码」，控制端输入对方的 6 位设备代码和本次启动生成的临时密码，点击「连接」。点击远程画面后可转发键盘输入，两端都可断开。命令行格式为 `RemoteDeskClient.exe [serverHost] [serverPort] [targetCode] [targetPass]`，同时指定目标代码和密码会自动发起连接。

主显示器经 DXGI 采集，H.264 编码优先使用 NVENC，支持 Media Foundation 和软件编码回退。接收端使用 D3D11VA 或软件解码，转换成 BGRA 后由 Direct2D 显示。移动客户端时需保留输出目录的 FFmpeg DLL 和许可证。共享协议位于 `RemoteDeskProtocol.h`，设备密码和会话数据通过明文 TCP 中转，适用于可信网络。

构建全部目标后可运行 `ctest --test-dir build -C Release -R remote_desk_tests --output-on-failure`。测试使用本机回环端口和合成画面，验证注册、密码校验、视频显示、输入转发及断开。

## ImageViewer

从项目根目录构建并启动图片查看器。省略图片路径时可通过「文件 → 打开」选择图片。

```powershell
cmake --build build --config Release --target ImageViewer
.\build\ImageViewer\Release\ImageViewer.exe ".\ink\asset\arrow-right.png"
```

滚轮缩放，按住鼠标右键拖动平移，单击右键打开图片菜单。底栏列出同一目录的图片。实际解码格式取决于本机 WIC 编解码器，动图显示首帧。

构建时工具栏图标会复制到程序旁的 `icons` 目录。移动程序时请保留该目录。只有点击「注册右键菜单」并确认后，程序才会在当前用户的资源管理器图片菜单中注册「用 ImageViewer 打开」。

## 窗口与回调

```cpp
#include "Core/App.h"
#include "Core/Window.h"
#include "View/Button.h"

int main() {
    auto window = gc::make<Window>();
    auto button = gc::make<Button>();
    button->setLabel("关闭");
    button->react();
    button->onClick = CLOSURE([=](MouseEvent*) { window->close(); });
    window->setRootView(button.get());
    window->setSize(360, 180);
    window->show();
    App_use()->runEventLoop();
}
```

- 在 UI 线程使用默认堆的 `gc::make<T>()` 创建 GUI 对象。局部 `gc::Ref<T>` 是根引用。成员用 `gc::Ref<Button> button{this};` 绑定到所在对象。
- 统一使用 `CLOSURE(lambda)` 创建回调。直接按值捕获的 `Ref` 会自动参与 GC 跟踪，例如 `CLOSURE([window] { window->close(); })`。
- `this` 和其他裸指针不会自动保活。成员函数内可写 `CLOSURE([self = pinRef(this)] { self->close(); })`。多个回调共用 `self` 时，可先写 `auto self = pinRef(this);`，再用 `[=]` 捕获。
- `get()` 返回借用指针。移除节点、替换成员或进入可能修改对象树的回调前，可用 `load()` 或列表的 `at(i)` 保留局部引用。`pinRef(p)` 只能用于仍存活且指针未发生基类偏移的受管对象。
- 应用持有已创建的窗口。调用 `close()` 释放原生窗口和渲染目标，最后一个窗口关闭后事件循环退出。定时器由 UI 事件循环推进。

## 模块和测试范围

`ink/Core` 保留 View、ViewBase、Node、Emitter 继承关系及 Canvas 接口。`ink/Canvas` 提供 Windows 实现。对话框、布局和控件分别位于 Dialog、Layout、View。Naga 仅包含所需的数学和字符串工具。未引入原工程的 RTTR 注册、URGC、NanoVG 和 Skia。

`ink/tests/gui.cpp` 验证节点复用、循环回收、按钮事件、定时器、隐藏窗口的布局与绘图、文字测量及图片解码。原生模态对话框、托盘菜单和拖放交互需另行手动验证。
