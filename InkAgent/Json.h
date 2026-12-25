#pragma once
#include "Agent.h"
#include <windows.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace agent {
using namespace winrt::Windows::Data::Json;
using winrt::to_hstring;
inline void require(bool condition, const char* error) {
    if (!condition) throw std::runtime_error(error);
}
inline void put(const JsonObject& obj, const wchar_t* name, const string& value) {
    obj.SetNamedValue(name, JsonValue::CreateStringValue(to_hstring(value)));
}
inline string get(const JsonObject& obj, const wchar_t* name, size_t limit = 65536) {
    auto s = winrt::to_string(obj.GetNamedString(name));
    require(s.size() <= limit && s.find('\0') == string::npos, "字段过长或含无效字符");
    return s;
}
} // namespace agent
