#include "stellar_display.h"

#include "stellar_chat_avatar.h"
#include "stellar_home_bg.h"
#include "stellar_todo.h"
#include "application.h"
#include "device_state.h"

#include <esp_log.h>
#include <esp_timer.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace {
constexpr const char* TAG = "StellarV7";

// V7 keeps the actual 3.5-inch panel readable: concise text, 16px board font,
// one integrated background on the desktop, and a fixed large reading area in chat.
constexpr uint32_t kPageBg = 0xF8F7FE;
constexpr uint32_t kPaper = 0xFFFFFF;
constexpr uint32_t kInk = 0x3B3E68;
constexpr uint32_t kMuted = 0x777A9A;
constexpr uint32_t kPurple = 0x7E70E8;
constexpr uint32_t kBlue = 0x729DEB;
constexpr uint32_t kGreen = 0x55AA82;
constexpr uint32_t kRed = 0xD86C7C;
constexpr uint32_t kLine = 0xE4E0F2;

constexpr int kScrollDelayMs = 2000;
constexpr int kScrollMsPerPixel = 120;
constexpr int64_t kReturnHomeDelayUs = 4500000LL;
constexpr int64_t kReturnAfterScrollUs = 2000000LL;
constexpr int64_t kCancelReturnDelayUs = 1500000LL;

lv_obj_t* MakePanel(lv_obj_t* parent, int x, int y, int w, int h, uint32_t bg,
                    uint32_t border, int radius = 16, lv_opa_t opacity = LV_OPA_90) {
    lv_obj_t* panel = lv_obj_create(parent);
    lv_obj_set_pos(panel, x, y);
    lv_obj_set_size(panel, w, h);
    lv_obj_set_style_radius(panel, radius, 0);
    lv_obj_set_style_bg_color(panel, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(panel, opacity, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(border), 0);
    lv_obj_set_style_border_opa(panel, LV_OPA_50, 0);
    lv_obj_set_style_border_width(panel, 1, 0);
    lv_obj_set_style_pad_all(panel, 0, 0);
    lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    return panel;
}

lv_obj_t* MakeLabel(lv_obj_t* parent, const char* text, int x, int y, int w,
                    uint32_t color, lv_text_align_t align = LV_TEXT_ALIGN_LEFT) {
    lv_obj_t* label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_width(label, w);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(label, align, 0);
    // Never pin a raw runtime font pointer. The board font is selected in CMake
    // and labels inherit the current screen font, so xiaozhi can safely load assets.
    return label;
}

void MakeDot(lv_obj_t* parent, int x, int y, uint32_t color, int size = 6) {
    lv_obj_t* dot = lv_obj_create(parent);
    lv_obj_set_pos(dot, x, y);
    lv_obj_set_size(dot, size, size);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(dot, 0, 0);
    lv_obj_set_style_pad_all(dot, 0, 0);
    lv_obj_remove_flag(dot, LV_OBJ_FLAG_SCROLLABLE);
}

const char* StateText(DeviceState state) {
    switch (state) {
        case kDeviceStateStarting: return "启动中";
        case kDeviceStateWifiConfiguring: return "等待配网";
        case kDeviceStateIdle: return "待命中";
        case kDeviceStateConnecting: return "连接中";
        case kDeviceStateListening: return "正在聆听";
        case kDeviceStateSpeaking: return "正在回答";
        case kDeviceStateNotifying: return "消息提醒";
        case kDeviceStateUpgrading: return "正在升级";
        case kDeviceStateActivating: return "正在激活";
        case kDeviceStateAudioTesting: return "音频测试";
        case kDeviceStateFatalError: return "系统异常";
        default: return "待命中";
    }
}

uint32_t StateColor(DeviceState state) {
    if (state == kDeviceStateIdle) return kGreen;
    if (state == kDeviceStateListening) return kBlue;
    if (state == kDeviceStateSpeaking) return kPurple;
    if (state == kDeviceStateFatalError) return kRed;
    return kMuted;
}

const char* WeekdayText(int wday) {
    static const char* kWeekdays[] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};
    if (wday < 0 || wday > 6) return "";
    return kWeekdays[wday];
}

bool IsConversingState(DeviceState state) {
    return state == kDeviceStateConnecting || state == kDeviceStateListening ||
           state == kDeviceStateSpeaking;
}
}  // namespace

void StellarDisplay::SetupUI() {
    // Keep native xiaozhi objects behind our opaque layers so framework theme,
    // font, power and notification code still has the objects it expects.
    LcdDisplay::SetupUI();

    {
        DisplayLockGuard lock(this);
        BuildHomeUI();
        BuildChatUI();
        // Boot invariant: desktop MUST be the visible default page.
        conversation_active_ = false;
        suppress_chat_until_idle_ = false;
        return_home_deadline_us_ = 0;
        scroll_finish_deadline_us_ = 0;
        ShowHomeInternal();
    }

    last_device_state_ = Application::GetInstance().GetDeviceState();
    UpdateHomeInfo();
    ESP_LOGI(TAG, "星语伴侣 Touch UI V7 创建完成：默认桌面");
}

void StellarDisplay::BuildHomeUI() {
    lv_obj_t* screen = lv_screen_active();

    home_layer_ = lv_obj_create(screen);
    lv_obj_set_pos(home_layer_, 0, 0);
    lv_obj_set_size(home_layer_, width_, height_);
    lv_obj_set_style_radius(home_layer_, 0, 0);
    lv_obj_set_style_bg_color(home_layer_, lv_color_hex(kPageBg), 0);
    lv_obj_set_style_bg_opa(home_layer_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(home_layer_, 0, 0);
    lv_obj_set_style_pad_all(home_layer_, 0, 0);
    lv_obj_set_scrollbar_mode(home_layer_, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(home_layer_, LV_OBJ_FLAG_SCROLLABLE);

    // V7 desktop uses the exact composition approved on the 3.5-inch mock-up:
    // three soft glass panels around the companion plus one full-width bottom
    // conversation bar. The panel artwork is baked into this 480x320 asset so
    // the cards visually belong to the room/character instead of looking like
    // four separate white boxes.
    home_background_ = lv_image_create(home_layer_);
    lv_image_set_src(home_background_, &stellar_home_bg);
    lv_obj_set_pos(home_background_, 0, 0);

    // Top-left: date / time. Keep only three short lines for real-device readability.
    date_label_ = MakeLabel(home_layer_, "日期同步中", 31, 43, 126, kInk);
    lv_label_set_long_mode(date_label_, LV_LABEL_LONG_CLIP);
    time_label_ = MakeLabel(home_layer_, "--:--", 30, 69, 128, kInk, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_style_text_letter_space(time_label_, 2, 0);
    MakeLabel(home_layer_, "今天也要开心～", 29, 108, 132, kMuted, LV_TEXT_ALIGN_CENTER);

    // Top-right: weather. Until a real provider is connected, never invent values.
    MakeDot(home_layer_, 350, 48, kBlue, 6);
    MakeLabel(home_layer_, "天气", 364, 41, 78, kInk);
    weather_value_label_ = MakeLabel(home_layer_, "--°C", 348, 72, 100, kBlue,
                                     LV_TEXT_ALIGN_CENTER);
    weather_hint_label_ = MakeLabel(home_layer_, "等待数据", 346, 104, 104, kMuted,
                                    LV_TEXT_ALIGN_CENTER);

    // Mid-right: real persistent todos only. Entries are created by the MCP todo
    // tools after the user explicitly asks Star Voice to add/remind something.
    MakeDot(home_layer_, 350, 158, 0xE2A55C, 6);
    MakeLabel(home_layer_, "今日待办", 364, 151, 92, kInk);
    todo_value_label_ = MakeLabel(home_layer_, "暂无待办\n对我说：添加待办",
                                  347, 184, 108, kMuted, LV_TEXT_ALIGN_CENTER);
    lv_label_set_long_mode(todo_value_label_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(todo_value_label_, 3, 0);

    // Bottom: one long conversation entry, replacing the old left-lower AI card.
    // This is deliberately a large hit target because the touch panel is imprecise.
    MakeDot(home_layer_, 46, 296, kPurple, 7);
    MakeLabel(home_layer_, "AI 助手", 60, 287, 68, kInk);
    ai_state_label_ = MakeLabel(home_layer_, "待命中", 126, 287, 78, kGreen,
                                LV_TEXT_ALIGN_CENTER);
    MakeLabel(home_layer_, "点击开始对话", 265, 287, 150, kPurple, LV_TEXT_ALIGN_CENTER);

    lv_obj_t* bottom_hit = lv_obj_create(home_layer_);
    lv_obj_set_pos(bottom_hit, 18, 276);
    lv_obj_set_size(bottom_hit, 444, 42);
    lv_obj_set_style_bg_opa(bottom_hit, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(bottom_hit, 0, 0);
    lv_obj_set_style_pad_all(bottom_hit, 0, 0);
    lv_obj_remove_flag(bottom_hit, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(bottom_hit, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(bottom_hit, TalkEventCallback, LV_EVENT_CLICKED, this);

    // The character itself remains another large entry target. Keep it away from
    // the three information panels to reduce accidental activation.
    home_tap_zone_ = lv_obj_create(home_layer_);
    lv_obj_set_pos(home_tap_zone_, 176, 34);
    lv_obj_set_size(home_tap_zone_, 150, 232);
    lv_obj_set_style_bg_opa(home_tap_zone_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(home_tap_zone_, 0, 0);
    lv_obj_set_style_pad_all(home_tap_zone_, 0, 0);
    lv_obj_remove_flag(home_tap_zone_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(home_tap_zone_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(home_tap_zone_, TalkEventCallback, LV_EVENT_CLICKED, this);
}

void StellarDisplay::BuildChatUI() {
    lv_obj_t* screen = lv_screen_active();

    chat_layer_ = lv_obj_create(screen);
    lv_obj_set_pos(chat_layer_, 0, 0);
    lv_obj_set_size(chat_layer_, width_, height_);
    lv_obj_set_style_radius(chat_layer_, 0, 0);
    lv_obj_set_style_bg_color(chat_layer_, lv_color_hex(kPageBg), 0);
    lv_obj_set_style_bg_opa(chat_layer_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(chat_layer_, 0, 0);
    lv_obj_set_style_pad_all(chat_layer_, 0, 0);
    lv_obj_set_scrollbar_mode(chat_layer_, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(chat_layer_, LV_OBJ_FLAG_SCROLLABLE);

    // Header follows the user's preferred second reference image.
    lv_obj_t* header = MakePanel(chat_layer_, 6, 6, 468, 36, 0xF7F8FF, 0xD9DCF5, 15, LV_OPA_COVER);
    MakeDot(header, 11, 14, kBlue, 7);
    chat_header_label_ = MakeLabel(header, "正在与星语对话...", 25, 6, 228, kInk);
    chat_timer_label_ = MakeLabel(header, "00:00", 282, 6, 70, kInk, LV_TEXT_ALIGN_CENTER);

    chat_home_button_ = MakePanel(header, 358, 3, 102, 28, 0xFFFFFF, 0xDDD8F3, 14, LV_OPA_COVER);
    MakeLabel(chat_home_button_, "返回首页", 8, 4, 86, kPurple, LV_TEXT_ALIGN_CENTER);
    lv_obj_add_flag(chat_home_button_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(chat_home_button_, HomeEventCallback, LV_EVENT_CLICKED, this);

    // Fixed large reading area: no layout jump while the AI is speaking.
    lv_obj_t* answer_panel = MakePanel(chat_layer_, 6, 48, 354, 226, kPaper, 0xE0DDF2, 17, LV_OPA_COVER);
    MakeDot(answer_panel, 13, 14, kPurple, 7);
    chat_title_label_ = MakeLabel(answer_panel, "星语", 29, 7, 100, kPurple);

    chat_text_box_ = lv_obj_create(answer_panel);
    lv_obj_set_pos(chat_text_box_, 13, 38);
    lv_obj_set_size(chat_text_box_, 328, 176);
    lv_obj_set_style_bg_color(chat_text_box_, lv_color_hex(0xFCFCFF), 0);
    lv_obj_set_style_bg_opa(chat_text_box_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(chat_text_box_, lv_color_hex(0xEFECF7), 0);
    lv_obj_set_style_border_opa(chat_text_box_, LV_OPA_50, 0);
    lv_obj_set_style_border_width(chat_text_box_, 1, 0);
    lv_obj_set_style_radius(chat_text_box_, 14, 0);
    lv_obj_set_style_pad_all(chat_text_box_, 10, 0);
    lv_obj_set_style_clip_corner(chat_text_box_, true, 0);
    lv_obj_set_scrollbar_mode(chat_text_box_, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(chat_text_box_, LV_OBJ_FLAG_SCROLLABLE);

    chat_text_label_ = lv_label_create(chat_text_box_);
    lv_obj_set_pos(chat_text_label_, 0, 0);
    lv_obj_set_width(chat_text_label_, 306);
    lv_obj_set_style_text_color(chat_text_label_, lv_color_hex(kInk), 0);
    lv_obj_set_style_text_line_space(chat_text_label_, 4, 0);
    lv_obj_set_style_text_align(chat_text_label_, LV_TEXT_ALIGN_LEFT, 0);
    lv_label_set_long_mode(chat_text_label_, LV_LABEL_LONG_WRAP);
    lv_label_set_text(chat_text_label_, "我在听，请慢慢说。\n回答会从顶部开始显示。");

    chat_avatar_ = lv_image_create(chat_layer_);
    lv_image_set_src(chat_avatar_, &stellar_chat_avatar);
    lv_obj_set_pos(chat_avatar_, 366, 48);  // 112x232

    lv_obj_t* status = MakePanel(chat_layer_, 6, 280, 468, 34, 0xF8F7FF, 0xDCD8F4, 15, LV_OPA_COVER);
    MakeDot(status, 12, 13, kBlue, 7);
    chat_status_label_ = MakeLabel(status, "我在听，请说话...", 27, 5, 410, kBlue);
}

void StellarDisplay::TalkEventCallback(lv_event_t* event) {
    if (lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    auto* self = static_cast<StellarDisplay*>(lv_event_get_user_data(event));
    if (self == nullptr) return;

    auto& app = Application::GetInstance();
    const DeviceState state = app.GetDeviceState();
    if (state == kDeviceStateStarting || state == kDeviceStateWifiConfiguring ||
        state == kDeviceStateActivating || state == kDeviceStateUpgrading ||
        state == kDeviceStateFatalError) {
        return;
    }

    self->ShowChat();
    app.ToggleChatState();
}

void StellarDisplay::HomeEventCallback(lv_event_t* event) {
    if (lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    auto* self = static_cast<StellarDisplay*>(lv_event_get_user_data(event));
    if (self == nullptr) return;

    auto& app = Application::GetInstance();
    const DeviceState state = app.GetDeviceState();

    {
        DisplayLockGuard lock(self);
        self->suppress_chat_until_idle_ = IsConversingState(state);
        self->conversation_active_ = false;
        self->ShowHomeInternal();
    }

    // If a conversation is actually running, the home button also stops it.
    // The suppression flag prevents late TTS/system packets from reopening chat.
    if (IsConversingState(state)) {
        app.ToggleChatState();
    }
}

void StellarDisplay::ShowHomeInternal() {
    if (home_layer_ == nullptr || chat_layer_ == nullptr) return;
    StopChatScrollInternal();
    lv_obj_add_flag(chat_layer_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(home_layer_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(home_layer_);
    chat_visible_ = false;
    chat_started_us_ = 0;
    return_home_deadline_us_ = 0;
}

void StellarDisplay::ShowChatInternal() {
    if (home_layer_ == nullptr || chat_layer_ == nullptr || suppress_chat_until_idle_) return;
    lv_obj_add_flag(home_layer_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(chat_layer_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(chat_layer_);
    if (!chat_visible_) {
        chat_started_us_ = esp_timer_get_time();
    }
    chat_visible_ = true;
    conversation_active_ = true;
    return_home_deadline_us_ = 0;
}

void StellarDisplay::ShowHome() {
    DisplayLockGuard lock(this);
    conversation_active_ = false;
    ShowHomeInternal();
}

void StellarDisplay::ShowChat() {
    DisplayLockGuard lock(this);
    ShowChatInternal();
    if (chat_header_label_ != nullptr) lv_label_set_text(chat_header_label_, "正在与星语对话...");
    if (chat_status_label_ != nullptr) lv_label_set_text(chat_status_label_, "我在听，请说话...");
}

void StellarDisplay::StopChatScrollInternal() {
    if (chat_text_label_ != nullptr) {
        lv_anim_delete(chat_text_label_, nullptr);
        lv_obj_set_y(chat_text_label_, 0);
    }
    scroll_finish_deadline_us_ = 0;
}

void StellarDisplay::SetAssistantTextInternal(const char* content) {
    StopChatScrollInternal();
    lv_label_set_text(chat_text_label_, content);
    lv_obj_set_y(chat_text_label_, 0);
    lv_obj_update_layout(chat_text_label_);

    const int visible_h = lv_obj_get_height(chat_text_box_) - 20;  // 10px top/bottom padding
    const int label_h = lv_obj_get_height(chat_text_label_);
    if (label_h <= visible_h) return;

    const int distance = label_h - visible_h;
    int duration = distance * kScrollMsPerPixel;
    if (duration < 2000) duration = 2000;

    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, chat_text_label_);
    lv_anim_set_values(&anim, 0, -distance);
    lv_anim_set_delay(&anim, kScrollDelayMs);
    lv_anim_set_duration(&anim, duration);
    lv_anim_set_exec_cb(&anim, [](void* obj, int32_t value) {
        lv_obj_set_y(static_cast<lv_obj_t*>(obj), value);
    });
    // One-way only: no repeat, no loop, no jump back to the top.
    lv_anim_start(&anim);

    scroll_finish_deadline_us_ = esp_timer_get_time() +
        static_cast<int64_t>(kScrollDelayMs + duration) * 1000LL;
    ESP_LOGI(TAG, "V7 long reply: %dpx, scroll %dpx, delay=%dms speed=%dms/px",
             label_h, distance, kScrollDelayMs, kScrollMsPerPixel);
}

void StellarDisplay::SetChatMessage(const char* role, const char* content) {
    if (!setup_ui_called_ || role == nullptr || content == nullptr || content[0] == '\0') return;

    DisplayLockGuard lock(this);
    if (chat_layer_ == nullptr || chat_text_label_ == nullptr) return;

    // Critical V7 boot fix: SYSTEM text must never switch the page. V5.1 made
    // chat visible before checking role, which is why startup opened the chat page.
    if (std::strcmp(role, "system") == 0) {
        if (chat_visible_ && chat_status_label_ != nullptr) {
            lv_label_set_text(chat_status_label_, content);
        }
        return;
    }

    if (suppress_chat_until_idle_) return;

    if (std::strcmp(role, "user") == 0) {
        ShowChatInternal();
        StopChatScrollInternal();
        lv_label_set_text(chat_header_label_, "正在与星语对话...");
        lv_label_set_text(chat_title_label_, "星语");
        lv_label_set_text(chat_text_label_, "我听到了，正在思考...");
        lv_obj_set_y(chat_text_label_, 0);
        lv_label_set_text(chat_status_label_, "已经听到，正在思考...");
        return;
    }

    if (std::strcmp(role, "assistant") == 0) {
        // Startup greetings/announcements are allowed to play, but they do not
        // hijack the desktop. Only an active user conversation owns the chat page.
        if (!conversation_active_) return;
        ShowChatInternal();
        lv_label_set_text(chat_header_label_, "正在与星语对话...");
        lv_label_set_text(chat_title_label_, "星语");
        lv_label_set_text(chat_status_label_, "星语正在回答...");
        SetAssistantTextInternal(content);
    }
}

void StellarDisplay::ClearChatMessages() {
    // Do NOT erase the final answer here. The protocol may clear messages before
    // TTS/slow scrolling has finished. V7 leaves the last readable answer in
    // place; the next user turn replaces it, or the page returns home later.
    DisplayLockGuard lock(this);
    if (chat_visible_ && chat_status_label_ != nullptr) {
        lv_label_set_text(chat_status_label_, "对话即将结束...");
    }
}

void StellarDisplay::UpdateChatState(DeviceState state) {
    DisplayLockGuard lock(this);
    if (!chat_visible_) return;

    switch (state) {
        case kDeviceStateListening:
            lv_label_set_text(chat_header_label_, "正在与星语对话...");
            lv_label_set_text(chat_status_label_, "我在听，请说话...");
            break;
        case kDeviceStateSpeaking:
            lv_label_set_text(chat_status_label_, "星语正在回答...");
            break;
        case kDeviceStateConnecting:
            lv_label_set_text(chat_status_label_, "正在连接 AI...");
            break;
        case kDeviceStateFatalError:
            lv_label_set_text(chat_status_label_, "系统异常");
            break;
        default:
            break;
    }
}

void StellarDisplay::UpdateChatTimer() {
    DisplayLockGuard lock(this);
    if (!chat_visible_ || chat_timer_label_ == nullptr || chat_started_us_ <= 0) return;
    const int64_t elapsed_s = (esp_timer_get_time() - chat_started_us_) / 1000000LL;
    const int minutes = static_cast<int>(elapsed_s / 60);
    const int seconds = static_cast<int>(elapsed_s % 60);
    lv_label_set_text_fmt(chat_timer_label_, "%02d:%02d", minutes, seconds);
}

void StellarDisplay::UpdateStatusBar(bool update_all) {
    // Keep native xiaozhi power/status behavior behind our custom opaque UI.
    LvglDisplay::UpdateStatusBar(update_all);
    UpdateHomeInfo();

    const DeviceState state = Application::GetInstance().GetDeviceState();
    const int64_t now_us = esp_timer_get_time();

    // After an explicit Return Home, ignore late packets/states until xiaozhi is idle.
    if (suppress_chat_until_idle_) {
        if (state == kDeviceStateIdle) {
            suppress_chat_until_idle_ = false;
        } else {
            last_device_state_ = state;
            return;
        }
    }

    // Hardware BOOT / wake-word entry: Listening is a real conversation start.
    if (state == kDeviceStateListening && last_device_state_ != kDeviceStateListening) {
        ShowChat();
    }

    UpdateChatState(state);
    UpdateChatTimer();

    if (state == kDeviceStateSpeaking) {
        return_home_deadline_us_ = 0;
        last_device_state_ = state;
        return;
    }

    if (last_device_state_ == kDeviceStateSpeaking && chat_visible_) {
        // Never cut off the slow subtitle scroll. Wait at least 4.5s after speech,
        // and if a long scroll is still running, wait 2s after it reaches bottom.
        int64_t deadline = now_us + kReturnHomeDelayUs;
        if (scroll_finish_deadline_us_ > now_us) {
            deadline = std::max(deadline, scroll_finish_deadline_us_ + kReturnAfterScrollUs);
        }
        return_home_deadline_us_ = deadline;
    } else if ((last_device_state_ == kDeviceStateListening ||
                last_device_state_ == kDeviceStateConnecting) &&
               state == kDeviceStateIdle && chat_visible_ && return_home_deadline_us_ == 0) {
        // User canceled before an answer: return shortly instead of being trapped in chat.
        return_home_deadline_us_ = now_us + kCancelReturnDelayUs;
    }

    if (return_home_deadline_us_ > 0 && now_us >= return_home_deadline_us_ &&
        state != kDeviceStateSpeaking) {
        ShowHome();
    }

    last_device_state_ = state;
}

void StellarDisplay::UpdateHomeInfo() {
    const DeviceState state = Application::GetInstance().GetDeviceState();
    const std::time_t now = std::time(nullptr);
    std::tm local_tm = {};
    localtime_r(&now, &local_tm);

    char time_buffer[16] = "--:--";
    char date_buffer[32] = "日期同步中";
    if (local_tm.tm_year + 1900 >= 2024) {
        std::strftime(time_buffer, sizeof(time_buffer), "%H:%M", &local_tm);
        std::snprintf(date_buffer, sizeof(date_buffer), "%02d/%02d %s",
                      local_tm.tm_mon + 1, local_tm.tm_mday, WeekdayText(local_tm.tm_wday));
    }

    // This call also removes expired todos from NVS. Do it outside the LVGL lock.
    const std::string todo_text = StellarTodoStore::GetInstance().GetTodayDisplayText();

    DisplayLockGuard lock(this);
    if (home_layer_ == nullptr) return;

    if (time_label_ != nullptr) lv_label_set_text(time_label_, time_buffer);
    if (date_label_ != nullptr) lv_label_set_text(date_label_, date_buffer);
    if (ai_state_label_ != nullptr) {
        lv_label_set_text(ai_state_label_, StateText(state));
        lv_obj_set_style_text_color(ai_state_label_, lv_color_hex(StateColor(state)), 0);
    }

    // Weather remains truthful until a real weather provider is connected.
    if (weather_value_label_ != nullptr) lv_label_set_text(weather_value_label_, "--°C");
    if (weather_hint_label_ != nullptr) lv_label_set_text(weather_hint_label_, "等待数据");
    if (todo_value_label_ != nullptr) lv_label_set_text(todo_value_label_, todo_text.c_str());
}
