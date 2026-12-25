# Ink RPA

Windows 桌面流程编辑器。用 Ink 的 `LayoutLinear`、`ScrollArea` 和 `RN/REND` 构建界面。流程文件为 UTF-8 JSON，打开文件只会载入编辑器。

## 快速体验

1. 点击 **载入文字输入示例**。在右侧修改要输入的文字，参数会自动应用到当前步骤。
2. 点击 **模拟运行**，观察步骤高亮和日志。模拟会校验参数，每步用 350 毫秒展示顺序，不会操作桌面，也不会验证目标程序或窗口是否存在。
3. 如果要实际试跑，先打开空白记事本。点击 **运行**，确认后在 3 秒内切换到空白文档。流程先等待 1 秒，再输入文字并发送 End。
4. 使用 **F8** 停止实际运行。暂停后点击 **继续** 会留出 3 秒切换窗口。停止只能取消后续操作，已经发出的输入无法撤回。

## 编辑流程

- 从动作库追加步骤，选中后可上移、下移、复制、删除，或在右侧更改参数。每个流程最多 500 步，整体循环 1–100 次。
- 鼠标动作使用当前显示器排列下的屏幕像素坐标，支持负坐标。点击 **3 秒后拾取鼠标位置**，移到目标上方等待即可。移动窗口或更改缩放后请重新拾取。
- 键盘输入发给当时的前台窗口。按键支持英文字母、数字、Enter、Tab、Esc、Space、Backspace、Delete、Home、End、PageUp、PageDown、方向键及 Ctrl、Shift、Alt 组合。权限不同的目标应用可能拒绝输入。
- 时间单位为毫秒，范围 0–3600000。普通动作完成后等待，等待动作只等待一次。实际时间受窗口消息循环和系统负载影响。
- 启动程序仅接受本机固定磁盘上的 `.exe` 完整路径。截图会把整个虚拟桌面写入系统“图片”目录的 `InkRpa` 子目录，格式为 BMP。
- 文件中的文字、路径、坐标均以明文存储。请勿写入密码等敏感信息。运行外部流程前请检查全部步骤及循环次数，尤其是程序路径和截图操作。

## 构建与测试

在仓库根目录使用 Visual Studio C++20 和 Windows SDK：

```powershell
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --config Release --target ink_rpa ink_rpa_tests -j 4
ctest --test-dir build -C Release -R '^ink_rpa_tests$' --output-on-failure
.\build\InkRpa\Release\ink_rpa.exe
```

`Workflow.cpp` 负责文件格式、校验和调度，`Desktop.cpp` 负责 Windows 桌面操作，`Rpa.cpp` 包含编辑器和窗口事件。测试使用独立窗口和模拟执行回调，不向其他程序发送输入。
