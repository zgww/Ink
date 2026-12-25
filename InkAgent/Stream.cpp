#include "Stream.h"
#include "Json.h"
#include <cmath>

namespace agent {
namespace {
string part(const JsonObject& obj, const wchar_t* key) {
    auto v = obj.GetNamedValue(key, nullptr);
    return !v || v.ValueType() == JsonValueType::Null ? "" : get(obj, key);
}
} // namespace

bool CompletionStream::push(std::string_view chunk) {
    bytes += chunk.size();
    require(bytes <= 8 * 1024 * 1024, "流式响应超过 8 MiB");
    for (char ch : chunk) {
        if (done) break;
        if (!detected) {
            if (ch == ' ' || ch == '\r' || ch == '\n' || ch == '\t') continue;
            // Some compatible gateways ignore stream=true and send a single JSON body.
            plain = ch == '{';
            detected = true;
        }
        if (plain) {
            require(json.size() < 512 * 1024, "模型响应超过 512 KiB");
            json += ch;
            continue;
        }
        if (ch == '\r' || ch == '\n') {
            if (ch != '\n' || !afterCR) readLine();
            afterCR = ch == '\r';
        } else {
            afterCR = false;
            require(line.size() + data.size() < 512 * 1024, "流式事件过大");
            line += ch;
        }
    }
    return done;
}
void CompletionStream::readLine() {
    if (line.starts_with("\xef\xbb\xbf")) line.erase(0, 3);
    if (line.empty()) {
        if (!data.empty()) dispatch();
        data.clear();
    } else if (line.starts_with("data:")) {
        if (!data.empty()) data += '\n';
        data.append(line, line.starts_with("data: ") ? 6 : 5);
    }
    line.clear(); // Ignore SSE comments, id, event and retry fields.
}
void CompletionStream::dispatch() {
    if (trim(data) == "[DONE]") { done = true; return; }
    try {
        auto obj = JsonObject::Parse(to_hstring(data));
        require(!obj.HasKey(L"error"), "模型服务在生成过程中返回错误，请重试");
        auto choices = obj.GetNamedArray(L"choices");
        if (!choices.Size()) return; // Optional usage event.
        auto choice = choices.GetObjectAt(0);
        if (choice.GetNamedNumber(L"index", 0) != 0) return;
        require(reason.empty(), "模型在结束标记后继续输出");
        reason = part(choice, L"finish_reason");
        auto value = choice.GetNamedValue(L"delta", nullptr);
        if (!value || value.ValueType() == JsonValueType::Null) return;
        auto delta = value.GetObject();
        auto piece = part(delta, L"content");
        if (!piece.empty()) {
            require(text.size() + piece.size() <= 65536, "模型回复超过 64 KiB");
            text += piece;
            if (onText) onText(piece);
        }
        auto tools = delta.GetNamedValue(L"tool_calls", nullptr);
        if (!tools || tools.ValueType() == JsonValueType::Null) return;
        for (auto item : tools.GetArray()) {
            auto call = item.GetObject();
            auto index = call.GetNamedNumber(L"index");
            require(index >= 0 && index < 12 && index == std::floor(index), "流式工具编号无效");
            if (calls.size() <= size_t(index)) calls.resize(size_t(index) + 1);
            auto& target = calls[size_t(index)];
            auto type = part(call, L"type");
            require(type.empty() || type == "function", "不支持此工具类型");
            target.id += part(call, L"id");
            auto fn = call.GetNamedValue(L"function", nullptr);
            if (fn && fn.ValueType() != JsonValueType::Null) {
                target.name += part(fn.GetObject(), L"name");
                target.arguments += part(fn.GetObject(), L"arguments");
            }
            require(target.id.size() <= 256 && target.name.size() <= 64 && target.arguments.size() <= 65536,
                    "流式工具参数过长");
        }
    } catch (const winrt::hresult_error&) {
        throw std::runtime_error("流式响应格式无效，请确认服务支持 Chat Completions 流式输出");
    }
}
string CompletionStream::finish() {
    if (plain) return std::move(json);
    if (!line.empty()) readLine();
    if (!data.empty()) dispatch();
    require(done || !reason.empty(), "流式回复中断，未收到结束标记，请重试");
    require(reason != "tool_calls" || !calls.empty(), "模型未返回完整工具调用");
    JsonObject response, choice, message;
    JsonArray choices, tools;
    put(message, L"content", text);
    for (auto& call : calls) {
        require(!call.id.empty() && !call.name.empty(), "流式工具调用不完整");
        JsonObject item, fn;
        put(item, L"id", call.id);
        put(item, L"type", "function");
        put(fn, L"name", call.name);
        put(fn, L"arguments", call.arguments);
        item.SetNamedValue(L"function", fn);
        tools.Append(item);
    }
    if (tools.Size()) message.SetNamedValue(L"tool_calls", tools);
    choice.SetNamedValue(L"message", message);
    put(choice, L"finish_reason", reason);
    choices.Append(choice);
    response.SetNamedValue(L"choices", choices);
    return winrt::to_string(response.Stringify());
}
} // namespace agent
