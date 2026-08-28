#pragma once

#include <ctime>
#include <string>
#include <vector>
#include <mutex>

class McpServer;

struct StellarTodoItem {
    int id = 0;
    std::string text;
    std::time_t due = 0;
};

class StellarTodoStore {
public:
    static StellarTodoStore& GetInstance();

    static void RegisterMcpTools(McpServer& server);

    std::string Add(const std::string& text, const std::string& due_time);
    std::string Remove(const std::string& match);
    std::string Clear();
    std::string ListForAssistant();
    std::string GetTodayDisplayText();

private:
    StellarTodoStore();

    std::mutex mutex_;
    std::vector<StellarTodoItem> items_;
    int next_id_ = 1;

    void LoadLocked();
    void SaveLocked();
    bool PurgeExpiredLocked(std::time_t now);
    static bool IsClockReady(std::time_t now);
    static bool ParseDueTime(const std::string& due_time, std::time_t* out);
    static std::string FormatLocal(std::time_t value, const char* format);
    static std::string Trim(const std::string& value);
    static std::string Utf8Prefix(const std::string& value, size_t max_chars);
};
