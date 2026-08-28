#pragma once

#include "display/lcd_display.h"
#include "device_state.h"

#include <cstdint>

class StellarDisplay : public SpiLcdDisplay {
public:
    StellarDisplay(esp_lcd_panel_io_handle_t panel_io,
                   esp_lcd_panel_handle_t panel,
                   int width,
                   int height,
                   int offset_x,
                   int offset_y,
                   bool mirror_x,
                   bool mirror_y,
                   bool swap_xy)
        : SpiLcdDisplay(panel_io, panel, width, height, offset_x, offset_y,
                        mirror_x, mirror_y, swap_xy) {}

    void SetupUI() override;
    void SetChatMessage(const char* role, const char* content) override;
    void ClearChatMessages() override;
    void UpdateStatusBar(bool update_all = false) override;

private:
    // Home
    lv_obj_t* home_layer_ = nullptr;
    lv_obj_t* home_background_ = nullptr;
    lv_obj_t* date_label_ = nullptr;
    lv_obj_t* time_label_ = nullptr;
    lv_obj_t* ai_state_label_ = nullptr;
    lv_obj_t* weather_value_label_ = nullptr;
    lv_obj_t* weather_hint_label_ = nullptr;
    lv_obj_t* todo_value_label_ = nullptr;
    lv_obj_t* home_tap_zone_ = nullptr;

    // Chat
    lv_obj_t* chat_layer_ = nullptr;
    lv_obj_t* chat_header_label_ = nullptr;
    lv_obj_t* chat_timer_label_ = nullptr;
    lv_obj_t* chat_home_button_ = nullptr;
    lv_obj_t* chat_title_label_ = nullptr;
    lv_obj_t* chat_text_box_ = nullptr;
    lv_obj_t* chat_text_label_ = nullptr;
    lv_obj_t* chat_status_label_ = nullptr;
    lv_obj_t* chat_avatar_ = nullptr;

    bool chat_visible_ = false;
    bool conversation_active_ = false;
    bool suppress_chat_until_idle_ = false;
    DeviceState last_device_state_ = kDeviceStateUnknown;
    int64_t return_home_deadline_us_ = 0;
    int64_t scroll_finish_deadline_us_ = 0;
    int64_t chat_started_us_ = 0;

    void BuildHomeUI();
    void BuildChatUI();
    void ShowHome();
    void ShowChat();
    void ShowHomeInternal();
    void ShowChatInternal();
    void UpdateHomeInfo();
    void UpdateChatState(DeviceState state);
    void UpdateChatTimer();
    void StopChatScrollInternal();
    void SetAssistantTextInternal(const char* content);

    static void TalkEventCallback(lv_event_t* event);
    static void HomeEventCallback(lv_event_t* event);
};
