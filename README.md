# ink

Windows C++20 GUI 静态库。窗口使用 Win32，绘图用 Direct2D，文字用 DirectWrite，PNG 解码用 WIC。Direct3D 硬件设备创建失败时会尝试 WARP。

## 构建和测试

在本目录运行，需安装 CMake、MSVC 和 Windows SDK。

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

调试时将两处 Release 换成 Debug。应用通过 CMake 的 `target_link_libraries(my_app PRIVATE ink)` 链接，目标会传递 gc 和 Windows 库依赖。树控件从工作目录的 `asset` 子目录读取箭头 PNG，CMake 配置时会将其复制到 `build/ink/asset`。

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
