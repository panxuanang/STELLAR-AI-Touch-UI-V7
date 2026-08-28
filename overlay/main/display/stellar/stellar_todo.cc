#include "stellar_todo.h"

#include "mcp_server.h"
#include "settings.h"

#include <cJSON.h>
#include <algorithm>
#include <cstdio>
#include <sstream>
#include <utility>

namespace {
constexpr const char* kNamespace = "stellar_todo";
constexpr const char* kItemsKey = "items";
constexpr size_t kMaxItems = 8;

bool SameLocalDay(std::time_t a, std::time_t b) {
    std::tm ta = {};
    std::tm tb = {};
    localtime_r(&a, &ta);
    localtime_r(&b, &tb);
    return ta.tm_year == tb.tm_year && ta.tm_yday == tb.tm_yday;
}
}

StellarTodoStore& StellarTodoStore::GetInstance() {
    static StellarTodoStore instance;
    return instance;
}

StellarTodoStore::StellarTodoStore() {
    std::lock_guard<std::mutex> lock(mutex_);
    LoadLocked();
}

std::string StellarTodoStore::Trim(const std::string& value) {
    const auto begin = value.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        return "";
    }
    const auto end = value.find_last_not_of(" \t\r\n");
    return value.substr(begin, end - begin + 1);
}

std::string StellarTodoStore::Utf8Prefix(const std::string& value, size_t max_chars) {
    size_t pos = 0;
    size_t count = 0;
    while (pos < value.size() && count < max_chars) {
        const unsigned char c = static_cast<unsigned char>(value[pos]);
        size_t width = 1;
        if ((c & 0xE0) == 0xC0) {
            width = 2;
        } else if ((c & 0xF0) == 0xE0) {
            width = 3;
        } else if ((c & 0xF8) == 0xF0) {
            width = 4;
        }
        if (pos + width > value.size()) {
            break;
        }
        pos += width;
        ++count;
    }
    return value.substr(0, pos);
}

bool StellarTodoStore::IsClockReady(std::time_t now) {
    std::tm local = {};
    localtime_r(&now, &local);
    return local.tm_year + 1900 >= 2024;
}

std::string StellarTodoStore::FormatLocal(std::time_t value, const char* format) {
    std::tm local = {};
    localtime_r(&value, &local);
    char buffer[48] = {};
    std::strftime(buffer, sizeof(buffer), format, &local);
    return buffer;
}

bool StellarTodoStore::ParseDueTime(const std::string& due_time, std::time_t* out) {
    if (out == nullptr) {
        return false;
    }
    std::string normalized = Trim(due_time);
    std::replace(normalized.begin(), normalized.end(), '/', '-');
    std::replace(normalized.begin(), normalized.end(), 'T', ' ');

    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    if (std::sscanf(normalized.c_str(), "%d-%d-%d %d:%d", &year, &month, &day, &hour, &minute) != 5) {
        return false;
    }
    if (year < 2024 || year > 2037 || month < 1 || month > 12 || day < 1 || day > 31 ||
        hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        return false;
    }

    std::tm local = {};
    local.tm_year = year - 1900;
    local.tm_mon = month - 1;
    local.tm_mday = day;
    local.tm_hour = hour;
    local.tm_min = minute;
    local.tm_sec = 0;
    local.tm_isdst = -1;
    const std::time_t parsed = std::mktime(&local);
    if (parsed <= 0) {
        return false;
    }

    std::tm verify = {};
    localtime_r(&parsed, &verify);
    if (verify.tm_year != year - 1900 || verify.tm_mon != month - 1 || verify.tm_mday != day ||
        verify.tm_hour != hour || verify.tm_min != minute) {
        return false;
    }

    *out = parsed;
    return true;
}

void StellarTodoStore::LoadLocked() {
    items_.clear();
    next_id_ = 1;

    Settings settings(kNamespace, false);
    const std::string serialized = settings.GetString(kItemsKey, "");
    if (serialized.empty()) {
        return;
    }

    cJSON* root = cJSON_Parse(serialized.c_str());
    if (!cJSON_IsArray(root)) {
        if (root != nullptr) {
            cJSON_Delete(root);
        }
        return;
    }

    cJSON* item = nullptr;
    cJSON_ArrayForEach(item, root) {
        cJSON* id = cJSON_GetObjectItem(item, "id");
        cJSON* text = cJSON_GetObjectItem(item, "text");
        cJSON* due = cJSON_GetObjectItem(item, "due");
        if (!cJSON_IsNumber(id) || !cJSON_IsString(text) || !cJSON_IsNumber(due)) {
            continue;
        }
        StellarTodoItem entry;
        entry.id = id->valueint;
        entry.text = text->valuestring;
        entry.due = static_cast<std::time_t>(due->valuedouble);
        if (entry.id <= 0 || entry.text.empty() || entry.due <= 0) {
            continue;
        }
        items_.push_back(std::move(entry));
        next_id_ = std::max(next_id_, items_.back().id + 1);
    }
    cJSON_Delete(root);

    const std::time_t now = std::time(nullptr);
    if (PurgeExpiredLocked(now)) {
        SaveLocked();
    }
}

void StellarTodoStore::SaveLocked() {
    cJSON* root = cJSON_CreateArray();
    for (const auto& entry : items_) {
        cJSON* item = cJSON_CreateObject();
        cJSON_AddNumberToObject(item, "id", entry.id);
        cJSON_AddStringToObject(item, "text", entry.text.c_str());
        cJSON_AddNumberToObject(item, "due", static_cast<double>(entry.due));
        cJSON_AddItemToArray(root, item);
    }
    char* json = cJSON_PrintUnformatted(root);
    if (json != nullptr) {
        Settings settings(kNamespace, true);
        settings.SetString(kItemsKey, json);
        cJSON_free(json);
    }
    cJSON_Delete(root);
}

bool StellarTodoStore::PurgeExpiredLocked(std::time_t now) {
    if (!IsClockReady(now)) {
        return false;
    }
    const size_t old_size = items_.size();
    items_.erase(std::remove_if(items_.begin(), items_.end(), [now](const StellarTodoItem& entry) {
        return entry.due <= now;
    }), items_.end());
    return items_.size() != old_size;
}

std::string StellarTodoStore::Add(const std::string& text, const std::string& due_time) {
    const std::string clean_text = Trim(text);
    if (clean_text.empty()) {
        return "待办内容不能为空";
    }

    const std::time_t now = std::time(nullptr);
    if (!IsClockReady(now)) {
        return "设备时间尚未同步，请稍后再添加待办";
    }

    std::time_t due = 0;
    if (!ParseDueTime(due_time, &due)) {
        return "时间格式错误，请使用 YYYY-MM-DD HH:MM";
    }
    if (due <= now) {
        return "这个待办的时间已经过去，没有添加";
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (PurgeExpiredLocked(now)) {
        SaveLocked();
    }
    if (items_.size() >= kMaxItems) {
        return "待办已满，请先完成或删除一条";
    }

    StellarTodoItem entry;
    entry.id = next_id_++;
    entry.text = Utf8Prefix(clean_text, 28);
    entry.due = due;
    items_.push_back(std::move(entry));
    std::sort(items_.begin(), items_.end(), [](const StellarTodoItem& a, const StellarTodoItem& b) {
        return a.due < b.due;
    });
    SaveLocked();

    return "已添加待办：" + clean_text + "，到期时间 " + FormatLocal(due, "%Y-%m-%d %H:%M");
}

std::string StellarTodoStore::Remove(const std::string& match) {
    const std::string clean_match = Trim(match);
    if (clean_match.empty()) {
        return "请说明要删除哪条待办";
    }

    std::lock_guard<std::mutex> lock(mutex_);
    const std::time_t now = std::time(nullptr);
    if (PurgeExpiredLocked(now)) {
        SaveLocked();
    }

    auto it = std::find_if(items_.begin(), items_.end(), [&clean_match](const StellarTodoItem& entry) {
        return entry.text.find(clean_match) != std::string::npos || clean_match.find(entry.text) != std::string::npos;
    });
    if (it == items_.end()) {
        return "没有找到匹配的待办";
    }
    const std::string removed = it->text;
    items_.erase(it);
    SaveLocked();
    return "已删除待办：" + removed;
}

std::string StellarTodoStore::Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    items_.clear();
    SaveLocked();
    return "已清空所有待办";
}

std::string StellarTodoStore::ListForAssistant() {
    const std::time_t now = std::time(nullptr);
    std::lock_guard<std::mutex> lock(mutex_);
    if (PurgeExpiredLocked(now)) {
        SaveLocked();
    }

    std::ostringstream out;
    if (IsClockReady(now)) {
        out << "当前设备本地时间：" << FormatLocal(now, "%Y-%m-%d %H:%M") << "\n";
    } else {
        out << "当前设备时间尚未同步\n";
    }
    if (items_.empty()) {
        out << "当前没有待办";
        return out.str();
    }
    out << "当前待办：\n";
    for (const auto& entry : items_) {
        out << "- " << FormatLocal(entry.due, "%Y-%m-%d %H:%M") << " " << entry.text << "\n";
    }
    return out.str();
}

std::string StellarTodoStore::GetTodayDisplayText() {
    const std::time_t now = std::time(nullptr);
    if (!IsClockReady(now)) {
        return "时间同步中";
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (PurgeExpiredLocked(now)) {
        SaveLocked();
    }

    std::ostringstream out;
    int shown = 0;
    int future_count = 0;
    for (const auto& entry : items_) {
        if (SameLocalDay(entry.due, now)) {
            if (shown < 2) {
                if (shown > 0) {
                    out << "\n";
                }
                out << FormatLocal(entry.due, "%H:%M") << " " << Utf8Prefix(entry.text, 5);
                ++shown;
            }
        } else if (entry.due > now) {
            ++future_count;
        }
    }

    if (shown > 0) {
        return out.str();
    }
    if (future_count > 0) {
        return "今日暂无\n未来待办 " + std::to_string(future_count) + " 项";
    }
    return "暂无待办\n对我说：添加待办";
}

void StellarTodoStore::RegisterMcpTools(McpServer& server) {
    server.AddTool(
        "self.stellar.todo.list",
        "Get the device local time and active STELLAR todos. Call this first when the user uses relative time such as today, tomorrow, or later tonight.",
        PropertyList(),
        [](const PropertyList&) -> ReturnValue {
            return StellarTodoStore::GetInstance().ListForAssistant();
        });

    server.AddTool(
        "self.stellar.todo.add",
        "Add a todo only when the user explicitly asks to remember/add a todo. due_time must be device local time in YYYY-MM-DD HH:MM. If the user did not provide a due time, ask them for one instead of calling this tool. The todo disappears automatically after its due time.",
        PropertyList({
            Property("text", kPropertyTypeString),
            Property("due_time", kPropertyTypeString),
        }),
        [](const PropertyList& properties) -> ReturnValue {
            return StellarTodoStore::GetInstance().Add(
                properties["text"].value<std::string>(),
                properties["due_time"].value<std::string>());
        });

    server.AddTool(
        "self.stellar.todo.remove",
        "Remove or complete a STELLAR todo when the user explicitly asks to cancel, delete, or mark it done.",
        PropertyList({Property("match", kPropertyTypeString)}),
        [](const PropertyList& properties) -> ReturnValue {
            return StellarTodoStore::GetInstance().Remove(properties["match"].value<std::string>());
        });

    server.AddTool(
        "self.stellar.todo.clear",
        "Clear all STELLAR todos only when the user explicitly asks to clear all todos.",
        PropertyList(),
        [](const PropertyList&) -> ReturnValue {
            return StellarTodoStore::GetInstance().Clear();
        });
}
