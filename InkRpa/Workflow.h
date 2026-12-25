#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace rpa {
enum class Kind { Move, Click, Double, Right, Text, Key, Wait, Launch, Capture };
struct Action { Kind kind; const char* id; const char* label; const char* hint; };
inline constexpr Action actions[] = {
    {Kind::Move, "move", "移动鼠标", "移动到指定的屏幕坐标。"},
    {Kind::Click, "click", "鼠标单击", "在指定位置点击鼠标左键。"},
    {Kind::Double, "doubleClick", "鼠标双击", "在指定位置连续点击两次左键。"},
    {Kind::Right, "rightClick", "鼠标右击", "在指定位置点击鼠标右键。"},
    {Kind::Text, "text", "输入文字", "向前台窗口输入文字。请先聚焦输入框，避免填写敏感信息。"},
    {Kind::Key, "key", "发送按键", "支持 Enter、Tab、Esc、方向键和组合键，例如 Ctrl+A、Ctrl+Shift+S。"},
    {Kind::Wait, "wait", "等待", "暂停指定时间后再继续流程。"},
    {Kind::Launch, "launch", "启动程序", "选择本机的 .exe 文件。程序启动后可插入等待步骤。"},
    {Kind::Capture, "capture", "屏幕截图", "将整个桌面保存到系统图片目录下的 InkRpa 文件夹。"}
};
struct Step {
    Kind kind;
    std::string name, value, x, y, delay;
    explicit Step(Kind kind);
    const Action& action() const { return actions[static_cast<int>(kind)]; }
    bool mouse() const { return kind <= Kind::Right; }
    std::string detail() const;
    std::string error() const;
    bool operator==(const Step&) const = default;
};
struct Workflow {
    std::vector<Step> steps;
    int repeats = 1;
    std::string encode() const;
    static Workflow decode(const std::string& json);
    void save(const std::filesystem::path& path) const;
    static Workflow load(const std::filesystem::path& path);
    bool operator==(const Workflow&) const = default;
};
std::vector<unsigned short> chord(std::string text);
struct Runner {
    using Execute = std::function<std::string(const Step&)>;
    bool active = false, paused = false, preview = false;
    int index = -1, round = 1, completed = 0;
    std::string status = "就绪";
    std::vector<std::string> log;
    bool start(const Workflow& flow, bool simulate, uint64_t now);
    void advance(uint64_t now, const Execute& execute);
    void pause(uint64_t now);
    void stop(const std::string& reason = "已停止");
private:
    Workflow plan;
    uint64_t due = 0, remaining = 0;
    bool waiting = false;
    void record(const std::string& message);
};
}
